#pragma once

#include <Arduino.h>
#include "app_types.h"

class ConfigManager {
public:
    bool begin();
    void loadDefaults(DeviceConfig& cfg);
    bool loadConfig(DeviceConfig& cfg);
    bool saveConfig(const DeviceConfig& cfg);

    // Secure Wi-Fi & Admin PIN storage (ESP32 NVS, never in plain config.json)
    bool hasWifiCredentials() const;
    String getWifiSsid() const;
    String getWifiPassword() const;
    bool setWifiCredentials(const String& ssid, const String& password);
    void clearWifiCredentials();

    // Admin PIN (salted SHA-256 hash stored in NVS)
    bool hasAdminPin() const;
    bool setAdminPin(const String& pin);
    bool verifyAdminPin(const String& pin) const;

    // Telemetry & persistent UI state across deep sleep
    uint32_t getBootCount() const;
    uint32_t incrementBootCount();
    uint32_t getTotalRefreshes() const;
    uint16_t getDailyRefreshes(int yday) const;
    void recordDisplayRefresh(int yday, uint32_t epoch);
    uint32_t getLastRefreshEpoch() const;
    uint32_t getLastSyncEpoch() const;
    void setLastSyncEpoch(uint32_t epoch);
    int getLastCleanYday() const;
    void setLastCleanYday(int yday);

    AppView getLastView() const;
    void setLastView(AppView view);
    int16_t getDictOffset() const;
    void setDictOffset(int16_t off);
    int16_t getGitaOffset() const;
    void setGitaOffset(int16_t off);
    int16_t getPhotoOffset() const;
    void setPhotoOffset(int16_t off);
    uint8_t getNewsPage() const;
    void setNewsPage(uint8_t page);
    int8_t getPanchangDayOffset() const;
    void setPanchangDayOffset(int8_t off);
    uint8_t getTrendsDayOffset() const;
    void setTrendsDayOffset(uint8_t off);
    uint8_t getSavedVolume(uint8_t fallback) const;
    void setSavedVolume(uint8_t vol);
    uint8_t getSavedRadioIdx(uint8_t fallback) const;
    void setSavedRadioIdx(uint8_t idx);
    String getLastDailyArtDate() const;
    void setLastDailyArtDate(const char* ymd);

    // Secure Gemini API Key storage (ESP32 NVS, never in plain config.json)
    static bool isValidGeminiApiKeyFormat(const String& key);
    bool hasGeminiApiKey() const;
    String getGeminiApiKey() const;
    bool setGeminiApiKey(const String& key);

    // JSON serialization for Web API (excludes secrets)
    String exportConfigJson(const DeviceConfig& cfg) const;
    bool importConfigJson(const String& jsonStr, DeviceConfig& cfg);

    // Unique per-device suffix & random WPA2 password for first-boot setup AP
    String getDeviceSuffix() const;
    String generateRandomApPassword() const;

private:
    String hashPin(const String& pin, const String& salt) const;
    void clampActiveCities(DeviceConfig& cfg);
};
