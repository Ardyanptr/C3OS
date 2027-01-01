#pragma once
#include "../../shared/C3VMProtocol.h"

namespace Controller {
void vmRequest(const EC::Request& request, EC::Reply& reply);
void vmTest();
void vmLog(bool force = false);
}
