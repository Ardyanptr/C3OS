#pragma once

#include <Arduino.h>

namespace C3DOS {
void handleDeploy(const String& inputBuffer);
void dosRunStressTest();
void dosCommandEepromRead(const String& inputBuffer);
void dosCommandEepromWrite(const String& inputBuffer);
void dosCommandEepromInfo();
void dosCommandEepromSave();
void dosCommandEepromLoad();
void dosCommandEepromFlash();
}
