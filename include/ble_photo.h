#pragma once

#include <Arduino.h>
#include "app_types.h"
#include "content_store.h"

/**
 * BlePhotoReceiver implements a NimBLE GATT Photo Transfer service compatible
 * with Web Bluetooth (Chrome on Android/macOS/Windows/Linux — zero app install!).
 *
 * Service UUID: 12345678-1234-5678-1234-56789abcdef0
 *  - CTRL  (...def1) Write: "START:<name>:<size>" | "END" | "CANCEL"
 *  - DATA  (...def2) Write / WriteNR: raw .s6 binary chunks (MTU 512)
 *  - STAT  (...def3) Notify: "READY" | "PCT:<0..100>" | "OK:<name>" | "ERR:<msg>"
 */
class BlePhotoReceiver {
public:
    bool start(const String& deviceName, ContentStore& store, RuntimeState& state);
    void loop();
    void stop();

    bool isRunning() const { return _running; }
    bool consumePhotoReceived(String& outFilename);

    // Internal callbacks invoked from NimBLE GATT handlers
    void onControlWrite(const std::string& val);
    void onDataWrite(const uint8_t* data, size_t len);

private:
    ContentStore* _store = nullptr;
    RuntimeState* _state = nullptr;
    bool _running = false;

    uint8_t* _rxBuf = nullptr;
    size_t _rxExpected = 0;
    size_t _rxReceived = 0;
    String _rxFilename;
    bool _rxActive = false;
    bool _rxReadyToSave = false;
    bool _photoSaved = false;
    String _lastSavedName;
    uint8_t _lastPctNotified = 255;

    void notifyStatus(const char* msg);
};
