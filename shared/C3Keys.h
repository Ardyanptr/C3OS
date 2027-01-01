#pragma once
#include <stdint.h>
#include <string.h>

namespace C3Keys {
constexpr uint8_t Tag = 0x77, Version = 1, Ask = 1, Read = 2;
constexpr unsigned Width = 11, Count = 3, Learned = 6;
constexpr unsigned RequestBytes = 4 + 2 * Width + 3 * Learned;
constexpr unsigned ReplyBytes = 5 + Width; // Fits the Pico's 16-byte FIFO.

inline bool letter(char c) { return c >= 'a' && c <= 'z'; }
inline bool wordByte(char c) { return letter(c) || (c >= '0' && c <= '9') || c == '-'; }

inline uint16_t wordId(const char* word) {
    uint16_t id = 5381;
    while (*word) id = uint16_t((id * 33u) ^ uint8_t(*word++));
    return id;
}

inline bool validWord(const char* word, bool emptyAllowed) {
    if (!memchr(word, 0, Width) || (!*word && !emptyAllowed)) return false;
    for (; *word; ++word) if (!wordByte(*word)) return false;
    return true;
}
}
