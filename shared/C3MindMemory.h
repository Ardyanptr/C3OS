#pragma once
#include "C3Mind.h"

namespace C3Mind {
struct Fact {
    char subject[Width], value[Width];
    uint8_t relation;
};
struct Memory {
    Fact facts[32] = {
        {"indonesia","jakarta",Capital}, {"jepang","tokyo",Capital},
        {"prancis","paris",Capital}, {"italia","roma",Capital},
        {"langit","biru",Color}, {"rumput","hijau",Color},
        {"rp2040","klasifikasi",Function}, {"esp8266","klasifikasi",Function},
        {"esp32c3","penalaran",Function}
    };
    const char* lookup(const char* subject, unsigned relation) const {
        for (const auto& f : facts)
            if (f.relation==relation && !strcmp(f.subject,subject)) return f.value;
        return nullptr;
    }
    bool teach(const Tokens& t) {
        if (t.n!=4) return false;
        unsigned r=1;
        while (r<Count && strcmp(names[r],t.word[2])) ++r;
        if (r==Count) return false;
        for (auto& f : facts) {
            if (!f.relation || (r==f.relation && !strcmp(t.word[1],f.subject))) {
                strcpy(f.subject,t.word[1]);
                strcpy(f.value,t.word[3]);
                f.relation=r;
                return true;
            }
        }
        return false;
    }
    // Relations are evaluated from the subject outward, e.g. ibu ayah rina.
    bool answer(const Tokens& t, uint32_t labels, char* out, size_t capacity) const {
        if (t.n<2) return false;
        const char* current=t.word[t.n-1];
        unsigned steps=0;
        size_t used=0;
        for (int i=int(t.n)-2; i>=0; --i) {
            unsigned r=(labels>>(3*i))&7;
            if (!r) {
                if (steps) break;
                continue;
            }
            const char* next=lookup(current,r);
            if (!next) return false;
            int len=snprintf(out+used,capacity-used,"%s%s %s = %s.",steps?" ":"",names[r],current,next);
            if (len<0 || size_t(len)>=capacity-used) return false;
            used+=len;
            ++steps;
            current=next;
        }
        return steps>0;
    }
};
}
