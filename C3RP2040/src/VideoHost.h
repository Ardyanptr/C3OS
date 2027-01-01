#pragma once
#include <Wire.h>
#include "../../shared/C3Video.h"

namespace VideoHost {
using namespace C3Video;
static Receiver decoder;
static uint8_t response[Block], responseLen;

inline bool receive(const uint8_t* p, int n) {
    responseLen = 0;
    if (!n || p[0] != Tag) return false;
    if (n < 2) return true;
    switch (p[1]) {
        case Begin:
            if (n == 5) decoder.begin(p[2], read16(p+3));
            break;
        case Data:
            if (n > 4 && n <= 4 + Chunk) decoder.append(p+4, n-4, read16(p+2));
            break;
        case Status:
            response[0] = Tag;
            response[1] = Version;
            response[2] = decoder.id;
            response[3] = decoder.state;
            responseLen = 4;
            break;
        case Read:
            if (n == 3 && p[2] < Size / Block && decoder.state == Ready) {
                memcpy(response, decoder.frame + p[2] * Block, Block);
                responseLen = Block;
            }
            break;
    }
    return true;
}

inline bool reply() {
    if (!responseLen) return false;
    Wire1.write(response, responseLen);
    responseLen = 0;
    return true;
}
}
