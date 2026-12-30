#pragma once
#include <stdint.h>
namespace PhoneLink {
struct View {
    bool connected, charging, playing;
    int battery;
    uint8_t count, supported;
    char model[32], player[32], title[64], artist[40];
    char app[28], sender[35], message[90];
};
void enable(bool on);
void shutdown();
bool enabled();
const char* lastError();
bool paired();
bool openPairing();
void closePairing();
void forget();
int passkey();
bool comparisonPending();
bool confirmComparison(bool accept);
void snapshot(View& view, unsigned index);
bool command(uint8_t code);
bool takeToast();
void preferences(uint8_t limit, bool toast);
}
