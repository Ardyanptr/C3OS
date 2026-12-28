#include "Prism.h"
#include <WiFi.h>
#include <lwip/sockets.h>
#include <atomic>

namespace Prism {
// Use the most recent measurement from the existing sensor owner.
static std::atomic<uint32_t> sample{0}, sampledAt{0};
void publishDistance(uint16_t mm) {
    sample = mm;
    sampledAt = millis();
}
int distance() {
    uint32_t mm = sample.load();
    return mm && mm < 8190 && millis() - sampledAt.load() < 3000 ? (int)mm : -1;
}

static void closeSocket(int& fd) {
    if (fd >= 0) lwip_close(fd);
    fd = -1;
}

static bool listenLocal(Instance& c) {
    if (c.listener >= 0) return true;
    if (WiFi.getMode() == WIFI_OFF) return true;
    int fd = lwip_socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;
    int reuse = 1;
    lwip_setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(8080);
    address.sin_addr.s_addr = INADDR_ANY;
    if (lwip_fcntl(fd, F_SETFL, O_NONBLOCK) < 0 ||
        lwip_bind(fd, (sockaddr*)&address, sizeof(address)) || lwip_listen(fd, 1)) {
        lwip_close(fd);
        return false;
    }
    c.listener = fd;
    return true;
}

// One connection, a bounded request and no filesystem or control endpoints.
static void serve(Instance& c) {
    if (c.listener < 0) return;
    if (c.client < 0) {
        c.client = lwip_accept(c.listener, nullptr, nullptr);
        if (c.client < 0) return;
        c.clientSince = millis();
        if (lwip_fcntl(c.client, F_SETFL, O_NONBLOCK) < 0) return closeSocket(c.client);
    }
    char request[64];
    int n = lwip_recv(c.client, request, sizeof(request), MSG_PEEK | MSG_DONTWAIT);
    if (n < 7 && n != 0 && millis() - c.clientSince < 1000) return;
    if (n >= 7 && !memcmp(request, "GET / H", 7)) {
        char buffer[256];
        int bytes =
            snprintf(buffer, sizeof(buffer),
                     "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nCache-Control: no-store\r\n"
                     "Connection: close\r\n\r\nPrism Engine\nUptime: %lu s\nFree heap: %u B\n",
                     millis() / 1000, (unsigned)ESP.getFreeHeap());
        for (int i = 0; i < 24; ++i) {
            if (lwip_recv(c.client, request, sizeof(request), MSG_DONTWAIT) < (int)sizeof(request))
                break;
        }
        if (bytes > 0 && bytes < (int)sizeof(buffer))
            lwip_send(c.client, buffer, bytes, MSG_DONTWAIT);
    }
    closeSocket(c.client);
}

static void worker(void* arg) {
    Instance& c = *static_cast<Instance*>(arg);
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (c.listener >= 0) serve(c);
        ++c.ticks;
        xSemaphoreGive(c.finished);
    }
}

bool nativeStart(Instance& c) {
    if (c.spec.entry != "builtin.http" && c.spec.entry != "builtin.pulse") return false;
    c.finished = xSemaphoreCreateBinary();
    if (!c.finished) return false;
    if (xTaskCreate(worker, "PrismNative", 4096, &c, 1, &c.worker) != pdPASS) {
        vSemaphoreDelete(c.finished);
        c.finished = nullptr;
        return false;
    }
    c.view.used = 4096;
    if (c.spec.entry == "builtin.http") c.log("HTTP :8080 needs WiFi");
    return true;
}

bool nativeTick(Instance& c) {
    if (c.spec.entry == "builtin.http") {
        if (WiFi.getMode() == WIFI_OFF) return nativePause(c, true);
        if (c.listener < 0) {
            if (!listenLocal(c)) {
                c.log("Cannot bind port 8080");
                return false;
            }
            c.log("HTTP port 8080 ready");
        }
    }
    xTaskNotifyGive(c.worker);
    // Serialize socket ownership with pause and shutdown.
    return xSemaphoreTake(c.finished, portMAX_DELAY) == pdTRUE;
}

bool nativePause(Instance& c, bool paused) {
    if (paused) {
        closeSocket(c.client);
        closeSocket(c.listener);
    }
    return true;
}

void nativeStop(Instance& c) {
    nativePause(c, true);
    vTaskDelete(c.worker);
    vSemaphoreDelete(c.finished);
    c.finished = nullptr;
    c.worker = nullptr;
}
}  // namespace Prism
