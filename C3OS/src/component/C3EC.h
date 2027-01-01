#pragma once
#include "../../../shared/C3ECProtocol.h"
#include "../../../shared/C3VMProtocol.h"

namespace C3EC {
void begin();
void stage(EC::Stage value);
struct StageRecord { uint32_t ms; EC::Stage stage; };
bool recentStage(unsigned age, StageRecord& out);
void sleep(bool deep);
void wake();
void prismCount(uint8_t n);
bool online();
VM::Error vmCommand(EC::Request& request, VM::Status& status);
using VMProgress = bool (*)(size_t done, size_t total);
VM::Error vmLoad(const char* path, VM::Status& status, VMProgress progress = nullptr);
const char* vmFile();
VM::Error vmOutput(uint32_t cursor, EC::Reply& reply);
bool read(uint32_t address, void* out, size_t n);
bool write(uint32_t address, const void* src, size_t n);
}  // namespace C3EC
