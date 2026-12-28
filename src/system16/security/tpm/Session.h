#pragma once
#include "C3TPM.h"
namespace C3TPM {
State inspect();
bool enroll();
bool pending();
bool optionalDeviceMissing();
bool canEnroll();
void lock();
}  // namespace C3TPM
