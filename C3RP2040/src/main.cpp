#include <Arduino.h>
#include "../../shared/C3Mind.h"
#include <Wire.h>
#include "GPUDevice.h"
#include "ChipHost.h"
#include "VideoHost.h"
#include "KeyboardHost.h"
#include <Keyboard.h>

#include "Controller.h"
#include <atomic>
#include "pico/bootrom.h"
#include "hardware/watchdog.h"

#define I2C_ADDR 0x42
constexpr uint8_t statusLedPin = 25;

// Commands from C3OS
#define CMD_BLINK 0x01
#define CMD_BENCH_START 0x10

#define CMD_KEY_TEXT 0x20
#define CMD_KEY_COMBO 0x21
#define CMD_KEY_ENTER 0x22
#define CMD_KEY_RELEASE 0x23

// Benchmark dimensions and iteration limit per point
#define BENCH_W 64
#define BENCH_H 32
#define BENCH_MAX_ITER 1024

#define CMD_RESET 0x2F
#define CMD_DFU 0x30

// Hold the message until loop() can read it.
#define I2C_BUF_SIZE 64
#define I2C_RX_FRAME_SIZE 256
static volatile uint8_t i2cBuf[I2C_BUF_SIZE];
static volatile int i2cLen = 0;
static volatile bool cmdReceived = false;

// The queue wraps back to the first slot after the last one.
#define KEY_QUEUE_SIZE 16
struct KeyAction {
    uint8_t type;
    uint8_t data[32];
    uint8_t len;
};
static KeyAction keyQueue[KEY_QUEUE_SIZE];
static volatile int keyQueueHead = 0;
static volatile int keyQueueTail = 0;

static void enqueueKey(uint8_t type, const uint8_t* data, uint8_t len) {
    int next = (keyQueueHead + 1) % KEY_QUEUE_SIZE;
    if (next == keyQueueTail)
        return;
    keyQueue[keyQueueHead].type = type;
    keyQueue[keyQueueHead].len = min(len, (uint8_t)32);
    memcpy((void*)keyQueue[keyQueueHead].data, data, keyQueue[keyQueueHead].len);
    keyQueueHead = next;
    digitalWrite(statusLedPin, HIGH);
}

// Benchmark results from both cores
static volatile bool benchReady = false;
static volatile uint32_t benchResult = 0;
static std::atomic<bool> core1Done{false}, benchRequested{false};
static volatile uint32_t core1Result = 0;

static uint32_t countIterations(int firstColumn, int endColumn) {
    // These coordinates pick a tiny patch of the Mandelbrot set. Zoom controls how much we see.
    double cx = -0.743643887037158;
    double cy = 0.131825904206497;
    double zoom = 1200.0;
    uint32_t total = 0;
    for (int y = 0; y < BENCH_H; y++) {
        // Stop before endColumn so the two cores never count the same column.
        for (int x = firstColumn; x < endColumn; x++) {
            double px = (x - BENCH_W / 2.0) / zoom + cx;
            double py = (y - BENCH_H / 2.0) / zoom + cy;
            double zx = 0, zy = 0;
            int iter = 0;
            // Where the fuck did 4 come from? The escape radius is 2, and 2 squared is 4.
            // Comparing squared distances saves a square root on every pass.
            while (zx * zx + zy * zy < 4.0 && iter < BENCH_MAX_ITER) {
                // Both formulas need the old x. Overwrite it too early and the math is fucked.
                double nextX = zx * zx - zy * zy + px;
                zy = 2.0 * zx * zy + py;
                zx = nextX;
                iter++;
            }
            // Some points never escape. BENCH_MAX_ITER caps their contribution to the total.
            total += iter;
        }
    }
    return total;
}

// Core 1 takes the right half. Core 0 takes the left.
void core1Bench() {
    core1Result = countIterations(BENCH_W / 2, BENCH_W);
    core1Done = true;
}

void computeBenchmark() {
    benchReady = false;
    benchResult = 0;
    core1Done = false;
    core1Result = 0;
    // Signal core 1 first, then start the left half immediately so both cores work together.
    benchRequested.store(true);
    const uint32_t leftResult = countIterations(0, BENCH_W / 2);
    // Wait for the right half before publishing the sum. The 1 ms pause gives other work a turn.
    while (!core1Done.load()) delay(1);
    benchResult = leftResult + core1Result;
    benchReady = true;
    Serial.printf("[RP] Benchmark done: %u\n", benchResult);
}

// Give the controller first dibs on incoming messages.

// Only copy frames in the I2C interrupt. Train and classify in loop().
static volatile bool mindPending = false, mindRead = false;
static char mindText[C3Mind::MaxText+1];
static uint8_t mindId, mindReply[5] = {};

static void processMind() {
    if (!mindPending) return;
    char text[sizeof(mindText)];
    noInterrupts();
    memcpy(text, mindText, sizeof(text));
    uint8_t id = mindId;
    mindPending = false;
    interrupts();
    static C3Mind::Model model(37);
    C3Mind::Tokens tokens;
    if (!tokens.parse(text)) return;
    uint32_t labels = model.classify(tokens);
    noInterrupts();
    mindReply[0] = C3Mind::Read;
    mindReply[1] = id;
    memcpy(mindReply+2, &labels, 3);
    interrupts();
}

void receiveEvent(int count) {
    uint8_t frame[I2C_RX_FRAME_SIZE];
    int idx = 0;
    // Drain the whole message even if it is too big to keep. Leftover bytes would spoil the next read.
    while (Wire1.available()) {
        int b = Wire1.read();
        if (idx < I2C_RX_FRAME_SIZE)
            frame[idx++] = static_cast<uint8_t>(b);
    }
    if (idx == 0) return;

    mindRead = false;
    KeyboardHost::cancelReply();
    ChipHost::responding = false;
    if (VideoHost::receive(frame, idx)) return;
    // Handle GPU2Pico protocol (Tag = 0x75)
    if (count <= I2C_RX_FRAME_SIZE && GPUDevice::receive(frame, idx))
        return;

    // Clear any stale GPU read/status reply before handling non-GPU protocols.
    GPUDevice::cancelReply();

    if (ChipHost::receive(frame, idx)) return;
    if (KeyboardHost::receive(frame, idx)) return;

    // Handle C3Mind protocol
    if (idx == 1 && frame[0] == C3Mind::Read) {
        mindRead = true;
        return;
    }
    if (idx >= 3 && idx <= int(C3Mind::MaxText+2) && frame[0] == C3Mind::Ask) {
        mindReply[0] = 0;
        mindId = frame[1];
        memcpy(mindText, frame+2, idx-2);
        mindText[idx-2] = 0;
        mindPending = true;
        return;
    }
    // Handle Controller protocol
    if (count <= I2C_BUF_SIZE && Controller::receive(frame, idx))
        return;

    if (idx <= I2C_BUF_SIZE) {
        for (int i = 0; i < idx; i++) i2cBuf[i] = frame[i];
        i2cLen = idx;
        cmdReceived = true;
    }
}

void requestEvent() {
    if (mindRead) {
        mindRead = false;
        Wire1.write(mindReply, sizeof(mindReply));
        return;
    }
    if (VideoHost::reply() || ChipHost::reply() || GPUDevice::reply() || KeyboardHost::reply()) return;
    if (Controller::reply())
        return;

    uint8_t buf[5];
    // Byte 0 says whether the result is ready. The next four bytes carry the result, lowest byte first.
    // For example, 0x12345678 travels as 78 56 34 12.
    buf[0] = benchReady ? 1 : 0;
    buf[1] = benchResult & 0xFF;
    buf[2] = (benchResult >> 8) & 0xFF;
    buf[3] = (benchResult >> 16) & 0xFF;
    buf[4] = (benchResult >> 24) & 0xFF;
    Wire1.write(buf, 5);
}

void handleCommand(const uint8_t* buf, int len) {
    if (len < 1)
        return;
    uint8_t cmd = buf[0];

    switch (cmd) {
        case CMD_BLINK:
            for (int i = 0; i < 3; i++) {
                digitalWrite(statusLedPin, HIGH);
                delay(150);
                digitalWrite(statusLedPin, LOW);
                delay(150);
            }
            break;

        case CMD_BENCH_START:
            Serial.println("[RP] Benchmarking are on the way");
            computeBenchmark();
            break;

        case CMD_KEY_TEXT:
            if (len >= 2) {
                int textLen = min((int)buf[1], len - 2);
                enqueueKey(CMD_KEY_TEXT, buf + 2, textLen);
            }
            break;

        case CMD_KEY_COMBO:
            if (len >= 3) {
                enqueueKey(CMD_KEY_COMBO, buf + 1, 2);
            }
            break;

        case CMD_KEY_ENTER:
            enqueueKey(CMD_KEY_ENTER, NULL, 0);
            break;

        case CMD_KEY_RELEASE:
            enqueueKey(CMD_KEY_RELEASE, NULL, 0);
            break;

        case CMD_DFU:
            reset_usb_boot(0, 0);
            break;

        case CMD_RESET:
            watchdog_reboot(0, 0, 1);
            break;

        default:
            Serial.printf("[RP] Unknown cmd: 0x%02X\n", cmd);
            break;
    }
}

// Send keystrokes in the order they arrived.

#define MOD_CTRL 0x01
#define MOD_SHIFT 0x02
#define MOD_ALT 0x04
#define MOD_GUI 0x08

void processKeyQueue() {
    while (keyQueueTail != keyQueueHead) {
        KeyAction& ka = keyQueue[keyQueueTail];

        switch (ka.type) {
            case CMD_KEY_TEXT:
                for (int i = 0; i < ka.len; i++) {
                    Keyboard.write(ka.data[i]);
                    delay(8);
                }
                break;

            case CMD_KEY_COMBO: {
                uint8_t mod = ka.data[0];
                char key = (char)ka.data[1];
                if (mod & MOD_CTRL)
                    Keyboard.press(KEY_LEFT_CTRL);
                if (mod & MOD_SHIFT)
                    Keyboard.press(KEY_LEFT_SHIFT);
                if (mod & MOD_ALT)
                    Keyboard.press(KEY_LEFT_ALT);
                if (mod & MOD_GUI)
                    Keyboard.press(KEY_LEFT_GUI);
                Keyboard.press(key);
                delay(30);
                Keyboard.releaseAll();
                break;
            }

            case CMD_KEY_ENTER:
                Keyboard.write(KEY_RETURN);
                break;

            case CMD_KEY_RELEASE:
                Keyboard.releaseAll();
                break;
        }

        keyQueueTail = (keyQueueTail + 1) % KEY_QUEUE_SIZE;
    }
    digitalWrite(statusLedPin, LOW);
}

// Core 1 monitors C3OS between benchmarks.
void setup1() {}
void loop1() {
    if (benchRequested.load()) {
        benchRequested.store(false);
        core1Bench();
    }
    Controller::supervise();
    delay(10);
}

void setup() {
    Controller::begin();
    pinMode(statusLedPin, OUTPUT);

    // Initialize GPU Device state and shared I2C1 slave on 0x42
    GPUDevice::begin();
    Wire1.setSDA(18);
    Wire1.setSCL(19);
    Wire1.setClock(400000);
    Wire1.begin(I2C_ADDR);
    Wire1.onReceive(receiveEvent);
    Wire1.onRequest(requestEvent);

    Keyboard.begin();

    digitalWrite(statusLedPin, HIGH);
    Serial.begin(115200);
    uint32_t serialWait = millis();
    while (!Serial && millis() - serialWait < 2000) {
        digitalWrite(statusLedPin, !digitalRead(statusLedPin));
        delay(100);
    }
    digitalWrite(statusLedPin, LOW);

    Serial.println("\n--- C3RP2040 GPU Device Ready ---");
    Serial.println("I2C1 on GPIO18(SDA) / GPIO19(SCL) @ 0x42");
    Serial.println("Mode: I2C Slave (GPU) -> ESP32C3 Master drives OLED");
}

void loop() {
    ChipHost::poll();
    GPUDevice::poll();

    processMind();
    KeyboardHost::poll();
    Controller::console();

    if (cmdReceived) {
        // Copy the whole message before another interrupt turns it into rubbish.
        noInterrupts();
        cmdReceived = false;
        uint8_t buf[I2C_BUF_SIZE];
        int len = i2cLen;
        for (int i = 0; i < len; i++) buf[i] = i2cBuf[i];
        // Turn interrupts back on before running commands. A blink alone takes almost a second.
        interrupts();
        handleCommand(buf, len);
    }
    processKeyQueue();
    Controller::runVM();
}
