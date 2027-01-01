#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "../../shared/C3Keys.h"

namespace KeyboardHost {
namespace {
using namespace C3Keys;
struct Entry { char word[Width]; uint8_t weight; };
#include "KeyboardLexicon.h"

constexpr unsigned LexiconSize = sizeof(lexicon) / sizeof(lexicon[0]);
struct Context { const char* previous; const char* next; };
constexpr Context contexts[] = {
    {"buka","aplikasi"}, {"buka","file"}, {"cari","file"}, {"jalankan","aplikasi"},
    {"selamat","pagi"}, {"terima","kasih"}, {"wifi","status"}, {"wifi","scan"},
    {"net","status"}, {"net","scan"}, {"set","wifi"}, {"set","volume"},
    {"open","file"}, {"play","video"}, {"show","status"}, {"save","file"},
    {"restart","system"}, {"turn","on"}, {"how","are"}, {"are","you"},
    {"good","morning"}, {"upload","firmware"}, {"cek","status"},
};

volatile bool pending, prepared, reading;
uint8_t query[RequestBytes], readId, slot, answerId;
char answers[Count][Width]{};

unsigned score(const Entry& entry, const char* previous, const uint8_t* learned) {
    unsigned rank = entry.weight;
    const uint16_t id = wordId(entry.word);
    for (unsigned i = 0; i < Learned; ++i, learned += 3) {
        if (id == (uint16_t(learned[1]) << 8 | learned[0]))
            rank += min(15u, unsigned(learned[2])) * 3;
    }
    for (const auto& context : contexts)
        if (!strcmp(previous, context.previous) && !strcmp(entry.word, context.next))
            rank += 24;
    return rank;
}
}

inline void cancelReply() { reading = false; }

inline bool receive(const uint8_t* frame, unsigned size) {
    if (!size || frame[0] != Tag) return false;
    if (size < 4 || frame[1] != Version) return true;
    if (frame[2] == Ask && size == RequestBytes) {
        memcpy(query, frame, RequestBytes);
        pending = true;
        prepared = false;
    } else if (frame[2] == Read && size == 5 && frame[4] < Count) {
        readId = frame[3];
        slot = frame[4];
        reading = true;
    }
    return true;
}

inline bool reply() {
    if (!reading) return false;
    reading = false;
    uint8_t frame[ReplyBytes]{Tag, Version, readId, slot};
    if (prepared && readId == answerId) {
        frame[4] = 1;
        memcpy(frame + 5, answers[slot], Width);
    }
    Wire1.write(frame, sizeof frame);
    return true;
}

inline void poll() {
    if (!pending) return;
    uint8_t frame[RequestBytes];
    noInterrupts();
    memcpy(frame, query, sizeof frame);
    pending = false;
    interrupts();
    const auto* prefix = reinterpret_cast<const char*>(frame + 4);
    const char* previous = prefix + Width;
    if (!validWord(prefix, true) || !validWord(previous, true)) return;

    unsigned lo = 0, hi = LexiconSize;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        if (strcmp(lexicon[mid].word, prefix) < 0) lo = mid + 1;
        else hi = mid;
    }
    unsigned ranks[Count]{};
    const Entry* best[Count]{};
    const size_t size = strlen(prefix);
    for (unsigned i = lo; i < LexiconSize && !strncmp(lexicon[i].word, prefix, size); ++i) {
        const auto& entry = lexicon[i];
        if (size && !strcmp(entry.word, prefix)) continue;
        const unsigned rank = score(entry, previous, frame + 4 + 2 * Width);
        for (unsigned j = 0; j < Count; ++j) {
            if (rank <= ranks[j]) continue;
            for (unsigned k = Count - 1; k > j; --k) {
                ranks[k] = ranks[k - 1];
                best[k] = best[k - 1];
            }
            ranks[j] = rank;
            best[j] = &entry;
            break;
        }
    }

    noInterrupts();
    if (!pending) {
        for (unsigned i = 0; i < Count; ++i) {
            memset(answers[i], 0, Width);
            if (best[i]) memcpy(answers[i], best[i]->word, Width);
        }
        answerId = frame[3];
        prepared = true;
    }
    interrupts();
}
}
