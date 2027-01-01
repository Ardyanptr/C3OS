#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>

namespace C3Mind {
constexpr uint8_t Ask = 0x71, Read = 0x72, Limit = 8, Width = 16;
constexpr unsigned MaxText = 28;
enum Relation { Unknown, Father, Mother, Home, Capital, Job, Color, Function, Count };
static const char* const names[] = {"?", "ayah", "ibu", "kota", "ibukota", "profesi", "warna", "fungsi"};
struct Tokens {
    char word[Limit][Width] = {};
    unsigned n = 0;
    bool parse(const char* s) {
        n = 0;
        unsigned len = 0;
        for (;; ++s) {
            char c = *s;
            if (c >= 'A' && c <= 'Z') c += 32;
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
                if (n == Limit || len >= Width-1) return false;
                word[n][len++] = c;
            } else {
                if (len) { word[n++][len] = 0; len = 0; }
                if (!c) return n != 0;
            }
        }
    }
};

// Signed multiclass perceptron. Boundary bigrams and trigrams share a
// fixed feature table. Each board uses a different hash to reduce collisions.
class Model {
    int8_t weights[512][Count] = {};
    unsigned seed;
    uint16_t features[Width*2+1];
    unsigned extract(const char* word) {
        unsigned n = 0, prev = '^', older = 0;
        for (unsigned i = 0; i < Width; ++i) {
            unsigned c = word[i] ? (unsigned char)word[i] : '$';
            unsigned h = prev * seed + c;
            features[n++] = h % 512;
            if (older) features[n++] = (h + older * seed * seed) % 512;
            if (!word[i]) break;
            older = prev; prev = c;
        }
        return n;
    }
    void score(unsigned n, int* scores) {
        for (unsigned j=0; j<n; ++j)
            for (unsigned k=0; k<Count; ++k) scores[k] += weights[features[j]][k];
    }
public:
    explicit Model(unsigned salt) : seed(salt) {
        static const char* const samples[Count] = {
            "siapa apa di mana dari yang itu nya berapa kapan apakah dimana sebutkan tolong",
            "ayah bapak papa ayahnya bapaknya bokap",
            "ibu bunda mama ibunya bundanya mamanya",
            "kota tinggal tinggalnya domisili alamat kediaman",
            "ibukota ibukotanya kapital",
            "profesi pekerjaan kerja pekerjaannya profesinya kerjanya",
            "warna warnanya berwarna",
            "fungsi gunanya kegunaan fungsinya tugas peran"
        };
        for (int epoch=0; epoch<12; ++epoch) {
            for (unsigned label=0; label<Count; ++label) {
                const char* p = samples[label];
                while (*p) {
                    char w[Width] = {};
                    unsigned len=0;
                    while (*p && *p!=' ') w[len++]=*p++;
                    if (*p) ++p;
                    unsigned n=extract(w);
                    int scores[Count]={};
                    score(n,scores);
                    unsigned rival = label ? 0 : 1;
                    for (unsigned k=0;k<Count;++k)
                        if (k!=label && scores[k]>scores[rival]) rival=k;
                    if (scores[label]-scores[rival] < int(n)*2) {
                        for (unsigned j=0;j<n;++j) {
                            ++weights[features[j]][label];
                            --weights[features[j]][rival];
                        }
                    }
                }
            }
        }
    }
    unsigned predict(const char* w) {
        int scores[Count]={};
        unsigned n=extract(w);
        score(n,scores);
        unsigned best=0;
        for (unsigned k=1;k<Count;++k) if (scores[k]>scores[best]) best=k;
        return scores[best] >= int(n) ? best : 0;
    }
    uint32_t classify(const Tokens& t) {
        uint32_t result=0;
        for (unsigned i=0;i<t.n;++i) result |= predict(t.word[i]) << (3*i);
        return result;
    }
};
inline uint32_t vote(uint32_t local,uint32_t rp,uint32_t esp) {
    uint32_t result=0;
    for (unsigned i=0;i<Limit;++i) {
        uint32_t mask=7u<<(3*i);
        result |= ((rp&mask)==(esp&mask) ? rp : local)&mask;
    }
    return result;
}
}
