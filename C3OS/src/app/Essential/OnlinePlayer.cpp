#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <algorithm>
#include <esp_http_client.h>
#include <memory>
#include <new>
#include <time.h>
#include "BrowserPage.h"
#include "component/process_manager.h"
#include "component/rp2040link.h"
#include "component/vkeyboard.h"
#include "system16/Desk.h"
#include "../../../../shared/C3Video.h"

extern "C" esp_err_t esp_crt_bundle_attach(void*);
extern void appHeartBeat();

namespace {
using namespace C3Video;
#ifndef C3VIDEO_SERVER
#define C3VIDEO_SERVER "https://ardyanptr.github.io/C3OS"
#endif
constexpr size_t CatalogLimit = 8192;
constexpr size_t ServerUrlLimit = 200;
constexpr C3Web::View CatalogPath = "/catalog.json";

enum Key { None, Up, Down, Select, Back };
Key physicalKey() {
    const uint8_t pins[] = {BUTTON_UP, BUTTON_DOWN, BUTTON_OK, BUTTON_ACTION};
    for (int i = 3; i >= 0; --i)
        if (!digitalRead(pins[i]) || deskPressed(pins[i])) return Key(i+1);
    return None;
}

Key key() {
    return appShouldClose([](){}) ? Back : physicalKey();
}

void release() {
    while (physicalKey() != None && !appShouldClose([](){})) delay(8);
    delay(15);
}

void title(const char* text) {
    display.clearBuffer();
    display.setDrawColor(1);
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(1, 8, text);
    display.drawHLine(0, 11, 128);
}

void notice(const char* line, const char* detail = "") {
    title("Online Player");
    display.drawStr(1, 31, line);
    display.drawStr(1, 45, detail);
    display.sendBuffer();
}

std::string serverUrl(C3Web::View input) {
    input = C3Web::trim(input);
    if (input.empty() || input.size() > ServerUrlLimit ||
        input.find_first_of("?# \t\r\n") != input.npos) return {};
    auto url = C3Web::resolve({}, input.find("://") == input.npos
                                    ? "https://" + std::string(input) : std::string(input));
    while (!url.empty() && url.back() == '/') url.pop_back();
    return url.size() <= ServerUrlLimit ? url : std::string{};
}

std::string loadServer() {
    Preferences prefs;
    if (prefs.begin("c3video", true)) {
        const String saved = prefs.getString("server");
        if (auto url = serverUrl(saved.c_str()); !url.empty()) return url;
    }
    return serverUrl(C3VIDEO_SERVER);
}

void editServer(std::string& current) {
    VirtualKeyboard keyboard(&display, &btnUp, &btnDown, &btnOK);
    const String input = keyboard.runTransient(appHeartBeat);
    if (input.isEmpty()) return;
    auto url = serverUrl(input.c_str());
    Preferences prefs;
    if (url.empty()) notice("Invalid server URL");
    else if (!prefs.begin("c3video", false) || prefs.putString("server", url.c_str()) != url.size())
        notice("Could not save server");
    else {
        current = std::move(url);
        return;
    }
    delay(1000);
}

struct PicoBus : RP2040Link::BusLock {
    uint32_t saved = 0;
    PicoBus() {
        if (held) {
            saved = Wire.getClock();
            if (saved != 400000) Wire.setClock(400000);
        }
    }
    ~PicoBus() {
        if (saved && saved != 400000) Wire.setClock(saved);
    }
    bool send(const uint8_t* data, size_t n) {
        if (!held) return false;
        Wire.beginTransmission(RP2040_I2C_ADDR);
        size_t written = Wire.write(data, n);
        if (Wire.endTransmission() || written != n) return false;
        deskCount(2);
        return true;
    }
    bool read(uint8_t op, uint8_t index, uint8_t* dest, uint8_t count) {
        const uint8_t cmd[] = {Tag, op, index};
        if (!send(cmd, sizeof cmd)) return false;
        delayMicroseconds(100);
        if (Wire.requestFrom(uint8_t(RP2040_I2C_ADDR), count) != count) return false;
        for (unsigned i = 0; i < count; ++i) {
            int b = Wire.read();
            if (b < 0) return false;
            dest[i] = b;
        }
        deskCount(3);
        return true;
    }
    bool status(int id = -1) {
        uint8_t reply[4];
        return read(Status, 0, reply, sizeof reply) && reply[0] == Tag &&
               reply[1] == Version && (id < 0 || (reply[2] == id && reply[3] == Ready));
    }
    bool decode(const uint8_t* src, unsigned n, uint8_t* frame, uint8_t id) {
        uint8_t start[] = {Tag, Begin, id, uint8_t(n), uint8_t(n >> 8)};
        if (!send(start, sizeof start)) return false;
        for (unsigned i = 0; i < n; i += Chunk) {
            unsigned len = std::min<unsigned>(Chunk, n-i);
            uint8_t cmd[4 + Chunk] = {Tag, Data, uint8_t(i), uint8_t(i >> 8)};
            memcpy(cmd+4, src+i, len);
            if (!send(cmd, len+4)) return false;
        }
        if (!status(id)) return false;
        for (unsigned i = 0; i < Size; i += Block)
            if (!read(Read, i/Block, frame+i, Block)) return false;
        return true;
    }
};

struct Connection {
    static constexpr int EndOfBody = -2;
    WiFiClient socket;
    HTTPClient http;
    esp_http_client_handle_t secure = nullptr;
    int length = -1;

    ~Connection() {
        if (secure) esp_http_client_cleanup(secure);
        http.end();
        socket.stop();
    }

    int open(const std::string& base, C3Web::View path) {
        const std::string url = base + std::string(path);
        if (C3Web::starts(base, "https://")) {
            esp_http_client_config_t config{};
            config.url = url.c_str();
            config.crt_bundle_attach = esp_crt_bundle_attach;
            config.disable_auto_redirect = true;
            config.timeout_ms = 3500;
            secure = esp_http_client_init(&config);
            if (!secure) return -1;
            esp_http_client_set_header(secure, "Accept-Encoding", "identity");
            if (esp_http_client_open(secure, 0) != ESP_OK) return -1;
            length = esp_http_client_fetch_headers(secure);
            if (esp_http_client_is_chunked_response(secure)) length = -1;
            esp_http_client_set_timeout_ms(secure, 300);
            return esp_http_client_get_status_code(secure);
        }
        http.useHTTP10(true);
        http.setReuse(false);
        http.setConnectTimeout(2200);
        http.setTimeout(3000);
        if (!http.begin(socket, url.c_str())) return -1;
        http.addHeader("Accept-Encoding", "identity");
        const int code = http.GET();
        length = http.getSize();
        return code;
    }

    int read(uint8_t* data, size_t size) {
        if (secure) {
            const int count = esp_http_client_read(secure, reinterpret_cast<char*>(data), size);
            if (count <= 0 && esp_http_client_is_complete_data_received(secure)) return EndOfBody;
            return count;
        }
        const int count = socket.available();
        if (count > 0) return socket.read(data, std::min<size_t>(size, count));
        return socket.connected() ? 0 : EndOfBody;
    }
};

enum class Result { Ok, End, Stop, Failed };
Result receiveBytes(Connection& stream, uint8_t* data, size_t n) {
    uint32_t last = millis();
    size_t pos = 0;
    while (pos < n) {
        if (key() == Back) return Result::Stop;
        const int got = stream.read(data+pos, n-pos);
        if (got > 0) {
            pos += got;
            last = millis();
            continue;
        }
        if (got == Connection::EndOfBody) return pos ? Result::Failed : Result::End;
        if (got < 0) return Result::Failed;
        if (millis()-last > 4000) return Result::Failed;
        delay(3);
    }
    return Result::Ok;
}

// Heap-backed to keep the app task's 8 KB stack free for WiFi and HTTP.
struct Buffers {
    uint8_t payload[Size];
    Receiver output;
};

const char* play(const std::string& base, const char* path, bool pico) {
    notice("Buffering...", pico ? "Decoder: RP2040" : "Decoder: ESP32-C3");
    std::unique_ptr<Buffers> buf(new(std::nothrow) Buffers);
    if (!buf) return "Not enough RAM";
    Connection c;
    int code = c.open(base, path);
    if (code != 200) return code == 503 ? "Server busy" : "Stream unavailable";
    uint8_t header[7];
    Result result = receiveBytes(c, header, sizeof header);
    if (result == Result::Stop) return nullptr;
    if (result != Result::Ok || memcmp(header, "C3V1", 4) || header[4] != 128 ||
        header[5] != 64 || !header[6] || header[6] > 30) return "Invalid C3V1 header";
    uint32_t next = millis();
    uint8_t id = 0;
    unsigned failures = 0;
    for (;;) {
        Key k = key();
        if (k == Back) return nullptr;
        if (k == Select) {
            release();
            notice("Paused", "OK Resume   ACT Back");
            while ((k = key()) != Select && k != Back) delay(10);
            if (k == Back) return nullptr;
            release();
            next = millis();
        }
        if (int32_t(millis()-next) < 0) { delay(3); continue; }
        uint8_t record[6];
        result = receiveBytes(c, record, sizeof record);
        if (result == Result::End || result == Result::Stop) return nullptr;
        if (result != Result::Ok) return "Stream timeout";
        unsigned n = read16(record);
        if (!n || n > Size || n % 2) return "Bad frame size";
        result = receiveBytes(c, buf->payload, n);
        if (result == Result::Stop) return nullptr;
        if (result != Result::Ok) return "Stream interrupted";
        uint32_t expected = read16(record+2) | (uint32_t(read16(record+4)) << 16);
        ++id;
        bool decoded;
        if (pico) {
            PicoBus bus;
            decoded = bus.decode(buf->payload, n, buf->output.frame, id);
        } else {
            buf->output.begin(id, n);
            buf->output.append(buf->payload, n, 0);
            decoded = buf->output.state == Ready;
        }
        if (decoded && checksum(buf->output.frame) == expected) {
            failures = 0;
            memcpy(display.getBufferPtr(), buf->output.frame, Size);
            display.sendChangedBuffer();
        } else if (++failures >= 3) {
            return decoded ? "Frame CRC failed" : pico ? "Pico decode / I2C" : "Invalid RLE data";
        }
        next += 1000 / header[6];
        if (int32_t(millis()-next) > 0) next = millis();
        delay(1);
    }
}

const char* readCatalog(const std::string& base, JsonDocument& doc) {
    std::unique_ptr<uint8_t[]> bytes;
    size_t size = 0;
    {
        Connection c;
        const int code = c.open(base, CatalogPath);
        if (code != 200)
            return code >= 300 && code < 400 ? "Use final server URL" : "Catalog unavailable";
        if (!c.length || c.length > static_cast<int>(CatalogLimit)) return "Catalog size error";
        const size_t capacity = c.length > 0 ? static_cast<size_t>(c.length) : CatalogLimit + 1;
        bytes.reset(new(std::nothrow) uint8_t[capacity]);
        if (!bytes) return "Not enough RAM";

        uint32_t last = millis();
        while (size < capacity) {
            if (key() == Back) return "";
            const int count = c.read(bytes.get() + size, std::min<size_t>(512, capacity - size));
            if (count == Connection::EndOfBody && c.length < 0) break;
            if (count < 0 || millis()-last > 4000) return "Catalog interrupted";
            if (count) {
                size += count;
                last = millis();
            } else delay(3);
        }
    }
    if (!size || size > CatalogLimit) return "Catalog size error";
    const auto* str = reinterpret_cast<const char*>(bytes.get());
    if (deserializeJson(doc, str, size, DeserializationOption::NestingLimit(3)))
        return "Catalog JSON error";
    return nullptr;
}

const char* catalog(const std::string& base, bool pico) {
    if (base.empty()) return "Set Server URL first";
    if (WiFi.status() != WL_CONNECTED) return "Connect WiFi first";
    if (pico && !PicoBus().status()) return "Check Pico firmware";
    if (C3Web::starts(base, "https://") && time(nullptr) < 1704067200) {
        notice("Syncing clock...", "ACT Cancel");
        configTime(0, 0, "pool.ntp.org", "time.google.com");
        const uint32_t started = millis();
        while (time(nullptr) < 1704067200) {
            if (key() == Back) return nullptr;
            if (millis()-started > 8000) return "Clock sync failed";
            delay(40);
        }
    }
    char address[26];
    snprintf(address, sizeof address, "%.25s", base.c_str());
    notice("Loading catalog...", address);
    JsonDocument doc;
    if (const char* error = readCatalog(base, doc)) return *error ? error : nullptr;
    JsonArray items = doc.as<JsonArray>();
    unsigned count = items.size();
    if (!count) return "No videos";
    unsigned pos = 0;
    for (;;) {
        char label[28];
        snprintf(label, sizeof label, "%s   %u/%u", pico ? "RP2040" : "ESP32-C3", pos+1, count);
        title(label);
        for (unsigned i = pos/4*4; i < count && i < pos/4*4+4; ++i) {
            snprintf(label, sizeof label, "%c %.22s", i == pos ? '>' : ' ', items[i]["title"] | "?");
            display.drawStr(1, 21+10*(i%4), label);
        }
        display.drawStr(1, 63, "OK Play     ACT Back");
        display.sendBuffer();
        Key k;
        while ((k = key()) == None) delay(8);
        release();
        if (k == Back) return nullptr;
        if (k == Up) pos = (pos+count-1)%count;
        if (k == Down) pos = (pos+1)%count;
        if (k == Select) {
            const char* path = items[pos]["url"] | "";
            const C3Web::View video(path);
            if (!C3Web::starts(video, "/v/") || video.size() > 96 ||
                video.find("..") != video.npos ||
                video.substr(3).find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") != video.npos ||
                video.size() <= 7 || video.substr(video.size() - 4) != ".c3v") return "Invalid video URL";
            const char* error = play(base, path, pico);
            release();
            if (error) { notice(error); delay(1300); }
        }
    }
}
}

void runOnlinePlayer() {
    auto server = loadServer();
    int selected = 0;
    const auto viewCatalog = [&](bool pico) {
        if (const char* error = catalog(server, pico)) {
            notice(error, "Check C3Video server");
            delay(1600);
        }
        release();
    };
    release();
    if (WiFi.status() == WL_CONNECTED && !server.empty()) viewCatalog(false);
    for (;;) {
        title("Online Player");
        display.drawStr(5, 23, selected == 0 ? "> ESP32-C3 decoder" : "  ESP32-C3 decoder");
        display.drawStr(5, 34, selected == 1 ? "> RP2040 decoder" : "  RP2040 decoder");
        display.drawStr(5, 45, selected == 2 ? "> Server URL" : "  Server URL");
        const char* host = server.empty() ? "No server configured" :
                           server.c_str() + server.find("://") + 3;
        char status[25];
        snprintf(status, sizeof status, "%.24s", host);
        display.drawStr(5, 54, status);
        display.drawStr(1, 63, selected == 2 ? "OK Edit      ACT Exit" : "OK Catalog   ACT Exit");
        display.sendBuffer();
        Key k;
        while ((k = key()) == None) delay(8);
        release();
        if (k == Back) return;
        if (k == Up || k == Down) selected = (selected + (k == Up ? 2 : 1)) % 3;
        if (k == Select) {
            if (selected == 2) editServer(server);
            else viewCatalog(selected == 1);
        }
    }
}
