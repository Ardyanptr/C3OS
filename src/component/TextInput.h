#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../../../shared/C3Keys.h"

namespace TextInput {
constexpr unsigned RemoteMax = 96;
bool begin(bool sensitive);
void end();
void cancelOwner(void* task);
bool active();
bool offer(const char* text, size_t size);
size_t take(char (&text)[RemoteMax + 1]);

struct Suggestions {
    char words[C3Keys::Count][C3Keys::Width]{};
};
void predict(const char* prefix, const char* previous);
bool result(Suggestions& suggestions);
void pollPico();
const char* history(unsigned index);
void remember(const char* text);
}
