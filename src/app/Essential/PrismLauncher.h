#ifndef PRISM_LAUNCHER
#define PRISM_LAUNCHER

#include <Arduino.h>
#include "config/config.h"

void runPrismLauncher();
void openPrismPackage(const char* path);

#endif

void openPrismSlot(int slot, bool launch);
