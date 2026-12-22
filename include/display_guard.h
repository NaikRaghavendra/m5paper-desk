#pragma once

#include <Arduino.h>
#include <M5Unified.h>
#include "app_types.h"
#include "config_manager.h"

/**
 * DisplayGuard protects the 4" E Ink Spectra 6 (ED2208-DOA) panel from
 * excessive refresh wear, burn-in/ghosting, and leftover electrode voltage.
 */
class DisplayGuard {
public:
    bool begin();

    // Returns true if current hour falls inside user's quiet hours window
    bool isQuietHours(const DeviceConfig& cfg, int currentHour) const;

    // Computes seconds to sleep until the next scheduled hourly refresh (skipping quiet hours)
    uint32_t secondsUntilNextRefresh(const DeviceConfig& cfg, const struct tm& nowTm) const;

    // Safely flush PSRAM canvas to Spectra 6 panel, then put EPD controller to sleep
    void flushCanvas(M5Canvas& canvas, ConfigManager& cfgMgr, const struct tm& nowTm,
                     uint32_t nowEpoch, bool forceCleanCycle = false);

    // Run a gentle full-white clean sweep once per day after quiet hours to prevent ghosting
    bool needsDailyCleanSweep(ConfigManager& cfgMgr, const struct tm& nowTm) const;

    // Immediately sleep EPD controller to cut charge-pump bias
    void sleepPanel();

    M5Canvas& canvas() { return _canvas; }

private:
    M5Canvas _canvas{&M5.Display};
    bool _canvasReady = false;
};
