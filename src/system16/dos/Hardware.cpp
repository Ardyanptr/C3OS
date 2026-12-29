#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_system.h>

#include <memory>

#include "Session.h"
#include "component/rp2040link.h"
#include "config/config.h"

namespace rcpm {
static int frequency(Session& s, unsigned mhz) {
    if (mhz != 80 && mhz != 160) return s.fail("expected 80 or 160 MHz", Usage);
    if (s.dry()) return OK;
    if (!setCpuFrequencyMhz(mhz) || getCpuFrequencyMhz() != mhz)
        return s.fail("clock change rejected");
    s.emit("CPU", "%u MHz", mhz);
    return OK;
}
static int contrast(Session& s, unsigned value) {
    if (!value || value > 255) return s.fail("contrast range 1..255", Usage);
    if (s.dry()) return OK;
    RP2040Link::BusLock lock;
    if (!lock.held) return s.fail("I2C unavailable", Unavailable);
    Wire.beginTransmission(0x3c);
    if (Wire.endTransmission()) return s.fail("OLED did not acknowledge", Unavailable);
    display.setContrast(value);
    s.contrast = value;
    return OK;
}
int config(Session& s) {
    const auto& a = s.args;
    const char* key = a.get("key", "");
    bool cpu = !strcmp(key, "frequency"), oled = !strcmp(key, "contrast");
    if (*key && !cpu && !oled) return s.fail("unknown session key", Usage);
    if (a.is("config set")) {
        unsigned v = 0;
        if (!a.integer("value", 1, 255, v)) return s.fail("invalid value", Usage);
        return cpu ? frequency(s, v) : contrast(s, v);
    }
    unsigned f = getCpuFrequencyMhz();
    if (a.is("config validate") && f != 80 && f != 160) return s.fail("unsupported session clock");
    if (!oled) s.emit("CONFIG", "frequency=%u", f);
    if (!cpu) s.emit("CONFIG", "contrast=%d", s.contrast < 0 ? 200 : s.contrast);
    return OK;
}
static int memoryTest(Session& s) {
    unsigned n = 0;
    if (!s.args.integer("size", 1, 16384, n)) return s.fail("size range 1..16384", Usage);
    if (s.dry()) return OK;
    if (ESP.getFreeHeap() < n + 16384) return s.fail("insufficient reserve");
    std::unique_ptr<uint8_t[]> owner(new (std::nothrow) uint8_t[n]);
    if (!owner) return s.fail("allocation failed");
    volatile uint8_t* p = owner.get();
    for (unsigned pattern : {0x55u, 0xaau}) {
        for (unsigned i = 0; i < n; i++) p[i] = uint8_t(i ^ pattern);
        for (unsigned i = 0; i < n; i++)
            if (p[i] != uint8_t(i ^ pattern)) return s.fail("memory mismatch");
        if (!s.poll()) return s.interrupted;
    }
    s.emit("MEM", "verified %u allocated bytes", n);
    return OK;
}
int hardware(Session& s) {
    const auto& a = s.args;
    if (a.is("hwinfo")) {
        s.emit("CHIP", "%s rev=%u cores=%u flash=%u", ESP.getChipModel(), ESP.getChipRevision(),
               ESP.getChipCores(), unsigned(ESP.getFlashChipSize()));
        if (s.verbose())
            s.emit("SDK", "%s sketch=%u", ESP.getSdkVersion(), unsigned(ESP.getSketchSize()));
    }
    if (a.is("hwinfo") || a.is("cpu info") || a.is("power status")) {
        s.emit("CPU", "%u MHz reset=%d", unsigned(getCpuFrequencyMhz()), int(esp_reset_reason()));
        return OK;
    }
    if (a.is("cpu set")) {
        unsigned f = 0;
        if (!a.integer("frequency", 80, 160, f)) return s.fail("invalid frequency", Usage);
        return frequency(s, f);
    }
    if (a.is("power set")) {
        const char* p = a.get("profile");
        if (!strcmp(p, "balanced")) return frequency(s, 80);
        if (!strcmp(p, "performance")) return frequency(s, 160);
        return s.fail("unknown profile", Usage);
    }
    if (a.is("mem test")) return memoryTest(s);
    if (a.is("mem") || a.is("mem info")) {
        s.emit("MEM", "free=%u total=%u", unsigned(ESP.getFreeHeap()), unsigned(ESP.getHeapSize()));
        if (s.verbose())
            s.emit("MEM", "minimum=%u largest=%u", unsigned(ESP.getMinFreeHeap()),
                   unsigned(ESP.getMaxAllocHeap()));
        return OK;
    }
    if (a.is("sensor list")) {
        s.emit("SENSOR", "temperature (internal)");
        return OK;
    }
    if (a.is("sensor test")) {
        if (strcmp(a.get("name"), "temperature")) return s.fail("sensor unavailable", Unavailable);
        float temp = temperatureRead();
        if (!isfinite(temp) || temp < -40 || temp > 125)
            return s.fail("no valid sample", Unavailable);
        s.emit("SENSOR", "chip temperature %d tenths C", int(temp * 10));
        return OK;
    }
    if (a.is("button test")) {
        unsigned seconds = 10;
        if (!a.integer("duration", 1, 60, seconds)) return s.fail("duration 1..60 seconds", Usage);
        if (s.dry()) return OK;
        if (!a.has("timeout")) s.args.timeout = seconds * 1000 + 500;
        int last = -1;
        while (millis() - s.start < 1000 * seconds && s.poll(false)) {
            int mask = !digitalRead(BUTTON_UP) | (!digitalRead(BUTTON_DOWN) << 1) |
                       (!digitalRead(BUTTON_OK) << 2) | (!digitalRead(BUTTON_ACTION) << 3);
            if (mask != last)
                s.emit("BUTTON", "UP=%d DOWN=%d OK=%d ACTION=%d", mask & 1, (mask >> 1) & 1,
                       (mask >> 2) & 1, mask >> 3);
            last = mask;
            delay(15);
        }
        return OK;
    }
    if (a.is("display set")) {
        unsigned value = 0;
        if (!a.integer("contrast", 1, 255, value)) return s.fail("invalid contrast", Usage);
        return contrast(s, value);
    }
    if (a.is("display test")) {
        if (strcmp(a.get("pattern", "checkerboard"), "checkerboard"))
            return s.fail("unknown pattern", Usage);
        if (s.dry()) return OK;
        {
            RP2040Link::BusLock lock;
            if (!lock.held) return s.fail("I2C unavailable", Unavailable);
            Wire.beginTransmission(0x3c);
            if (Wire.endTransmission()) return s.fail("OLED absent", Unavailable);
        }
        display.clearBuffer();
        for (int y = 0; y < 64; y += 8)
            for (int x = 0; x < 128; x += 8)
                if ((x + y) % 16) display.drawBox(x, y, 8, 8);
        display.sendBuffer();
        while (millis() - s.start < 1000 && s.poll()) delay(5);
        return OK;
    }
    if (!i2cMutex) return s.fail("I2C unavailable", Unavailable);
    if (a.is("i2c status")) {
        s.emit("I2C", "SDA=%d SCL=%d Hz=%u", SDA_PIN, SCL_PIN, unsigned(Wire.getClock()));
        return OK;
    }
    if (s.dry()) return OK;
    bool single = a.is("eeprom") || a.is("eeprom info");
    unsigned found = 0;
    for (int i = single ? EEPROM_ADDR : 8; i <= (single ? EEPROM_ADDR : 119); ++i) {
        if (!s.poll()) return s.interrupted;
        int error;
        {
            RP2040Link::BusLock lock;
            if (!lock.held) return s.fail("I2C busy", Unavailable);
            Wire.beginTransmission(i);
            error = Wire.endTransmission();
        }
        if (!error) {
            ++found;
            s.emit("I2C", "ACK 0x%02x", i);
        } else if (error == 5)
            return s.fail("bus timeout", Timeout);
    }
    if (single && !found) return s.fail("EEPROM unavailable", Unavailable);
    if (single)
        s.emit("EEPROM", "configured capacity=%d bytes", EEPROM_SIZE);
    else
        s.emit("I2C", "devices=%u", found);
    return OK;
}
}  // namespace rcpm
