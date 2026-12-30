#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <algorithm>
#include <memory>
#include <new>
#include "component/process_manager.h"
#include "component/rp2040link.h"
#include "system16/Desk.h"
#include "../../../../shared/C3Video.h"

namespace {
using namespace C3Video;
#ifndef C3VIDEO_SERVER
#define C3VIDEO_SERVER "http://192.168.100.2:8765"
#endif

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
    WiFiClient socket;
    HTTPClient http;
    ~Connection() { http.end(); socket.stop(); }
    int open(const char* path) {
        http.useHTTP10(true);
        http.setReuse(false);
        http.setConnectTimeout(2200);
        http.setTimeout(3000);
        if (!http.begin(socket, String(C3VIDEO_SERVER) + path)) return -1;
        return http.GET();
    }
};

enum class Result { Ok, End, Stop, Failed };
Result receiveBytes(WiFiClient& stream, uint8_t* data, size_t n) {
    uint32_t last = millis();
    size_t pos = 0;
    while (pos < n) {
        int available = stream.available();
        if (available > 0) {
            int got = stream.read(data+pos, std::min<size_t>(n-pos, available));
            if (got > 0) {
                pos += got;
                last = millis();
                continue;
            }
        }
        if (!stream.connected() && !stream.available()) return pos ? Result::Failed : Result::End;
        if (key() == Back) return Result::Stop;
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

const char* play(const char* path, bool pico) {
    notice("Buffering...", pico ? "Decoder: RP2040" : "Decoder: ESP32-C3");
    std::unique_ptr<Buffers> buf(new(std::nothrow) Buffers);
    if (!buf) return "Not enough RAM";
    Connection c;
    int code = c.open(path);
    if (code != 200) return code == 503 ? "Server busy" : "Stream unavailable";
    auto& stream = c.http.getStream();
    uint8_t header[7];
    Result result = receiveBytes(stream, header, sizeof header);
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
        result = receiveBytes(stream, record, sizeof record);
        if (result == Result::End || result == Result::Stop) return nullptr;
        if (result != Result::Ok) return "Stream timeout";
        unsigned n = read16(record);
        if (!n || n > Size || n % 2) return "Bad frame size";
        result = receiveBytes(stream, buf->payload, n);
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

const char* catalog(bool pico) {
    if (WiFi.status() != WL_CONNECTED) return "Connect WiFi first";
    notice("Loading catalog...", C3VIDEO_SERVER);
    if (pico && !PicoBus().status()) return "Check Pico firmware";
    JsonDocument doc;
    {
        Connection c;
        if (c.open("/catalog.json") != 200) return "Server unreachable";
        if (c.http.getSize() <= 0 || c.http.getSize() > 8192) return "Catalog size error";
        if (deserializeJson(doc, c.http.getStream(), DeserializationOption::NestingLimit(3)))
            return "Catalog JSON error";
    }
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
            if (strncmp(path, "/v/", 3) || strpbrk(path, "\r\n ")) return "Invalid video URL";
            const char* error = play(path, pico);
            release();
            if (error) { notice(error); delay(1300); }
        }
    }
}
}

void runOnlinePlayer() {
    bool pico = false;
    release();
    for (;;) {
        title("Online Player / Decoder");
        display.drawStr(5, 28, pico ? "  ESP32-C3" : "> ESP32-C3");
        display.drawStr(5, 42, pico ? "> RP2040 Pico" : "  RP2040 Pico");
        display.drawStr(1, 63, "OK Catalog   ACT Exit");
        display.sendBuffer();
        Key k;
        while ((k = key()) == None) delay(8);
        release();
        if (k == Back) return;
        if (k == Up || k == Down) pico = !pico;
        if (k == Select) {
            const char* error = catalog(pico);
            if (error) { notice(error, "Check C3Video server"); delay(1600); }
        }
    }
}
