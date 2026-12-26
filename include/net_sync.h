#pragma once

#include <Arduino.h>
#include "app_types.h"
#include "config_manager.h"
#include "hw_manager.h"
#include "content_store.h"

/**
 * NetSync performs short, battery-friendly "burst syncs":
 * connect Wi-Fi -> sync NTP into RX8130CE RTC -> fetch Open-Meteo weather
 * for the 2 active cities -> fetch RSS feeds -> cache to LittleFS -> disconnect Wi-Fi.
 * Fails gracefully if Wi-Fi is unavailable or disconnected.
 */
class NetSync {
public:
    bool connectWifi(const String& ssid, const String& pass, uint32_t timeoutMs = 10000);
    void disconnectWifi();

    bool syncTimeToRtc(HwManager& hw, const DeviceConfig& cfg);
    bool fetchWeatherForActiveCities(const DeviceConfig& cfg, WeatherCache& outCache,
                                     const struct tm& nowTm);
    bool fetchNewsFeeds(const DeviceConfig& cfg, NewsCache& outCache,
                        const struct tm& nowTm);
    static bool verifyGeminiApiKey(const String& apiKey, String& errOut);
    bool fetchDailyArtIfDue(ConfigManager& cfgMgr, HwManager& hw, ContentStore& store,
                            const DeviceConfig& cfg, const struct tm& nowTm, bool force = false,
                            char* errOut = nullptr, size_t errSz = 0);

    // Full burst sync cycle (auto-connects and disconnects Wi-Fi cleanly)
    bool performBurstSync(ConfigManager& cfgMgr, HwManager& hw, ContentStore& store,
                          const DeviceConfig& cfg, WeatherCache& wCache,
                          NewsCache& nCache, bool keepWifiOn = false);

private:
    bool generateDailyArtOnDevice(ConfigManager& cfgMgr, ContentStore& store,
                                  const DeviceConfig& cfg, const struct tm& nowTm,
                                  const char* ymd, bool force,
                                  char* errOut, size_t errSz);
    bool fetchSingleCityWeather(const CityConfig& city, CityWeather& out);
    bool fetchSingleRssFeed(const NewsSourceConfig& src, NewsCache& outCache, size_t maxItems);
    static String cleanXmlText(String s);
};
