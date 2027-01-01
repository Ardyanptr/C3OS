#pragma once
#include <Arduino.h>
#include "Framebuffer.h"
#include "../../shared/GPUProtocol.h"

namespace GPUDevice {
using namespace GPU;
using namespace GPUProto;

// Initialize GPU subsystem state (does NOT hijack Wire1 callbacks).
void begin();

// Call from loop() to drain queued draw commands.
void poll();

// Called from Wire1.onReceive() in main.cpp.
// Returns true if the frame belonged to GPUProto (prefixed with GPUProto::Tag).
bool receive(const uint8_t* data, int len);

// Called from Wire1.onRequest() in main.cpp.
// Returns true if GPUDevice wrote reply bytes into Wire1.
bool reply();

// Clears any pending GPU read/status response (call when non-GPU traffic arrives).
void cancelReply();

// Process a single draw command (opcode + arguments, without Tag byte).
bool processCommand(const uint8_t* cmd, int len);

} // namespace GPUDevice
