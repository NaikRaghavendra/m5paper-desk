#include "display_guard.h"

bool DisplayGuard::begin() {
    M5.Display.setRotation(3); // 600x400 Landscape
    M5.Display.setEpdMode(epd_mode_t::epd_quality);

    // Allocate 600x400 16-bit sprite in 8MB Octal PSRAM (~480 KB)
    _canvas.setPsram(true);
    _canvas.setColorDepth(16);
    _canvasReady = (_canvas.createSprite(SCREEN_W, SCREEN_H) != nullptr);
    if (!_canvasReady) {
        Serial.println("[DISP] PSRAM sprite allocation failed!");
    }
    return _canvasReady;
}

bool DisplayGuard::isQuietHours(const DeviceConfig& cfg, int currentHour) const {
    if (!cfg.quiet_hours_enabled) return false;
    int s = cfg.quiet_start_hour;
    int e = cfg.quiet_end_hour;
    if (s == e) return false;
    if (s < e) {
        return (currentHour >= s && currentHour < e);
    } else {
        // Wraps past midnight (e.g., 23:00 -> 07:00)
        return (currentHour >= s || currentHour < e);
    }
}

uint32_t DisplayGuard::secondsUntilNextRefresh(const DeviceConfig& cfg, const struct tm& nowTm) const {
    uint32_t secIntoHour = (uint32_t)nowTm.tm_min * 60UL + (uint32_t)nowTm.tm_sec;

    // Always wake at least every 30 minutes (:00 / :30) so trend logging runs >= every 30 min 24/7.
    uint32_t rem = secIntoHour % 1800UL;
    uint32_t waitSec = 1800UL - rem;
    if (waitSec < 30) waitSec += 1800UL;
    return waitSec;
}

bool DisplayGuard::needsDailyCleanSweep(ConfigManager& cfgMgr, const struct tm& nowTm) const {
    int lastClean = cfgMgr.getLastCleanYday();
    // Run once per day at or after 06:00 local time
    return (lastClean != nowTm.tm_yday && nowTm.tm_hour >= 6);
}

void DisplayGuard::flushCanvas(M5Canvas& canvas, ConfigManager& cfgMgr, const struct tm& nowTm,
                               uint32_t nowEpoch, bool forceCleanCycle) {
    M5.Display.wakeup();
    M5.Display.setEpdMode(epd_mode_t::epd_quality);

    // Optional daily anti-ghosting white sweep (keeps Spectra 6 pigments crisp long-term)
    if (forceCleanCycle) {
        Serial.println("[DISP] Running daily anti-ghosting white sweep...");
        M5.Display.fillScreen(S6_WHITE);
        M5.Display.waitDisplay();
        cfgMgr.setLastCleanYday(nowTm.tm_yday);
    }

    // Push PSRAM buffer in a single full-frame Spectra 6 refresh (~15-20s)
    canvas.pushSprite(0, 0);
    M5.Display.waitDisplay();

    // Immediately cut EPD charge-pump bias so panel never degrades while idle
    sleepPanel();

    cfgMgr.recordDisplayRefresh(nowTm.tm_yday, nowEpoch);
}

void DisplayGuard::sleepPanel() {
    M5.Display.waitDisplay();
    M5.Display.sleep();
}
