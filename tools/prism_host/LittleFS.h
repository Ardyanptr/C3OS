#pragma once
#include "Arduino.h"
struct File {
    std::string body;
    size_t pos = 0;
    operator bool() { return true; }
    size_t size() { return body.size(); }
    size_t read(uint8_t* p, size_t n) {
        n = std::min(n, size() - pos);
        memcpy(p, body.data() + pos, n);
        pos += n;
        return n;
    }
    size_t write(const uint8_t*, size_t n) { return n; }
    size_t write(uint8_t) { return 1; }
    size_t print(String s) { return s.size(); }
    int read() { return 0; }
    void close() {}
    String readString() { return ""; }
    String readStringUntil(char) { return ""; }
};
struct {
    std::string script;
    File open(std::string path, const char* mode = "r") {
        return File{path.find("/value") != std::string::npos ? "" : script};
    }
    bool exists(String) { return false; }
    bool mkdir(String) { return true; }
    bool remove(String) { return true; }
    unsigned usedBytes() { return 123456; }
    unsigned totalBytes() { return 983040; }
} LittleFS;
