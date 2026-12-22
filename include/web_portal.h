#pragma once

#include <Arduino.h>
#include <WebServer.h>
#include <DNSServer.h>
#include "app_types.h"
#include "config_manager.h"
#include "content_store.h"
#include "hw_manager.h"

/**
 * WebPortal provides:
 * 1. Secure first-boot Captive Portal (WPA2 AP with random per-session password & QR code)
 * 2. PIN-protected configuration website on LAN (`http://m5desk.local`)
 *    - Manage city list & pick 2 active cities
 *    - Manage news RSS feeds (India/Germany defaults + custom)
 *    - Manage internet radio stations
 *    - Configure clock style, quiet hours, SHT40 calibration, refresh schedule
 *    - Browser-side Spectra 6 photo cropper + Floyd-Steinberg ditherer + upload
 *    - Firmware OTA update
 */
class WebPortal {
public:
    bool start(ConfigManager& cfgMgr, ContentStore& store, HwManager& hw,
               DeviceConfig& cfg, RuntimeState& state, bool forceApMode = false);
    void loop();
    void stop();

    bool isRunning() const { return _running; }
    bool hasConfigChanged() const { return _configChanged; }
    bool hasPhotoUploaded() const { return _photoUploaded; }
    bool consumeExitRequest() {
        bool r = _exitRequested;
        _exitRequested = false;
        return r;
    }
    uint32_t idleSeconds() const;

private:
    WebServer _server{80};
    DNSServer _dns;
    ConfigManager* _cfgMgr = nullptr;
    ContentStore* _store = nullptr;
    HwManager* _hw = nullptr;
    DeviceConfig* _cfg = nullptr;
    RuntimeState* _state = nullptr;

    bool _running = false;
    bool _isApMode = false;
    bool _configChanged = false;
    bool _photoUploaded = false;
    bool _exitRequested = false;
    uint32_t _lastActivityMs = 0;

    // Session auth token (protects all mutating endpoints when PIN is set)
    String _sessionToken;
    bool _photoUploadOk = false;
    String _uploadFilename;
    uint8_t* _uploadBuf = nullptr;
    size_t _uploadLen = 0;
    size_t _uploadCap = 0;

    bool isAuthenticated();
    void touchActivity() { _lastActivityMs = millis(); }
    void registerRoutes();
    void handleRoot();
    void handleStatus();
    void handleLogin();
    void handleWifiScan();
    void handleSaveWifi();
    void handleGetConfig();
    void handleSaveConfig();
    void handleSetTime();
    void handleListPhotos();
    void handleUploadPhotoData();
    void handleUploadPhotoDone();
    void handleDeletePhoto();
    void handleOtaData();
    void handleOtaDone();
};
