#include "dos/Session.h"
#include "esp_rom_crc.h"

namespace {
void liveConsole(String line) {
    static rcpm::Session session;
    Serial.println("@D RC BEGIN");
    if (line == "exit") {
        session = rcpm::Session{};
        Serial.println("Session closed");
    } else if (line.length() >= rcpm::MaxLine) {
        Serial.println("Command too long");
    } else {
        char input[rcpm::MaxLine];
        line.toCharArray(input, sizeof(input));
        session.live = true;
        session.mounted = LittleFS.totalBytes() != 0;
        session.execute(input);
        rcpm::wipe(input, sizeof(input));
    }
    Serial.println("\n@D RC END");
}

// One USB client, one pending file. Publish only after rereading the staged bytes.
struct Transfer {
    static constexpr const char* temp = "/.c3desk-upload.part";
    File file;
    String path;
    unsigned size = 0, offset = 0;
    uint32_t last = 0;

    void abort(const char* reason) {
        if (path.length()) {
            file.close();
            LittleFS.remove(temp);
            path = "";
        }
        Serial.printf("@D PUT ERR %s\n", reason);
    }

    void expire() {
        if (path.length() && millis() - last > 15000) abort("Timeout");
    }

    void request(String line) {
        last = millis();
        unsigned n;
        int start = 0;
        if (line == "CANCEL") return abort("Dibatalkan");
        if (sscanf(line.c_str(), "START %u %n", &n, &start) == 1 && start) {
            if (path.length()) return abort("Transfer aktif");
            String dest = line.substring(start);
            if (!dest.startsWith("/") || dest.endsWith("/") || dest.length() > 180 ||
                dest.indexOf("/.") >= 0 || dest.indexOf("//") >= 0 || dest.indexOf('\\') >= 0 ||
                dest == "/init.lua") return abort("Path dilindungi atau tidak valid");
            if (LittleFS.exists(dest)) return abort("Nama sudah dipakai");
            if (LittleFS.exists(temp)) LittleFS.remove(temp);
            if (n > LittleFS.totalBytes() - LittleFS.usedBytes()) return abort("Ruang tidak cukup");
            file = LittleFS.open(temp, "w");
            if (!file) return abort("Gagal menulis LittleFS");
            path = dest;
            size = n;
            offset = 0;
        } else if (!file) {
            return abort("Tidak ada transfer");
        } else if (sscanf(line.c_str(), "DATA %u %n", &n, &start) == 1 && start) {
            uint8_t bytes[384];
            size_t len = 0;
            if (n != offset || mbedtls_base64_decode(bytes, sizeof(bytes), &len,
                    (const uint8_t*)line.c_str() + start, line.length() - start) ||
                !len || len > size - offset || file.write(bytes, len) != len)
                return abort("Blok data gagal");
            offset += len;
        } else if (sscanf(line.c_str(), "END %x", &n) == 1) {
            file.close();
            file = LittleFS.open(temp, "r");
            if (!file || offset != size || file.size() != size) return abort("Ukuran tidak cocok");
            uint32_t crc = 0;
            uint8_t buf[512];
            for (unsigned pos = 0; pos < size;) {
                unsigned len = min(512u, size - pos);
                if (file.read(buf, len) != len) return abort("Gagal membaca file");
                crc = esp_rom_crc32_le(crc, buf, len);
                pos += len;
                if (!(pos % 16384)) delay(1);
            }
            file.close();
            if (crc != n) return abort("CRC32 tidak cocok");
            if (LittleFS.exists(path) || !LittleFS.rename(temp, path)) return abort("Gagal menyimpan");
            path = "";
            Serial.println("@D PUT DONE");
            return;
        } else return abort("Format salah");
        Serial.printf("@D PUT ACK %u\n", offset);
    }
} transfer;
}
