#pragma once
#include "Session.h"

namespace rcpm::C3NET {
// Only station diagnostics. The shell never acquires another app's socket.
int station(Session&);
int diagnostics(Session&);
bool connected();
void close();
void releaseSocket();
}  // namespace rcpm::C3NET
