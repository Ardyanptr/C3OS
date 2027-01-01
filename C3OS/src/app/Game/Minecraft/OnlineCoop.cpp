#include "GameClient.h"
#include "app/Essential/BrowserPage.h"
#include "component/vkeyboard.h"

#include <WiFi.h>
#include <esp_http_client.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <time.h>

extern "C" esp_err_t esp_crt_bundle_attach(void*);

namespace {
constexpr size_t MaxPeers = 7;
constexpr uint32_t SyncInterval = 240;
constexpr float Units = 16.0f;

void notice(const char* title, const char* detail = "") {
    display.clearBuffer();
    display.setDrawColor(1);
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(2, 25, title);
    display.drawStr(2, 42, detail);
    display.sendBuffer();
}

std::string relayUrl(C3Web::View input) {
    input = C3Web::trim(input);
    if (input.empty() || input.size() > 160 ||
        input.find_first_of("?# \t\r\n") != input.npos) return {};
    const std::string raw(input);
    auto base = C3Web::resolve({}, input.find("://") == input.npos ? "https://" + raw : raw);
    if (base.empty() || base.size() > 160) return {};
    if (C3Web::starts(base, "http://")) {
        const auto host = C3Web::View(base).substr(7);
        const auto numeric = std::string(host.substr(0, host.find_first_of(":/")));
        IPAddress ip;
        if (!ip.fromString(numeric.c_str())) return {};
        const bool privateIp = ip[0] == 10 || (ip[0] == 172 && ip[1] >= 16 && ip[1] < 32) ||
                               (ip[0] == 192 && ip[1] == 168);
        if (!privateIp) return {};
    }
    if (base.back() == '/') base.pop_back();
    return base + "/players";
}

bool validRoomKey(C3Web::View key) {
    return key.size() >= 8 && key.size() <= 64 &&
           key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == key.npos;
}

uint16_t read16(const uint8_t* bytes) {
    return bytes[0] | (uint16_t(bytes[1]) << 8);
}

void write16(uint8_t* bytes, uint16_t number) {
    bytes[0] = number & 255;
    bytes[1] = number >> 8;
}

struct Relay {
    esp_http_client_handle_t http = nullptr;
    uint8_t request[16] = {'C', '3', 'P', '1'};
    uint8_t response[1 + MaxPeers * 4]{};
    size_t received = 0;
    bool overflow = false;

    ~Relay() { if (http) esp_http_client_cleanup(http); }

    bool open(const std::string& url, const String& key) {
        esp_fill_random(request + 4, 8);
        esp_http_client_config_t config{};
        config.url = url.c_str();
        config.method = HTTP_METHOD_POST;
        config.disable_auto_redirect = true;
        config.timeout_ms = 2800;
        config.crt_bundle_attach = C3Web::starts(url, "https://") ? esp_crt_bundle_attach : nullptr;
        config.user_data = this;
        config.event_handler = [](esp_http_client_event_t* evt) -> esp_err_t {
            if (evt->event_id != HTTP_EVENT_ON_DATA || evt->data_len <= 0) return ESP_OK;
            auto& relay = *static_cast<Relay*>(evt->user_data);
            const size_t count = evt->data_len;
            if (count > sizeof(relay.response) - relay.received) {
                relay.overflow = true;
                return ESP_FAIL;
            }
            memcpy(relay.response + relay.received, evt->data, count);
            relay.received += count;
            return ESP_OK;
        };
        http = esp_http_client_init(&config);
        if (!http) return false;
        const String authorization = "Bearer " + key;
        return esp_http_client_set_header(http, "Authorization", authorization.c_str()) == ESP_OK &&
               esp_http_client_set_header(http, "Content-Type", "application/octet-stream") == ESP_OK &&
               esp_http_client_set_header(http, "Accept-Encoding", "identity") == ESP_OK;
    }

    int sync(float x, float y) {
        received = 0;
        overflow = false;
        write16(request + 12, static_cast<uint16_t>(x * Units));
        write16(request + 14, static_cast<uint16_t>(y * Units));
        if (esp_http_client_set_post_field(http, reinterpret_cast<const char*>(request), sizeof(request)) != ESP_OK ||
            esp_http_client_perform(http) != ESP_OK) {
            esp_http_client_set_timeout_ms(http, 2800);
            return -1;
        }
        const int status = esp_http_client_get_status_code(http);
        if (status != 200) return status;
        if (overflow || !received || response[0] > MaxPeers ||
            received != 1 + static_cast<size_t>(response[0]) * 4) return -1;
        esp_http_client_set_timeout_ms(http, 650);
        return status;
    }
};
}  // namespace

void GameClient::runOnlineCoop() {
    if (WiFi.status() != WL_CONNECTED) {
        notice("Connect to Wi-Fi first");
        delay(1200);
        return;
    }

    VirtualKeyboard keyboard(&display, &btnUp, &btnDown, &btnOK);
    notice("Enter co-op server", "Hold OK to finish");
    delay(650);
    const String host = keyboard.runTransient(appHeartBeat);
    if (host.isEmpty()) return;
    const auto url = relayUrl(host.c_str());
    if (url.empty()) {
        notice("Invalid co-op server", "Use an HTTPS URL");
        delay(1200);
        return;
    }

    notice("Enter room key", "Hold OK to finish");
    delay(650);
    String secret = keyboard.runSensitive(appHeartBeat);
    if (secret.isEmpty()) return;
    if (!validRoomKey(secret.c_str())) {
        notice("Invalid room key", "8-64 letters/digits/_/-");
        delay(1200);
        return;
    }
    if (C3Web::starts(url, "https://") && time(nullptr) < 1704067200) {
        notice("Syncing clock...", "Hold OK + ACT to exit");
        configTime(0, 0, "pool.ntp.org", "time.google.com");
        const auto started = millis();
        while (time(nullptr) < 1704067200) {
            esp_task_wdt_reset();
            appHeartBeat();
            if (pollControls(false)) return;
            if (millis() - started >= 8000) {
                notice("Clock sync failed");
                delay(1200);
                return;
            }
            delay(35);
        }
    }

    Relay relay;
    notice("Joining co-op...");
    if (!relay.open(url, secret)) {
        notice("Cannot start co-op");
        delay(1200);
        return;
    }
    secret = "";
    waitRelease();

    playerX = 48.0f + float(relay.request[4] % 32) / Units;
    playerY = 10.0f;
    velY = 0.0f;
    onGround = false;
    camX = playerX - 8.0f;
    camY = playerY - 4.0f;
    uint32_t lastFrame = millis();
    uint32_t nextSync = lastFrame;
    uint8_t peers = 0;
    bool connected = false;
    bool joined = false;

    while (true) {
        esp_task_wdt_reset();
        appHeartBeat();
        if (pollControls(false)) break;
        const uint32_t now = millis();
        const float dt = constrain((now - lastFrame) / 1000.0f, 0.001f, 0.05f);
        lastFrame = now;
        updateMovement(dt);
        updateVertical(dt);
        playerX = constrain(playerX, 0.0f, float(WORLD_WIDTH - 1));
        if (playerY > 63.0f) {
            playerY = 10.0f;
            velY = 0.0f;
        }
        camX += (playerX - 8 - camX) * 0.18f;
        camY += (playerY - 4 - camY) * 0.18f;

        if (int32_t(now - nextSync) >= 0) {
            const int status = relay.sync(playerX, max(0.0f, playerY));
            if (status == 401 || status == 503 || (!joined && status != 200)) {
                notice(status == 401 ? "Room key rejected" :
                       status == 503 ? "Co-op room is full" : "Co-op server unreachable");
                delay(1300);
                break;
            }
            connected = status == 200;
            joined = joined || connected;
            peers = connected ? relay.response[0] : 0;
            nextSync = millis() + (connected ? SyncInterval : 1000);
        }

        display.clearBuffer();
        display.setDrawColor(1);
        drawBlocks();
        for (uint8_t i = 0; i < peers; ++i) {
            const auto* point = relay.response + 1 + 4 * i;
            const int x = int((read16(point) / Units - camX) * TILE_SIZE);
            const int y = int((read16(point + 2) / Units - camY) * TILE_SIZE);
            if (x < -6 || x >= 128 || y < -8 || y >= 64) continue;
            display.drawFrame(x + 1, y, 6, 8);
            display.drawPixel(x + 3, y - 2);
        }
        display.setDrawColor(2);
        display.drawBox(int((playerX - camX) * TILE_SIZE) + 2, int((playerY - camY) * TILE_SIZE), 4, 8);
        display.setDrawColor(0);
        display.drawBox(0, 0, 128, 9);
        display.setDrawColor(1);
        display.setFont(u8g2_font_4x6_tr);
        char label[26];
        if (connected) snprintf(label, sizeof label, "Co-op: %u player%s", peers + 1, peers ? "s" : "");
        else strcpy(label, "Reconnecting...");
        display.drawStr(2, 7, label);
        display.sendChangedBuffer();
        const uint32_t elapsed = millis() - now;
        if (elapsed < 33) delay(33 - elapsed);
        else delay(1);
    }
    playerX = 50.0f;
    velY = 0.0f;
    onGround = false;
}
