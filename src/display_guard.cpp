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
    // Align to top of the hour (or configured interval >= 30 min)
    uint32_t intervalSec = (uint32_t)max((uint8_t)30, cfg.refresh_interval_min) * 60UL;
    uint32_t secIntoHour = (uint32_t)nowTm.tm_min * 60UL + (uint32_t)nowTm.tm_sec;

    uint32_t waitSec;
    if (intervalSec == 3600) {
        waitSec = 3600 - secIntoHour;
        if (waitSec < 30) waitSec += 3600; // Avoid double-waking right at :59:55
    } else {
        uint32_t rem = secIntoHour % intervalSec;
        waitSec = intervalSec - rem;
        if (waitSec < 30) waitSec += intervalSec;
    }

    // If waking during quiet hours, jump straight to quiet_end_hour:00!
    if (cfg.quiet_hours_enabled) {
        int nextHour = (nowTm.tm_hour + (int)((secIntoHour + waitSec) / 3600)) % 24;
        if (isQuietHours(cfg, nextHour)) {
            int curTotalMin = nowTm.tm_hour * 60 + nowTm.tm_min;
            int wakeTotalMin = cfg.quiet_end_hour * 60;
            int deltaMin = wakeTotalMin - curTotalMin;
            if (deltaMin <= 0) deltaMin += 24 * 60;
            waitSec = (uint32_t)deltaMin * 60UL - (uint32_t)nowTm.tm_sec;
            if (waitSec < 60) waitSec = 60;
        }
    }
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
