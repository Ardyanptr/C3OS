#pragma once
#include <Arduino.h>

struct MockFS {
    std::vector<uint8_t> bytes;
    bool fail = false;
    struct File {
        MockFS& fs;
        size_t pos = 0;
        operator bool() const { return true; }
        bool isDirectory() const { return false; }
        size_t size() const { return fs.bytes.size(); }
        size_t read(uint8_t* dst, size_t n) {
            if (fs.fail && pos) return 0;
            assert(pos + n <= size());
            memcpy(dst, fs.bytes.data() + pos, n);
            pos += n;
            return n;
        }
    };
    File open(const char*, const char*) { return {*this}; }
};
inline MockFS LittleFS;
