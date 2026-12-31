#include "PhoneService.h"
#include "TextInput.h"
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_bt.h>
#include <nvs_flash.h>
#include <atomic>
#include <algorithm>
#include <sys/time.h>

namespace PhoneLink {
namespace {
constexpr char Service[] = "c3100001-15b1-42bc-9a20-43c301000001";
constexpr char Channel[] = "c3100002-15b1-42bc-9a20-43c301000001";
constexpr uint16_t NoPeer = 0xffff;
NimBLECharacteristic* link;
std::atomic<bool> active{false}, pairing{false}, subscribed{false}, bonded{false};
std::atomic<int> pin{-1};
std::atomic<bool> confirmPending{false};
std::atomic<uint16_t> confirmHandle{NoPeer};
std::atomic<const char*> problem{nullptr};
char problemBuf[32]{};
void report(const char* stage) {
    problem = stage;
    Serial.printf("[PhoneLink] %s heap=%u maxBlock=%u BT=%d ctrl=%d wifi=%d\n",
                  stage, ESP.getFreeHeap(), ESP.getMaxAllocHeap(), int(btStarted()),
                  int(esp_bt_controller_get_status()), int(WiFi.getMode()));
}
bool releaseController() {
    esp_bt_controller_status_t st = esp_bt_controller_get_status();
    if (st == ESP_BT_CONTROLLER_STATUS_IDLE) return true;
    if (st == ESP_BT_CONTROLLER_STATUS_ENABLED) {
        esp_err_t err = esp_bt_controller_disable();
        if (err != ESP_OK) {
            Serial.printf("[PhoneLink] bt_disable err=0x%x\n", unsigned(err));
            return false;
        }
        uint32_t start = millis();
        while (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED &&
               millis() - start < 500) {
            delay(1);
        }
        st = esp_bt_controller_get_status();
    }
    if (st == ESP_BT_CONTROLLER_STATUS_INITED) {
        esp_err_t err = esp_bt_controller_deinit();
        if (err != ESP_OK) {
            Serial.printf("[PhoneLink] bt_deinit err=0x%x\n", unsigned(err));
            return false;
        }
        delay(1);
    }
    return esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_IDLE;
}
const char* diagnoseInitFailure() {
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {
        snprintf(problemBuf, sizeof problemBuf, "BLE nvs 0x%x", unsigned(err));
        Serial.printf("[PhoneLink] nvs_flash_init err=0x%x\n", unsigned(err));
        return problemBuf;
    }
    if (!releaseController()) {
        snprintf(problemBuf, sizeof problemBuf, "BLE busy st=%d",
                 int(esp_bt_controller_get_status()));
        return problemBuf;
    }
    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
#if defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32S3)
    bt_cfg.ble_max_act = 2;
#endif
    err = esp_bt_controller_init(&bt_cfg);
    if (err != ESP_OK) {
        snprintf(problemBuf, sizeof problemBuf, "BLE ctrl 0x%x", unsigned(err));
        Serial.printf("[PhoneLink] esp_bt_controller_init err=0x%x\n", unsigned(err));
        return problemBuf;
    }
    err = esp_bt_controller_enable(ESP_BT_MODE_BLE);
    if (err != ESP_OK) {
        snprintf(problemBuf, sizeof problemBuf, "BLE en 0x%x", unsigned(err));
        Serial.printf("[PhoneLink] esp_bt_controller_enable err=0x%x\n", unsigned(err));
        releaseController();
        return problemBuf;
    }
    releaseController();
    snprintf(problemBuf, sizeof problemBuf, "BLE hci failed");
    Serial.printf("[PhoneLink] esp_nimble_hci_init failed\n");
    return problemBuf;
}
std::atomic<uint16_t> peer{NoPeer};
std::atomic<uint32_t> toastAt{0};
portMUX_TYPE gate = portMUX_INITIALIZER_UNLOCKED;
View state{};
struct Entry { char app[28], sender[35], message[90]; };
Entry inbox[12]{};
unsigned head = 0, limit = 12;
bool allowToast = true;
// Only the NimBLE host task touches the assembly buffer.
char packet[193];
unsigned used;
uint32_t lastPart;

void clearSession() {
    portENTER_CRITICAL(&gate);
    state = {};
    state.battery = -1;
    memset(inbox, 0, sizeof inbox);
    head = 0;
    portEXIT_CRITICAL(&gate);
    toastAt = 0;
}
bool secure(NimBLEConnInfo& info) {
    return active && info.getConnHandle() == peer && info.isEncrypted() &&
           info.isAuthenticated() && info.isBonded();
}

void consume() {
    // Records are printable ASCII fields separated by tabs.
    char* fields[6]{packet};
    unsigned count = 1;
    for (char* p = packet; *p; ++p) {
        if (*p == '\t' && count < 6) {
            *p = 0;
            fields[count++] = p+1;
        }
    }
    if (!packet[0] || fields[0][1]) return;
    if (packet[0] == 'K' && count == 2) {
        command(TextInput::offer(fields[1], strlen(fields[1])) ? 6 : 7);
        return;
    }
    if (packet[0] == 'T' && count == 2) {
        const long t = strtol(fields[1], nullptr, 10);
        if (t > 1700000000 && t < 2147483647) {
            timeval now{t, 0};
            settimeofday(&now, nullptr);
        }
        return;
    }
    portENTER_CRITICAL(&gate);
    if (packet[0] == 'B' && count == 4) {
        strlcpy(state.model, fields[1], sizeof state.model);
        state.battery = atoi(fields[2]);
        state.charging = fields[3][0] == '1';
        state.connected = true;
    } else if (packet[0] == 'M' && count == 6) {
        strlcpy(state.player, fields[1], sizeof state.player);
        strlcpy(state.title, fields[2], sizeof state.title);
        strlcpy(state.artist, fields[3], sizeof state.artist);
        state.playing = fields[4][0] == '1';
        state.supported = atoi(fields[5]);
    } else if (packet[0] == 'N' && count == 4) {
        Entry& e = inbox[head];
        strlcpy(e.app, fields[1], sizeof e.app);
        strlcpy(e.sender, fields[2], sizeof e.sender);
        strlcpy(e.message, fields[3], sizeof e.message);
        head = (head+1)%limit;
        if (state.count < limit) ++state.count;
        if (allowToast) toastAt = millis();
    }
    portEXIT_CRITICAL(&gate);
}

class Callbacks : public NimBLEServerCallbacks, public NimBLECharacteristicCallbacks {
    void onConnect(NimBLEServer* server, NimBLEConnInfo& info) override {
        Serial.printf("[PhoneLink] BLE peer connected handle=%u pairing=%d bonded=%d\n",
                      info.getConnHandle(), int(bool(pairing)), int(bool(bonded)));
        if (!active || peer != NoPeer ||
            (!pairing && !NimBLEDevice::isBonded(info.getIdAddress()))) {
            Serial.println("[PhoneLink] BLE peer rejected by pairing gate");
            server->disconnect(info);
            return;
        }
        peer = info.getConnHandle();
        used = 0;
        int rc = -1;
        bool started = NimBLEDevice::startSecurity(info.getConnHandle(), &rc);
        Serial.printf("[PhoneLink] startSecurity started=%d rc=%d\n", int(started), rc);
    }
    uint32_t onPassKeyDisplay() override {
        uint32_t code = esp_random()%900000 + 100000;
        if (pairing) pin = int(code);
        Serial.printf("[PhoneLink] passkey requested pairing=%d code=%06lu\n",
                      int(bool(pairing)), (unsigned long)code);
        return code;
    }
    void onConfirmPassKey(NimBLEConnInfo& info, uint32_t code) override {
        pin = int(code);
        confirmHandle = info.getConnHandle();
        confirmPending = true;
        Serial.printf("[PhoneLink] numeric comparison code=%06lu; waiting for OK on C3\n",
                      (unsigned long)code);
    }
    void onAuthenticationComplete(NimBLEConnInfo& info) override {
        Serial.printf("[PhoneLink] auth complete encrypted=%d authenticated=%d bonded=%d key=%u\n",
                      int(info.isEncrypted()), int(info.isAuthenticated()),
                      int(info.isBonded()), info.getSecKeySize());
        pin = -1;
        if (!secure(info)) {
            Serial.println("[PhoneLink] auth rejected: security requirements not met");
            NimBLEDevice::getServer()->disconnect(info);
            return;
        }
        bonded = true;
        pairing = false;
    }
    void onDisconnect(NimBLEServer*, NimBLEConnInfo& info, int reason) override {
        Serial.printf("[PhoneLink] BLE peer disconnected handle=%u reason=%d pairing=%d bonded=%d\n",
                      info.getConnHandle(), reason, int(bool(pairing)), int(bool(bonded)));
        if (peer == info.getConnHandle()) {
            peer = NoPeer;
            subscribed = false;
            pin = -1;
            confirmPending = false;
            confirmHandle = NoPeer;
            used = 0;
            memset(packet, 0, sizeof packet);
            clearSession();
        }
        if (active && peer == NoPeer && (pairing || bonded)) NimBLEDevice::startAdvertising(pairing ? 90000 : 0);
    }
    void onSubscribe(NimBLECharacteristic*, NimBLEConnInfo& info, uint16_t value) override {
        if (peer == info.getConnHandle()) subscribed = (value & 1) != 0;
    }
    void onWrite(NimBLECharacteristic* ch, NimBLEConnInfo& info) override {
        if (!secure(info) || !bonded) return;
        auto v = ch->getValue();
        if (v.size() < 2) return;
        uint8_t flags = v.data()[0];
        if (flags & 1) used = 0;
        else if (!used || millis() - lastPart > 3000) { used = 0; return; }
        lastPart = millis();
        if (used + v.size()-1 >= sizeof packet) { used = 0; return; }
        memcpy(packet+used, v.data()+1, v.size()-1);
        used += v.size()-1;
        if (flags & 2) {
            packet[used] = 0;
            consume();
            memset(packet, 0, sizeof packet);
            used = 0;
        }
    }
} callbacks;
}

void preferences(uint8_t maximum, bool toast) {
    portENTER_CRITICAL(&gate);
    unsigned next = constrain(maximum, 1, 12);
    if (next != limit) {
        // Normalize the ring in place, oldest first, retaining the newest entries.
        if (state.count == limit) std::rotate(inbox, inbox+head, inbox+limit);
        if (state.count > next) {
            memmove(inbox, inbox+state.count-next, next*sizeof(Entry));
            state.count = next;
        }
        memset(inbox+state.count, 0, (12-state.count)*sizeof(Entry));
        head = state.count%next;
        limit = next;
    }
    allowToast = toast;
    portEXIT_CRITICAL(&gate);
    if (!toast) toastAt = 0;
}

void enable(bool on) {
    if (!on) problem = nullptr;
    if (on == active) return;
    if (!on) {
        active = pairing = subscribed = false;
        NimBLEDevice::deinit(true);
        releaseController();
        memset(packet,0,sizeof packet);
        used = 0;
        peer = NoPeer;
        link = nullptr;
        pin = -1;
        bonded = false;
        clearSession();
        return;
    }
    // A controller left ENABLED or INITED cannot be initialized a second time
    // by NimBLE. Ensure it is fully back in IDLE before starting the host.
    if (!releaseController()) {
        report("BLE controller busy");
        return;
    }
    problem = nullptr;
    Preferences prefs;
    if (prefs.begin("phonelink", true)) {
        preferences(prefs.getUChar("limit",12), prefs.getUChar("toast",1));
        prefs.end();
    }
    Serial.printf("[PhoneLink] start heap=%u maxBlock=%u ctrl=%d wifi=%d\n",
                  ESP.getFreeHeap(), ESP.getMaxAllocHeap(),
                  int(esp_bt_controller_get_status()), int(WiFi.getMode()));
    if (!NimBLEDevice::init("C3OS-Link")) {
        releaseController();
        report(diagnoseInitFailure());
        return;
    }
    NimBLEDevice::setSecurityAuth(true,true,true);
    // Use one shared number on both displays and require an explicit confirm
    // on the C3 instead of generating a separate passkey locally.
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_YESNO);
    NimBLEDevice::setMTU(185);
    auto server = NimBLEDevice::createServer();
    server->setCallbacks(&callbacks,false);
    auto svc = server->createService(Service);
    link = svc->createCharacteristic(Channel, NIMBLE_PROPERTY::WRITE |
        NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN | NIMBLE_PROPERTY::NOTIFY, 190);
    link->setCallbacks(&callbacks);
    if (!svc->start()) {
        report("BLE service failed");
        NimBLEDevice::deinit(true);
        link = nullptr;
        return;
    }
    auto adv = NimBLEDevice::getAdvertising();
    adv->setName("C3OS-Link");
    adv->enableScanResponse(true);
    adv->addServiceUUID(Service);
    bonded = NimBLEDevice::getNumBonds() > 0;
    active = true;
    if (bonded && !adv->start()) report("BLE advertise failed");
}

void shutdown() { if (active) enable(false); else releaseController(); }
bool enabled() { return active; }
const char* lastError() { return problem.load(); }
bool paired() { return bonded; }
bool comparisonPending() { return confirmPending; }
bool confirmComparison(bool accept) {
    if (!confirmPending) return false;
    const uint16_t handle = confirmHandle;
    NimBLEServer* server = NimBLEDevice::getServer();
    if (handle == NoPeer || !server) return false;
    NimBLEConnInfo info = server->getPeerInfoByHandle(handle);
    if (!NimBLEDevice::injectConfirmPasskey(info, accept)) return false;
    confirmPending = false;
    confirmHandle = NoPeer;
    if (!accept) pin = -1;
    Serial.printf("[PhoneLink] numeric comparison %s\n", accept ? "accepted" : "rejected");
    return true;
}
bool openPairing() {
    if (!active) return false;
    problem = nullptr;
    if (bonded) {
        if (peer == NoPeer && !NimBLEDevice::startAdvertising()) report("BLE advertise failed");
        return false;
    }
    pairing = true;
    if (NimBLEDevice::startAdvertising(90000)) return true;
    pairing = false;
    report("BLE advertise failed");
    return false;
}
void closePairing() {
    if (!pairing.exchange(false) || !active || bonded) return;
    NimBLEDevice::stopAdvertising();
    if (peer != NoPeer) NimBLEDevice::getServer()->disconnect(peer);
    pin = -1;
}
void forget() {
    if (!active) return;
    pairing = bonded = false;
    NimBLEDevice::stopAdvertising();
    if (peer != NoPeer) NimBLEDevice::getServer()->disconnect(peer);
    if (NimBLEDevice::getNumBonds() == 1)
        NimBLEDevice::deleteBond(NimBLEDevice::getBondedAddress(0));
    bonded = NimBLEDevice::getNumBonds() > 0;
    clearSession();
}
int passkey() { return pin; }
void snapshot(View& v, unsigned index) {
    portENTER_CRITICAL(&gate);
    v = state;
    if (index < state.count) {
        const Entry& e = inbox[(head+limit-1-index)%limit];
        memcpy(v.app,e.app,sizeof e.app);
        memcpy(v.sender,e.sender,sizeof e.sender);
        memcpy(v.message,e.message,sizeof e.message);
    }
    portEXIT_CRITICAL(&gate);
}
bool command(uint8_t code) {
    const uint16_t target = peer;
    return active && subscribed && target != NoPeer && link && link->notify(&code,1,target);
}
bool takeToast() {
    uint32_t at = toastAt.exchange(0);
    return at && millis()-at < 3000;
}
}
