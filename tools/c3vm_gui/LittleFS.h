#pragma once
#include <Arduino.h>
#include <string>

struct GuiFS {
    struct Item { std::string path; bool dir; std::vector<uint8_t> data; };
    std::vector<Item> items{{"/", true, {}}, {"/saved.txt", false, {1, 2}}};
    struct File {
        GuiFS* fs = nullptr;
        size_t index = 0, pos = 0;
        operator bool() const { return fs; }
        Item& item() { return fs->items.at(index); }
        bool isDirectory() { return item().dir; }
        const char* path() { return item().path.c_str(); }
        size_t size() { return item().data.size(); }
        size_t read(uint8_t* dst, size_t n) {
            assert(pos + n <= size());
            memcpy(dst, item().data.data() + pos, n);
            pos += n;
            return n;
        }
        size_t write(const uint8_t* data, size_t n) {
            item().data.assign(data, data + n);
            return n;
        }
        File openNextFile() {
            while (++pos < fs->items.size()) {
                auto& p = fs->items[pos].path;
                if (p.substr(0, std::max<size_t>(1, p.rfind('/'))) == item().path)
                    return {fs, pos};
            }
            return {};
        }
        void close() {}
    };
    File open(const char* path, const char* mode) {
        for (size_t i = 0; i < items.size(); ++i)
            if (items[i].path == path) {
                assert(*mode == 'r');
                return {this, i};
            }
        if (*mode != 'w') return {};
        items.push_back({path, false, {}});
        return {this, items.size() - 1};
    }
    bool exists(const char* path) { return open(path, "r"); }
    bool mkdir(const char* path) { items.push_back({path, true, {}}); return true; }
    void remove(const char*) { assert(false); }
};
inline GuiFS LittleFS;
