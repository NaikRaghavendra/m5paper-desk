#pragma once

#include <Arduino.h>
#include <M5Unified.h>
#include <time.h>
#include "app_types.h"
#include "content_store.h"

/**
 * UiRenderer draws all 8 application screens and 2 service overlays onto the
 * 600x400 PSRAM M5Canvas using intuitive Spectra 6 graphics and minimal text.
 */
class UiRenderer {
public:
    void renderCurrentScreen(M5Canvas& cv, const DeviceConfig& cfg,
                             const RuntimeState& state, const struct tm& nowTm,
                             const WeatherCache& weather, const NewsCache& news,
                             ContentStore& store);

private:
    void drawTopStatusBar(M5Canvas& cv, const DeviceConfig& cfg,
                          const RuntimeState& state, const struct tm& nowTm);

    void renderDashboard(M5Canvas& cv, const DeviceConfig& cfg,
                         const RuntimeState& state, const struct tm& nowTm,
                         const WeatherCache& weather, const NewsCache& news,
                         ContentStore& store);
    void renderCalendar(M5Canvas& cv, const DeviceConfig& cfg,
                        const RuntimeState& state, const struct tm& nowTm);
    void renderPanchang(M5Canvas& cv, const DeviceConfig& cfg,
                        const RuntimeState& state, const struct tm& nowTm);
    void renderWeather(M5Canvas& cv, const DeviceConfig& cfg,
                       const RuntimeState& state, const struct tm& nowTm,
                       const WeatherCache& weather);
    void renderNews(M5Canvas& cv, const DeviceConfig& cfg,
                    const RuntimeState& state, const struct tm& nowTm,
                    const NewsCache& news);
    void renderDictionary(M5Canvas& cv, const DeviceConfig& cfg,
                          const RuntimeState& state, const struct tm& nowTm,
                          ContentStore& store);
    void renderGita(M5Canvas& cv, const DeviceConfig& cfg,
                    const RuntimeState& state, const struct tm& nowTm,
                    ContentStore& store);
    void renderPhoto(M5Canvas& cv, const DeviceConfig& cfg,
                     const RuntimeState& state, const struct tm& nowTm,
                     ContentStore& store);
    void renderRadio(M5Canvas& cv, const DeviceConfig& cfg,
                     const RuntimeState& state, const struct tm& nowTm);
    void renderTrends(M5Canvas& cv, const DeviceConfig& cfg,
                      const RuntimeState& state, const struct tm& nowTm,
                      ContentStore& store);
    void renderDailyArt(M5Canvas& cv, const DeviceConfig& cfg,
                        const RuntimeState& state, const struct tm& nowTm,
                        ContentStore& store);
    void renderConfigPortalOverlay(M5Canvas& cv, const RuntimeState& state);
    void renderBlePhotoOverlay(M5Canvas& cv, const RuntimeState& state);
};
