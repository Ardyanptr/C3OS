#pragma once
#include <Arduino.h>

enum SystemMode
{
    MODE_NORMAL = 0,
    MODE_STOPPED = 1,
    MODE_BEACON_SPAM = 10,
    MODE_CHAOS_STORM = 11,
    MODE_ECHO_SNIFFER = 12,
    MODE_IR_TRANSMITTER = 13,
    MODE_TELNET_SHELL = 14,
    MODE_BENCHMARK = 15
};

extern SystemMode currentMode;