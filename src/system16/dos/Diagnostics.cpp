#include <WiFi.h>
#include <esp_netif.h>
#include <esp_sntp.h>
#include <esp_tls.h>
#include <esp_wifi.h>

#include "C3NET.h"
// Arduino ships a different header under the same name. Bind the IDF
// verification callback that loads the SDK's built-in trust roots.
extern "C" esp_err_t esp_crt_bundle_attach(void* conf);
#include <lwip/dns.h>
#include <lwip/etharp.h>
#include <lwip/init.h>
#include <lwip/tcpip.h>
#include <ping/ping_sock.h>

#include <atomic>
#include <memory>

namespace rcpm::C3NET {
// Callback storage outlives cancellation. A timed-out request holds its slot
// until lwIP actually completes, so a late reply cannot satisfy a later query.
struct Query {
    std::atomic<bool> pending{false};
    char host[128];
    ip_addr_t address;
    bool valid;
    int index;
    bool isDefault;
    uint16_t mtu;
    uint32_t neighbors[16];
    unsigned count;
};
static Query q;
static void resolved(const char*, const ip_addr_t* result, void*) {
    q.valid = result && IP_IS_V4(result);
    if (q.valid) q.address = *result;
    q.pending = false;
}
static void lookup(void*) {
    ip_addr_t result{};
    err_t rc =
        dns_gethostbyname_addrtype(q.host, &result, resolved, nullptr, LWIP_DNS_ADDRTYPE_IPV4);
    if (rc != ERR_INPROGRESS) resolved(nullptr, rc == ERR_OK ? &result : nullptr, nullptr);
}
static void inspect(void*) {
    auto* iface = netif_get_by_index(q.index);
    q.valid = iface != nullptr;
    q.count = 0;
    if (iface) {
        q.isDefault = iface == netif_default;
        q.mtu = iface->mtu;
        for (size_t i = 0; i < ARP_TABLE_SIZE && q.count < 16; ++i) {
            ip4_addr_t* ip = nullptr;
            eth_addr* mac = nullptr;
            netif* owner = nullptr;
            if (etharp_get_entry(i, &ip, &owner, &mac) && owner == iface && ip)
                q.neighbors[q.count++] = ip->addr;
        }
    }
    q.pending = false;
}
static int query(Session& s, const char* host) {
    if (q.pending) return s.fail("previous lwIP request pending", Unavailable);
    if (host)
        strcpy(q.host, host);
    else {
        auto* iface = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if (!iface || (q.index = esp_netif_get_netif_impl_index(iface)) <= 0)
            return s.fail("station interface absent", Unavailable);
    }
    q.pending = true;
    if (tcpip_try_callback(host ? lookup : inspect, nullptr) != ERR_OK) {
        q.pending = false;
        return s.fail("lwIP queue busy", Unavailable);
    }
    while (q.pending)
        if (!s.poll()) return s.interrupted;
    if (!q.valid) return s.fail(host ? "DNS lookup failed" : "station unavailable");
    return OK;
}
static bool validHost(const char* host) {
    if (!*host || strlen(host) >= sizeof(q.host)) return false;
    for (const char* p = host; *p; p++)
        if (!isalnum((unsigned char)*p) && *p != '.' && *p != '-') return false;
    return true;
}
struct PingState {
    std::atomic<bool> busy{false};
    std::atomic<unsigned> replies{0}, elapsed{0};
};
static PingState pingState;
static void received(esp_ping_handle_t h, void*) {
    uint32_t ms = 0;
    esp_ping_get_profile(h, ESP_PING_PROF_TIMEGAP, &ms, sizeof(ms));
    pingState.elapsed += ms;
    ++pingState.replies;
}
static void finished(esp_ping_handle_t, void*) { pingState.busy = false; }
static int echo(Session& s, unsigned count) {
    uint32_t ip = ntohl(ip4_addr_get_u32(ip_2_ip4(&q.address)));
    uint32_t mask = ntohl(uint32_t(WiFi.subnetMask()));
    if (!ip || (ip >> 24) >= 224 || (mask && (ip | mask) == 0xffffffffU))
        return s.fail("unicast destination required", Usage);
    if (pingState.busy) return s.fail("previous ping stopping", Unavailable);
    esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
    cfg.target_addr = q.address;
    cfg.count = count;
    cfg.interval_ms = 500;
    cfg.timeout_ms = 800;
    esp_ping_callbacks_t cb{};
    cb.on_ping_success = received;
    cb.on_ping_end = finished;
    esp_ping_handle_t h = nullptr;
    if (esp_ping_new_session(&cfg, &cb, &h) != ESP_OK)
        return s.fail("ping unavailable", Unavailable);
    pingState.replies = pingState.elapsed = 0;
    pingState.busy = true;
    if (esp_ping_start(h) != ESP_OK) {
        pingState.busy = false;
        esp_ping_delete_session(h);
        return s.fail("ping start failed");
    }
    while (pingState.busy && s.poll()) delay(10);
    if (s.interrupted) esp_ping_stop(h);
    esp_ping_delete_session(h);
    unsigned n = pingState.replies;
    s.emit("PING", "requested=%u replies=%u", count, n);
    if (n) s.emit("PING", "mean RTT=%u ms", pingState.elapsed.load() / n);
    return n ? OK : s.fail("no replies");
}
// An optional single retained verified TLS connection is the only socket
// visible to the shell. An id is never interpreted as a file descriptor.
static esp_tls_t* retained = nullptr;
static unsigned long retainedSince = 0;
void releaseSocket() {
    if (retained) esp_tls_conn_destroy(retained);
    retained = nullptr;
}
static int sockets(Session& s) {
    unsigned id = 1;
    if (!s.args.integer("id", 1, 65535, id)) return s.fail("invalid socket id", Usage);
    if (id != 1 || !retained) {
        if (s.args.has("id")) return s.fail("no such recovery-owned socket", Unavailable);
        s.emit("SOCKET", "0 retained RCPM sockets; system-wide enumeration unavailable");
        return OK;
    }
    if (s.args.is("socket close")) {
        if (s.allow()) releaseSocket();
        return OK;
    }
    s.emit("SOCKET", "id=1 owner=RCPM protocol=TLS age_ms=%lu", millis() - retainedSince);
    return OK;
}
static int secure(Session& s, const char* host, unsigned port, const char* path) {
#if CONFIG_MBEDTLS_CERTIFICATE_BUNDLE && CONFIG_ESP_TLS_USING_MBEDTLS
    if (time(nullptr) < 1609459200)
        return s.fail("clock unset; TLS verification requires accurate time", Unavailable);
    if (ESP.getFreeHeap() < 56000) return s.fail("insufficient TLS reserve", Unavailable);
    std::unique_ptr<esp_tls_t, decltype(&esp_tls_conn_destroy)> tls(esp_tls_init(),
                                                                    esp_tls_conn_destroy);
    if (!tls) return s.fail("TLS allocation failed");
    esp_tls_cfg_t cfg{};
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.non_block = true;
    cfg.timeout_ms = s.args.timeout;
    while (s.poll()) {
        int result = esp_tls_conn_new_async(host, strlen(host), port, &cfg, tls.get());
        if (result < 0) return s.fail("verified TLS connection failed");
        if (result == 1) break;
    }
    if (s.interrupted) return s.interrupted;
    auto* ssl = &tls->ssl;
    if (mbedtls_ssl_get_verify_result(ssl) != 0) return s.fail("certificate rejected");
    s.emit("TLS", "verified %s %s", mbedtls_ssl_get_version(ssl), mbedtls_ssl_get_ciphersuite(ssl));
    if (!path) {
        if (s.args.has("keep")) {
            retained = tls.release();
            retainedSince = millis();
            s.emit("SOCKET", "retained id=1");
        }
        return OK;
    }
    char buf[384];
    int len = snprintf(buf, sizeof(buf),
                       "HEAD %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", path, host);
    if (len < 0 || size_t(len) >= sizeof(buf)) return s.fail("URL too long", Usage);
    int sent = 0;
    while (sent < len && s.poll()) {
        int n = esp_tls_conn_write(tls.get(), buf + sent, len - sent);
        if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (n <= 0) return s.fail("HEAD send failed");
        sent += n;
    }
    size_t used = 0;
    while (used < sizeof(buf) - 1 && s.poll()) {
        int n = esp_tls_conn_read(tls.get(), buf + used, sizeof(buf) - 1 - used);
        if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (n <= 0) break;
        used += n;
        buf[used] = 0;
        char* end = strchr(buf, '\n');
        if (end) {
            *end = 0;
            int code = 0;
            if (sscanf(buf, "HTTP/%*s %d", &code) != 1 || code < 100 || code > 599) break;
            s.emit("HTTP", "HEAD status=%d", code);
            return OK;
        }
    }
    return s.fail("missing HTTP status");
#else
    return s.fail("no verified TLS backend", Unavailable);
#endif
}
static int endpoint(Session& s) {
    const auto& a = s.args;
    unsigned port = 443, count = 4;
    const char* host = a.get("host");
    const char* path = nullptr;
    char name[128];
    if (a.is("http head")) {
        const char* url = a.get("url");
        if (strncmp(url, "https://", 8) || strpbrk(url, " \r\n\t#@"))
            return s.fail("expected https://host/path", Usage);
        url += 8;
        size_t n = strcspn(url, "/");
        if (n >= sizeof(name)) return s.fail("hostname too long", Usage);
        memcpy(name, url, n);
        name[n] = 0;
        host = name;
        path = url[n] ? url + n : "/";
    }
    if (!validHost(host) || !a.integer("count", 1, 10, count) || !a.integer("port", 1, 65535, port))
        return s.fail("invalid endpoint or count", Usage);
    if (a.has("keep") && retained) return s.fail("close socket 1 first");
    if (s.dry()) return OK;
    if (!connected()) return s.fail("station disconnected", Unavailable);
    int rc = query(s, host);
    if (rc) return rc;
    s.emit("DNS", "IPv4=%s", IPAddress(ip4_addr_get_u32(ip_2_ip4(&q.address))).toString().c_str());
    if (a.is("ping")) return echo(s, count);
    if (a.is("tls info") || path) return secure(s, host, port, path);
    return OK;
}
int diagnostics(Session& s) {
    const auto& a = s.args;
    if (a.has("host") || a.has("url")) return endpoint(s);
    if (a.is("net stack info")) {
        s.emit("LWIP", "%s", LWIP_VERSION_STRING);
        return OK;
    }
    if (a.is("net driver info")) {
        s.emit("DRIVER", "esp_wifi SDK=%s mode=%d", ESP.getSdkVersion(), int(WiFi.getMode()));
        return OK;
    }
    if (a.is("netstat") || a.is("socket list") || a.is("socket info") || a.is("socket close"))
        return sockets(s);
    if (a.is("net stack stats") || a.is("tcp stats") || a.is("udp stats") || a.is("ip stats") ||
        a.is("net stack mem"))
        return s.fail("lwIP counters unavailable in this SDK configuration", Unavailable);
    if (a.is("ntp status")) {
        s.emit("TIME", "epoch=%ld SNTP enabled=%d", long(time(nullptr)), int(sntp_enabled()));
        return OK;
    }
    if (a.is("wifi status") || a.is("wifi info") || a.is("net diagnose") || a.is("wifi diagnose")) {
        s.emit("WIFI", "mode=%d status=%d connected=%d", int(WiFi.getMode()), int(WiFi.status()),
               connected());
        if (!connected())
            return (a.is("wifi status") || a.is("wifi info"))
                       ? OK
                       : s.fail("station disconnected", Unavailable);
    }
    if (a.is("mac show") || a.is("wifi power") || a.is("wifi country")) {
        uint8_t mac[6];
        int8_t power;
        wifi_country_t country{};
        if (a.is("mac show") && esp_wifi_get_mac(WIFI_IF_STA, mac) == ESP_OK)
            s.emit("MAC", "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4],
                   mac[5]);
        else if (a.is("wifi power") && esp_wifi_get_max_tx_power(&power) == ESP_OK)
            s.emit("POWER", "max TX=%d quarter-dBm", int(power));
        else if (a.is("wifi country") && esp_wifi_get_country(&country) == ESP_OK)
            s.emit("COUNTRY", "%.3s start=%d channels=%d", country.cc, country.schan,
                   country.nchan);
        else
            return s.fail("station driver unavailable", Unavailable);
        return OK;
    }
    unsigned interval = 1000;
    if (!a.integer("interval", 200, 10000, interval))
        return s.fail("interval 200..10000 ms", Usage);
    if (!connected()) return s.fail("station disconnected", Unavailable);
    if (a.is("arp list") || a.is("ip mtu") || a.is("ip route")) {
        int rc = query(s, nullptr);
        if (rc) return rc;
        if (a.is("arp list")) {
            s.emit("ARP", "cached=%u", q.count);
            for (unsigned i = 0; i < q.count; i++)
                s.emit("ARP", "%s", IPAddress(q.neighbors[i]).toString().c_str());
        } else
            s.emit("LINK", "default=%d mtu=%u gateway=%s", q.isDefault, q.mtu,
                   WiFi.gatewayIP().toString().c_str());
        return OK;
    }
    if (a.is("wifi rssi") || a.is("wifi channel") || a.is("wifi stats") || s.verbose()) {
        do {
            wifi_ap_record_t ap{};
            if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK)
                return s.fail("station link unavailable", Unavailable);
            s.emit("LINK", "channel=%d RSSI=%d dBm auth=%d", ap.primary, ap.rssi, int(ap.authmode));
            if (!a.has("follow") || s.dry()) break;
            unsigned long t = millis();
            while (millis() - t < interval && s.poll()) delay(10);
        } while (!s.interrupted);
    }
    if (a.is("wifi stats")) s.emit("LINK", "packet and byte counters unavailable");
    s.emit("IP", "addr=%s mask=%s gateway=%s", WiFi.localIP().toString().c_str(),
           WiFi.subnetMask().toString().c_str(), WiFi.gatewayIP().toString().c_str());
    s.emit("DNS", "primary=%s secondary=%s", WiFi.dnsIP(0).toString().c_str(),
           WiFi.dnsIP(1).toString().c_str());
    if (a.is("net diagnose") || a.is("wifi diagnose")) {
        if (!uint32_t(WiFi.gatewayIP())) return s.fail("no IPv4 gateway configured");
        if (!uint32_t(WiFi.dnsIP(0)) && !uint32_t(WiFi.dnsIP(1)))
            return s.fail("no DNS resolver configured");
        s.emit("CHECK", "local configuration only; internet reachability not tested");
    }
    return OK;
}
}  // namespace rcpm::C3NET
