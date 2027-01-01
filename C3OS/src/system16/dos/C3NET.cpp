#include "C3NET.h"

#include <WiFi.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <lwip/inet.h>

namespace rcpm::C3NET {
struct Event {
    unsigned long ms;
    int id, reason;
};
static Event events[50];
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static unsigned serial = 0;
static wifi_event_id_t listener;
static bool active = false, started = false, autoReconnect = false, ramProfile = false;
static void event(WiFiEvent_t id, WiFiEventInfo_t info) {
    int reason = id == ARDUINO_EVENT_WIFI_STA_DISCONNECTED ? info.wifi_sta_disconnected.reason : 0;
    portENTER_CRITICAL(&lock);
    events[serial++ % 50] = {millis(), int(id), reason};
    portEXIT_CRITICAL(&lock);
}
static unsigned cursor() {
    portENTER_CRITICAL(&lock);
    unsigned n = serial;
    portEXIT_CRITICAL(&lock);
    return n;
}
static int drain(Session& s, unsigned& from, bool show) {
    int reason = 0;
    const unsigned end = cursor();
    if (end - from > 50) from = end - 50;
    while (from < end) {
        portENTER_CRITICAL(&lock);
        Event e = events[from++ % 50];
        portEXIT_CRITICAL(&lock);
        if (e.reason) reason = e.reason;
        if (show)
            s.emit("WIFI", "uptime_ms=%lu %s reason=%d", e.ms,
                   WiFi.eventName(arduino_event_id_t(e.id)), e.reason);
    }
    return reason;
}
static bool watch() {
    if (active) return true;
    listener = WiFi.onEvent(event);
    active = listener != 0;
    return active;
}
static bool enable() {
    if (!watch()) return false;
    if (!started) {
        if (WiFi.getMode() != WIFI_OFF) return false;
        autoReconnect = WiFi.getAutoReconnect();
        WiFi.setAutoReconnect(false);
        if (!WiFi.mode(WIFI_STA)) {
            WiFi.setAutoReconnect(autoReconnect);
            return false;
        }
        started = true;
    }
    return esp_wifi_set_storage(WIFI_STORAGE_RAM) == ESP_OK;
}
void close() {
    releaseSocket();
    if (started) {
        WiFi.scanDelete();
        esp_wifi_disconnect();
        WiFi.mode(WIFI_OFF);
        WiFi.setAutoReconnect(autoReconnect);
    }
    if (active) WiFi.removeEvent(listener);
    active = started = ramProfile = false;
}
bool connected() { return WiFi.status() == WL_CONNECTED && uint32_t(WiFi.localIP()) != 0; }

struct Plan {
    bool fixed = false;
    IPAddress ip, gw, mask, dns;
    bool parse(const Args& a) {
        const char* mode = a.get("mode", a.has("static") ? "static" : "dhcp");
        fixed = !strcmp(mode, "static");
        if (!fixed)
            return !strcmp(mode, "dhcp") && !a.has("ip") && !a.has("gateway") && !a.has("subnet") &&
                   !a.has("dns");
        if (a.has("dhcp") || !ip.fromString(a.get("ip", "")) ||
            !gw.fromString(a.get("gateway", "")) || !mask.fromString(a.get("subnet", "")) ||
            !dns.fromString(a.get("dns", a.get("gateway", ""))))
            return false;
        uint32_t m = ntohl(uint32_t(mask)), h = ~m, x = ntohl(uint32_t(ip)),
                 g = ntohl(uint32_t(gw));
        return m && h >= 3 && !(h & (h + 1)) && x != g && (x & m) == (g & m) && (x & h) &&
               (x & h) != h && (g & h) && (g & h) != h && ip[0] && ip[0] < 224 && ip[0] != 127 &&
               dns[0] && dns[0] < 224;
    }
    bool apply() const {
        // Keep the Arduino STA singleton's persistent static-IP flag untouched.
        auto* iface = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if (!iface) return false;
        esp_netif_dhcp_status_t state;
        if (esp_netif_dhcpc_get_status(iface, &state) != ESP_OK) return false;
        if (!fixed && state == ESP_NETIF_DHCP_STARTED) return true;
        auto rc = esp_netif_dhcpc_stop(iface);
        if (rc != ESP_OK && rc != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) return false;
        esp_netif_ip_info_t info{};
        if (fixed) {
            info.ip.addr = uint32_t(ip);
            info.gw.addr = uint32_t(gw);
            info.netmask.addr = uint32_t(mask);
        }
        if (esp_netif_set_ip_info(iface, &info) != ESP_OK) return false;
        if (!fixed) return esp_netif_dhcpc_start(iface) == ESP_OK;
        esp_netif_dns_info_t resolver{};
        resolver.ip.type = ESP_IPADDR_TYPE_V4;
        resolver.ip.u_addr.ip4.addr = uint32_t(dns);
        return esp_netif_set_dns_info(iface, ESP_NETIF_DNS_MAIN, &resolver) == ESP_OK;
    }
};
static int scan(Session& s) {
    if (s.dry()) return OK;
    if (ESP.getFreeHeap() < 32000) return s.fail("insufficient scan reserve", Unavailable);
    if (!enable()) return s.fail("station unavailable or owned by another service", Unavailable);
    WiFi.scanDelete();
    int n = WiFi.scanNetworks(true, true, true, 250);
    if (n == WIFI_SCAN_RUNNING) s.emit("SCAN", "passive scan started");
    while (n == WIFI_SCAN_RUNNING) {
        if (!s.poll()) {
            esp_wifi_scan_stop();
            WiFi.scanDelete();
            return s.interrupted;
        }
        delay(20);
        n = WiFi.scanComplete();
    }
    if (n < 0) return s.fail("scan failed");
    s.emit("SCAN", "networks=%d", n);
    for (int i = 0; i < n && i < 64 && s.poll(); i++) {
        s.emit("AP", "%.32s RSSI=%d ch=%d", WiFi.SSID(i).c_str(), int(WiFi.RSSI(i)),
               int(WiFi.channel(i)));
        if (s.verbose()) s.emit("AUTH", "mode=%d", int(WiFi.encryptionType(i)));
    }
    WiFi.scanDelete();
    return OK;
}
struct Secret {
    wifi_config_t cfg{};
    ~Secret() { wipe(&cfg, sizeof(cfg)); }
};
static int disconnectAndWait(Session& s) {
    releaseSocket();
    auto rc = esp_wifi_disconnect();
    if (rc != ESP_OK && rc != ESP_ERR_WIFI_NOT_CONNECT) return s.fail(esp_err_to_name(rc));
    wifi_ap_record_t ap{};
    while (connected() || esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        if (!s.poll()) return s.interrupted;
        delay(10);
    }
    return OK;
}
static int join(Session& s, bool retry) {
    const Args& a = s.args;
    Plan plan;
    Secret credentials;
    auto& sta = credentials.cfg.sta;
    char* password = reinterpret_cast<char*>(sta.password);
    if (!retry) {
        const char* ssid = a.get("ssid");
        if (strlen(ssid) > 32 || !plan.parse(a) || (a.has("ask-pass") && a.has("pass")))
            return s.fail("invalid SSID, network or password options", Usage);
        memcpy(sta.ssid, ssid, strlen(ssid));
        if (a.has("pass")) {
            auto* raw = const_cast<char*>(a.get("pass"));
            size_t n = strlen(raw);
            if (n <= 63) memcpy(password, raw, n);
            wipe(raw, n);
            if (n < 8 || n > 63) return s.fail("expected 8..63 password bytes", Usage);
        }
        if (s.dry()) return OK;
        if (connected()) return s.fail("disconnect before changing station");
        if (a.has("save") && !s.allow()) return s.interrupted;
        if (a.has("ask-pass")) {
            if (!s.prompt(password, 64, "Password (hidden, Ctrl-C cancels)") ||
                strlen(password) < 8)
                return s.fail("expected 8..63 password bytes", Usage);
        }
        sta.threshold.authmode = *password ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
        sta.scan_method = a.has("hidden") ? WIFI_ALL_CHANNEL_SCAN : WIFI_FAST_SCAN;
        sta.pmf_cfg.capable = true;
    }
    if (s.dry()) return OK;
    if (retry && !s.allow()) return s.interrupted;
    if (s.verbose()) s.emit("WIFI", "station setup; connection timeout=%u ms", a.timeout);
    if (!enable()) return s.fail("station unavailable or busy", Unavailable);
    if (connected() && !retry) return s.fail("disconnect before changing station");
    if (retry) {
        if (esp_wifi_get_config(WIFI_IF_STA, &credentials.cfg) != ESP_OK || !sta.ssid[0])
            return s.fail("no station profile", Unavailable);
        if (int rc = disconnectAndWait(s)) return rc;
    } else {
        if (!plan.apply()) return s.fail("IP configuration failed");
        if (esp_wifi_set_config(WIFI_IF_STA, &credentials.cfg) != ESP_OK)
            return s.fail("station rejected configuration");
        ramProfile = true;
    }
    unsigned from = cursor();
    if (!a.has("save")) wipe(password, sizeof(sta.password));
    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) return s.fail(esp_err_to_name(err));
    if (s.verbose())
        s.emit("WIFI", "driver accepted connect request; internal scan progress unavailable");
    int reason = 0;
    while (s.poll()) {
        int r = drain(s, from, s.verbose());
        if (r) reason = r;
        wifi_ap_record_t ap{};
        if (connected() && esp_wifi_sta_get_ap_info(&ap) == ESP_OK &&
            !strncmp(reinterpret_cast<char*>(ap.ssid), reinterpret_cast<char*>(sta.ssid), 32)) {
            drain(s, from, s.verbose());
            if (a.has("save")) {
                // IDF does not support changing station config while associated.
                // Persist only on an explicit request, then reconnect using that profile.
                if (int rc = disconnectAndWait(s)) return rc;
                if (esp_wifi_set_storage(WIFI_STORAGE_FLASH) != ESP_OK)
                    return s.fail("cannot select persistent storage");
                err = esp_wifi_set_config(WIFI_IF_STA, &credentials.cfg);
                wipe(password, sizeof(sta.password));
                if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK || err != ESP_OK)
                    return s.fail("profile save failed");
                ramProfile = false;
                s.emit("PROFILE", "saved; reconnecting");
                if (esp_wifi_connect() != ESP_OK) return s.fail("saved; reconnect failed");
                while (s.poll()) {
                    drain(s, from, s.verbose());
                    if (connected() && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) break;
                    delay(20);
                }
                if (s.interrupted) {
                    esp_wifi_disconnect();
                    return s.interrupted;
                }
            }
            s.emit("IP", "address=%s", WiFi.localIP().toString().c_str());
            return OK;
        }
        delay(20);
    }
    esp_wifi_disconnect();
    if (reason) s.emit("ERROR", "last driver disconnect reason=%d", reason);
    return s.interrupted;
}
static int profile(Session& s) {
    const auto& a = s.args;
    if (a.has("ssid") && strlen(a.get("ssid")) > 32) return s.fail("invalid SSID", Usage);
    if (s.dry()) return OK;
    if (!enable()) return s.fail("station unavailable", Unavailable);
    Secret profile;
    if (esp_wifi_get_config(WIFI_IF_STA, &profile.cfg) != ESP_OK)
        return s.fail("profile unavailable", Unavailable);
    wipe(profile.cfg.sta.password, sizeof(profile.cfg.sta.password));
    auto* ssid = reinterpret_cast<const char*>(profile.cfg.sta.ssid);
    if (!*ssid) return s.fail("no station profile", Unavailable);
    if (a.is("wifi profiles list")) {
        s.emit("PROFILE", "%.32s (%s)", ssid, ramProfile ? "RAM" : "driver");
        return OK;
    }
    if (ramProfile || strlen(a.get("ssid")) != strnlen(ssid, 32) ||
        memcmp(ssid, a.get("ssid"), strnlen(ssid, 32)))
        return s.fail("no matching persistent profile; reopen console for saved settings");
    if (!s.allow()) return s.interrupted;
    if (int rc = disconnectAndWait(s)) return rc;
    if (esp_wifi_set_storage(WIFI_STORAGE_FLASH) != ESP_OK)
        return s.fail("cannot select flash storage");
    wipe(&profile.cfg, sizeof(profile.cfg));
    esp_err_t result = esp_wifi_set_config(WIFI_IF_STA, &profile.cfg);
    if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK || result != ESP_OK)
        return s.fail("forget failed");
    return OK;
}
static int ipConfig(Session& s) {
    const auto& a = s.args;
    Plan plan;
    if (a.is("ip config") && !plan.parse(a))
        return s.fail("invalid DHCP/static address or mask", Usage);
    IPAddress primary, secondary;
    if (a.is("dns set") &&
        (!primary.fromString(a.get("primary")) || !primary[0] || primary[0] >= 224 ||
         (a.has("secondary") &&
          (!secondary.fromString(a.get("secondary")) || !secondary[0] || secondary[0] >= 224))))
        return s.fail("invalid resolver", Usage);
    if (s.dry()) return OK;
    if (!started) return s.fail("start station first", Unavailable);
    auto* netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!netif) return s.fail("no station interface", Unavailable);
    if (a.is("ip config")) {
        if (!s.allow()) return s.interrupted;
        releaseSocket();
        return plan.apply() ? OK : s.fail("IP configuration failed");
    }
    if (a.is("dns set")) {
        if (!s.allow()) return s.interrupted;
        for (int i = 0; i < (a.has("secondary") ? 2 : 1); i++) {
            esp_netif_dns_info_t entry{};
            entry.ip.type = ESP_IPADDR_TYPE_V4;
            entry.ip.u_addr.ip4.addr = i ? uint32_t(secondary) : uint32_t(primary);
            if (esp_netif_set_dns_info(netif, esp_netif_dns_type_t(i), &entry) != ESP_OK)
                return s.fail("DNS update failed");
        }
        return OK;
    }
    esp_netif_dhcp_status_t status;
    if (esp_netif_dhcpc_get_status(netif, &status) != ESP_OK)
        return s.fail("DHCP status unavailable", Unavailable);
    s.emit("DHCP", "state=%d", int(status));
    if (a.is("dhcp renew")) {
        if (status != ESP_NETIF_DHCP_STARTED) return s.fail("DHCP client inactive");
        if (!s.allow()) return s.interrupted;
        releaseSocket();
        if (esp_netif_dhcpc_stop(netif) != ESP_OK || esp_netif_dhcpc_start(netif) != ESP_OK)
            return s.fail("DHCP restart failed");
        s.emit("DHCP", "client restarted; lease pending");
    }
    return OK;
}
int station(Session& s) {
    const auto& a = s.args;
    if (a.is("wifi scan")) return scan(s);
    if (a.is("wifi connect") || a.is("wifi reconnect")) return join(s, a.is("wifi reconnect"));
    if (a.is("wifi forget") || a.is("wifi profiles list")) return profile(s);
    if (a.is("ip config") || a.is("dns set") || a.is("dhcp status") || a.is("dhcp renew"))
        return ipConfig(s);
    if (a.is("wifi disconnect") || a.is("net reset")) {
        if (!started) return s.fail("no recovery-owned radio", Unavailable);
        if (!s.allow()) return s.interrupted;
        if (a.is("net reset")) {
            close();
            return enable() ? OK : s.fail("station restart failed");
        }
        return disconnectAndWait(s);
    }
    if (a.is("wifi logs") || a.is("net events")) {
        unsigned n = 20;
        if (!a.integer("limit", 1, 50, n)) return s.fail("limit 1..50", Usage);
        if (s.dry()) return OK;
        if (!watch()) return s.fail("driver events unavailable", Unavailable);
        unsigned i = cursor();
        i = i > n ? i - n : 0;
        do {
            drain(s, i, true);
            if (!a.has("follow")) break;
            delay(25);
        } while (s.poll());
        return OK;
    }
    return diagnostics(s);
}
}  // namespace rcpm::C3NET
namespace rcpm {
int network(Session& s) { return C3NET::station(s); }
void closeNetwork() { C3NET::close(); }
}  // namespace rcpm
