#include "ble_photo.h"

#include <NimBLEDevice.h>

static constexpr const char* BLE_SVC_UUID  = "12345678-1234-5678-1234-56789abcdef0";
static constexpr const char* BLE_CTRL_UUID = "12345678-1234-5678-1234-56789abcdef1";
static constexpr const char* BLE_DATA_UUID = "12345678-1234-5678-1234-56789abcdef2";
static constexpr const char* BLE_STAT_UUID = "12345678-1234-5678-1234-56789abcdef3";

static constexpr size_t MAX_S6_PHOTO_BYTES = 140000; // 600x400x4bpp = 120,012 bytes

static NimBLEServer*         g_bleServer = nullptr;
static NimBLECharacteristic* g_statChar  = nullptr;

class CtrlCharCallbacks : public NimBLECharacteristicCallbacks {
public:
    explicit CtrlCharCallbacks(BlePhotoReceiver* owner) : _owner(owner) {}
    void onWrite(NimBLECharacteristic* pChar) override {
        if (_owner) _owner->onControlWrite(pChar->getValue());
    }
private:
    BlePhotoReceiver* _owner;
};

class DataCharCallbacks : public NimBLECharacteristicCallbacks {
public:
    explicit DataCharCallbacks(BlePhotoReceiver* owner) : _owner(owner) {}
    void onWrite(NimBLECharacteristic* pChar) override {
        std::string v = pChar->getValue();
        if (_owner && !v.empty()) {
            _owner->onDataWrite(reinterpret_cast<const uint8_t*>(v.data()), v.size());
        }
    }
private:
    BlePhotoReceiver* _owner;
};

class ServerConnCallbacks : public NimBLEServerCallbacks {
public:
    explicit ServerConnCallbacks(RuntimeState* state) : _state(state) {}
    void onConnect(NimBLEServer* s) override {
        if (_state) {
            strncpy(_state->ble_status, "Connected - Waiting for photo...", sizeof(_state->ble_status) - 1);
        }
    }
    void onDisconnect(NimBLEServer* s) override {
        if (_state) {
            strncpy(_state->ble_status, "Waiting for Chrome Web Bluetooth...", sizeof(_state->ble_status) - 1);
        }
        NimBLEDevice::startAdvertising();
    }
private:
    RuntimeState* _state;
};

static CtrlCharCallbacks*   g_ctrlCb = nullptr;
static DataCharCallbacks*   g_dataCb = nullptr;
static ServerConnCallbacks* g_srvCb  = nullptr;

bool BlePhotoReceiver::start(const String& deviceName, ContentStore& store, RuntimeState& state) {
    if (_running) return true;
    _store = &store;
    _state = &state;
    _rxActive = false;
    _rxReadyToSave = false;
    _photoSaved = false;
    _rxExpected = 0;
    _rxReceived = 0;

    if (!_rxBuf) {
        _rxBuf = (uint8_t*)ps_malloc(MAX_S6_PHOTO_BYTES);
        if (!_rxBuf) {
            Serial.println("[BLE] PSRAM alloc failed");
            return false;
        }
    }

    strncpy(state.ble_device_name, deviceName.c_str(), sizeof(state.ble_device_name) - 1);
    strncpy(state.ble_status, "Advertising BLE GATT...", sizeof(state.ble_status) - 1);
    state.ble_progress = 0;

    NimBLEDevice::init(deviceName.c_str());
    NimBLEDevice::setMTU(512);
    NimBLEDevice::setPower(ESP_PWR_LVL_P6);

    g_bleServer = NimBLEDevice::createServer();
    if (!g_srvCb) g_srvCb = new ServerConnCallbacks(&state);
    g_bleServer->setCallbacks(g_srvCb);

    NimBLEService* svc = g_bleServer->createService(BLE_SVC_UUID);

    NimBLECharacteristic* ctrlChar = svc->createCharacteristic(
        BLE_CTRL_UUID, NIMBLE_PROPERTY::WRITE);
    if (!g_ctrlCb) g_ctrlCb = new CtrlCharCallbacks(this);
    ctrlChar->setCallbacks(g_ctrlCb);

    NimBLECharacteristic* dataChar = svc->createCharacteristic(
        BLE_DATA_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
    if (!g_dataCb) g_dataCb = new DataCharCallbacks(this);
    dataChar->setCallbacks(g_dataCb);

    g_statChar = svc->createCharacteristic(
        BLE_STAT_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    g_statChar->setValue("READY");

    svc->start();

    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    adv->addServiceUUID(BLE_SVC_UUID);
    adv->setScanResponse(true);
    adv->start();

    _running = true;
    Serial.printf("[BLE] Photo receiver started as %s\n", deviceName.c_str());
    return true;
}

void BlePhotoReceiver::notifyStatus(const char* msg) {
    if (g_statChar) {
        g_statChar->setValue(msg);
        g_statChar->notify();
    }
}

void BlePhotoReceiver::onControlWrite(const std::string& val) {
    String cmd(val.c_str());
    cmd.trim();
    Serial.printf("[BLE] CTRL: %s\n", cmd.c_str());

    if (cmd.startsWith("START:")) {
        // Format: START:<filename>:<size>
        int sep = cmd.indexOf(':', 6);
        if (sep < 0) {
            notifyStatus("ERR:BAD_START");
            return;
        }
        String name = cmd.substring(6, sep);
        size_t sz   = (size_t)cmd.substring(sep + 1).toInt();
        if (sz < 128 || sz > MAX_S6_PHOTO_BYTES) {
            notifyStatus("ERR:BAD_SIZE");
            return;
        }
        _rxFilename = name;
        _rxExpected = sz;
        _rxReceived = 0;
        _rxActive = true;
        _rxReadyToSave = false;
        _lastPctNotified = 255;
        if (_state) {
            snprintf(_state->ble_status, sizeof(_state->ble_status), "Receiving %s...", name.c_str());
            _state->ble_progress = 0;
        }
        notifyStatus("READY");
    } else if (cmd == "END") {
        if (_rxActive && _rxReceived == _rxExpected) {
            _rxActive = false;
            _rxReadyToSave = true;
        } else {
            _rxActive = false;
            notifyStatus("ERR:INCOMPLETE");
        }
    } else if (cmd == "CANCEL") {
        _rxActive = false;
        _rxReceived = 0;
        notifyStatus("CANCELLED");
    }
}

void BlePhotoReceiver::onDataWrite(const uint8_t* data, size_t len) {
    if (!_rxActive || !_rxBuf || !data || len == 0) return;
    if (_rxReceived + len > _rxExpected) {
        len = _rxExpected - _rxReceived;
    }
    memcpy(_rxBuf + _rxReceived, data, len);
    _rxReceived += len;

    uint8_t pct = (uint8_t)((_rxReceived * 100UL) / max((size_t)1, _rxExpected));
    if (_state) _state->ble_progress = pct;
    if (pct >= _lastPctNotified + 10 || pct == 100 || _lastPctNotified == 255) {
        _lastPctNotified = pct;
        char msg[20];
        snprintf(msg, sizeof(msg), "PCT:%u", pct);
        notifyStatus(msg);
    }
}

void BlePhotoReceiver::loop() {
    if (!_running) return;
    if (_rxReadyToSave && _store) {
        _rxReadyToSave = false;
        bool ok = _store->saveS6Photo(_rxFilename, _rxBuf, _rxExpected, false);
        if (ok) {
            _lastSavedName = _rxFilename;
            _photoSaved = true;
            if (_state) {
                snprintf(_state->ble_status, sizeof(_state->ble_status), "Saved %s!", _rxFilename.c_str());
            }
            String okMsg = "OK:" + _rxFilename;
            notifyStatus(okMsg.c_str());
        } else {
            notifyStatus("ERR:SAVE_FAIL");
            if (_state) {
                strncpy(_state->ble_status, "Save failed (invalid S6 header)", sizeof(_state->ble_status) - 1);
            }
        }
    }
}

bool BlePhotoReceiver::consumePhotoReceived(String& outFilename) {
    if (!_photoSaved) return false;
    _photoSaved = false;
    outFilename = _lastSavedName;
    return true;
}

void BlePhotoReceiver::stop() {
    if (!_running) return;
    NimBLEDevice::deinit(true);
    g_bleServer = nullptr;
    g_statChar  = nullptr;
    if (_rxBuf) {
        free(_rxBuf);
        _rxBuf = nullptr;
    }
    _running = false;
    Serial.println("[BLE] Photo receiver stopped");
}
