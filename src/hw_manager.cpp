#include "hw_manager.h"

#include <SD.h>
#include <SPI.h>
#include <esp_sleep.h>
#include <sys/time.h>

bool HwManager::begin() {
    auto cfg = M5.config();
    cfg.clear_display = false; // Never waste an e-ink refresh cycle on boot
    cfg.internal_rtc  = true;
    cfg.internal_spk  = true;
    cfg.internal_mic  = false;
    M5.begin(cfg);

    // Landscape 600x400 orientation for M5Paper Color C151:
    // Verified against M5GFX 0.3.1 paper_color.svg + Panel_FrameBufferBase.inl (offset_rotation=0):
    // r=3 maps logical (x,y) -> panel (fb_x=y, fb_y=599-x), placing the smooth edge on bottom,
    // USB-C on left, PWR top-left, BtnB(G9) & BtnA(G10) top-right, and BtnC(G1) right-edge center.
    M5.Display.setRotation(3);
    M5.Display.setEpdMode(epd_mode_t::epd_quality);

    // Button hold thresholds: snappy 450ms auto-scroll on Prev/Next, deliberate 2.0s hold for Setup Portal
    M5.BtnA.setHoldThresh(450);
    M5.BtnB.setHoldThresh(450);
    M5.BtnC.setHoldThresh(2000);

    // Initialize M5PM1 Power Management IC on internal I2C
    m5pm1_err_t err = _pm1.begin(&M5.In_I2C, M5PM1_DEFAULT_ADDR, M5PM1_I2C_FREQ_100K);
    _pm1Ready = (err == M5PM1_OK);
    if (_pm1Ready) {
        _pm1.setLdoEnable(true); // Enable RGB LED rail (PY_RGB_PWR_EN)
    } else {
        Serial.printf("[HW] M5PM1 init returned %d\n", (int)err);
    }

    _pixels.begin();
    _pixels.setBrightness(40);
    ledsOff();

    // Seed default fallback RTC time if chip lost battery / uninitialized
    if (M5.Rtc.isEnabled()) {
        auto dt = M5.Rtc.getDateTime();
        if (dt.date.year < 2025 || dt.date.year > 2099) {
            M5.Rtc.setDateTime({{2026, 12, 22}, {9, 0, 0}});
        }
        // Sync ESP32 system clock from RX8130CE RTC
        struct tm t = dt.get_tm();
        time_t ep = mktime(&t);
        if (ep > 1700000000) {
            struct timeval tv = { .tv_sec = ep, .tv_usec = 0 };
            settimeofday(&tv, nullptr);
        }
    }

    return true;
}

// ============================================================================
// Onboard SHT40 Temperature & Humidity Sensor (I2C 0x44 on M5.In_I2C)
// ============================================================================
uint8_t HwManager::crc8Sht40(const uint8_t* data, size_t len) {
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; ++b) {
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

ShtReading HwManager::readSht40(float tempOffsetC) {
    ShtReading res;
    uint8_t cmd = 0xFD; // Measure T & RH with high precision
    if (!M5.In_I2C.start(SHT40_I2C_ADDR, false, 100000)) return res;
    bool ok = M5.In_I2C.write(&cmd, 1);
    M5.In_I2C.stop();
    if (!ok) return res;

    delay(12); // Max measurement duration for SHT40 high precision is 8.3ms

    uint8_t buf[6] = {0};
    if (!M5.In_I2C.start(SHT40_I2C_ADDR, true, 100000)) return res;
    ok = M5.In_I2C.read(buf, sizeof(buf), true);
    M5.In_I2C.stop();
    if (!ok) return res;

    if (crc8Sht40(buf, 2) != buf[2] || crc8Sht40(buf + 3, 2) != buf[5]) {
        Serial.println("[HW] SHT40 CRC mismatch");
        return res;
    }

    uint16_t rawT = ((uint16_t)buf[0] << 8) | buf[1];
    uint16_t rawH = ((uint16_t)buf[3] << 8) | buf[4];

    float tempC = -45.0f + 175.0f * ((float)rawT / 65535.0f) + tempOffsetC;
    float rh = -6.0f + 125.0f * ((float)rawH / 65535.0f);
    rh = constrain(rh, 0.0f, 100.0f);

    res.temp_c = tempC;
    res.humidity = rh;
    res.valid = true;
    return res;
}

// ============================================================================
// Power & Battery Telemetry
// ============================================================================
bool HwManager::isUsbPowered() {
    return M5.Power.getVBUSVoltage() > 1000;
}

int HwManager::getBatteryPercent() {
    int lvl = M5.Power.getBatteryLevel();
    if (lvl >= 0 && lvl <= 100) return lvl;
    int mv = M5.Power.getBatteryVoltage();
    if (mv <= 0) return -1;
    return constrain((mv - 3300) * 100 / (4180 - 3300), 0, 100);
}

int HwManager::getBatteryMv() {
    return M5.Power.getBatteryVoltage();
}

// ============================================================================
// RX8130CE RTC Helpers
// ============================================================================
bool HwManager::isRtcValid() {
    if (!M5.Rtc.isEnabled()) return false;
    auto dt = M5.Rtc.getDateTime();
    return (dt.date.year >= 2025 && dt.date.year <= 2099);
}

void HwManager::applyTimezone(const char* tzPosix) {
    if (tzPosix && strlen(tzPosix) > 0) {
        setenv("TZ", tzPosix, 1);
        tzset();
    }
}

bool HwManager::getLocalTime(struct tm& outTm) {
    if (M5.Rtc.isEnabled()) {
        auto dt = M5.Rtc.getDateTime();
        if (dt.date.year >= 2025 && dt.date.year <= 2099) {
            outTm = dt.get_tm();
            mktime(&outTm); // normalize tm_wday & tm_yday
            return true;
        }
    }
    time_t now = time(nullptr);
    if (now > 1700000000) {
        localtime_r(&now, &outTm);
        return true;
    }
    memset(&outTm, 0, sizeof(outTm));
    outTm.tm_year = 2026 - 1900;
    outTm.tm_mon = 11;
    outTm.tm_mday = 22;
    outTm.tm_hour = 9;
    mktime(&outTm);
    return false;
}

uint32_t HwManager::getEpoch() {
    struct tm t;
    getLocalTime(t);
    time_t ep = mktime(&t);
    return ep > 0 ? (uint32_t)ep : 0;
}

bool HwManager::setRtcFromTm(const struct tm& tmVal) {
    struct tm copy = tmVal;
    time_t ep = mktime(&copy);
    if (ep > 0) {
        struct timeval tv = { .tv_sec = ep, .tv_usec = 0 };
        settimeofday(&tv, nullptr);
    }
    if (!M5.Rtc.isEnabled()) return false;
    M5.Rtc.setDateTime(&copy);
    return true;
}

bool HwManager::setRtcFromEpoch(time_t epoch, const char* tzPosix) {
    applyTimezone(tzPosix);
    struct timeval tv = { .tv_sec = epoch, .tv_usec = 0 };
    settimeofday(&tv, nullptr);
    struct tm localTm;
    localtime_r(&epoch, &localTm);
    if (M5.Rtc.isEnabled()) {
        M5.Rtc.setDateTime(&localTm);
    }
    return true;
}

// ============================================================================
// microSD Power & Mount (optional — seamlessly falls back to internal LittleFS)
// ============================================================================
bool HwManager::mountSdIfInserted() {
    if (_sdMounted) return true;
    if (!_pm1Ready) return false;

    // Official PaperColor microSD power & card-detect sequence via M5PM1
    _pm1.pinMode(M5PM1_GPIO_NUM_4, OUTPUT);
    _pm1.digitalWrite(M5PM1_GPIO_NUM_4, HIGH); // PY_SD_DET_EN
    _pm1.pinMode(M5PM1_GPIO_NUM_3, OUTPUT);
    _pm1.digitalWrite(M5PM1_GPIO_NUM_3, HIGH); // PY_SD_PWR_EN
    _pm1.pinMode(M5PM1_GPIO_NUM_1, INPUT_PULLUP); // CARD_DEC (LOW = inserted)
    delay(20);

    if (_pm1.digitalRead(M5PM1_GPIO_NUM_1) != LOW) {
        // No SD card inserted — turn off SD rail to save battery
        _pm1.digitalWrite(M5PM1_GPIO_NUM_3, LOW);
        _pm1.digitalWrite(M5PM1_GPIO_NUM_4, LOW);
        _sdMounted = false;
        return false;
    }

    M5.Display.waitDisplay();
    SPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
    if (!SD.begin(PIN_SD_CS, SPI, 16000000)) {
        Serial.println("[HW] SD card present but mount failed");
        _pm1.digitalWrite(M5PM1_GPIO_NUM_3, LOW);
        _sdMounted = false;
        return false;
    }
    _sdMounted = true;
    Serial.println("[HW] microSD mounted successfully");
    return true;
}

void HwManager::unmountAndPowerDownSd() {
    if (_sdMounted) {
        SD.end();
        _sdMounted = false;
    }
    if (_pm1Ready) {
        _pm1.digitalWrite(M5PM1_GPIO_NUM_3, LOW);
        _pm1.digitalWrite(M5PM1_GPIO_NUM_4, LOW);
    }
}

// ============================================================================
// RGB LEDs & Subtle Speaker Ticks for Zero-Refresh Navigation Feedback
// ============================================================================
void HwManager::setLeds(uint8_t r, uint8_t g, uint8_t b, uint8_t brightness) {
    if (_pm1Ready) _pm1.setLdoEnable(true);
    _pixels.setBrightness(brightness);
    uint32_t c = _pixels.Color(r, g, b);
    for (uint8_t i = 0; i < RGB_LED_COUNT; ++i) {
        _pixels.setPixelColor(i, c);
    }
    _pixels.show();
}

void HwManager::setAppPreviewLed(AppView view) {
    // Distinct color signature per app so user can jump across apps blindly before e-ink refreshes
    switch (view) {
        case AppView::DASHBOARD:  setLeds(255, 255, 255, 35); break; // Crisp White
        case AppView::CALENDAR:   setLeds(0,   90,  255, 45); break; // Blue
        case AppView::PANCHANG:   setLeds(255, 85,  0,   45); break; // Saffron Orange
        case AppView::WEATHER:    setLeds(255, 190, 0,   45); break; // Amber/Yellow
        case AppView::NEWS:       setLeds(240, 30,  30,  45); break; // Red
        case AppView::DICTIONARY: setLeds(0,   200, 70,  45); break; // Green
        case AppView::GITA:       setLeds(255, 140, 0,   45); break; // Deep Gold
        case AppView::PHOTO:      setLeds(190, 0,   255, 45); break; // Purple
        case AppView::RADIO:      setLeds(0,   220, 220, 45); break; // Cyan
        case AppView::TRENDS:     setLeds(255, 40,  140, 45); break; // Magenta
        case AppView::DAILY_ART:  setLeds(255, 210, 0,   45); break; // Gold
        default:                  ledsOff(); break;
    }
}

void HwManager::ledsOff() {
    _pixels.clear();
    _pixels.show();
}

void HwManager::playTick(bool enabled, uint16_t freqHz, uint16_t ms) {
    if (!enabled) return;
    M5.Speaker.setVolume(65);
    M5.Speaker.tone(freqHz, ms);
}

void HwManager::playConfirmChime(bool enabled) {
    if (!enabled) return;
    M5.Speaker.setVolume(75);
    M5.Speaker.tone(1800, 40);
    delay(45);
    M5.Speaker.tone(2400, 55);
}

// ============================================================================
// Deep Sleep: Wake on BOTH Hourly Timer/RTC AND Any of the 3 User Buttons
// ============================================================================
void HwManager::enterDeepSleepUntilNextRefresh(uint32_t sleepSeconds) {
    if (sleepSeconds < 10) sleepSeconds = 10;

    ledsOff();
    unmountAndPowerDownSd();
    M5.Speaker.end();
    M5.Display.waitDisplay();
    M5.Display.sleep();

    if (_pm1Ready) {
        _pm1.setLdoEnable(false); // Power down RGB LED LDO during deep sleep
    }

    // Wake on ESP32-S3 timer (accurate enough for hourly desk display, keeps 3-button wake working!)
    esp_sleep_enable_timer_wakeup((uint64_t)sleepSeconds * 1000000ULL);

    // Also wake immediately when user presses ANY of the 3 programmable buttons (G1, G9, G10 are RTC GPIOs)
    uint64_t btnMask = (1ULL << PIN_BTN_A) | (1ULL << PIN_BTN_B) | (1ULL << PIN_BTN_C);
    esp_sleep_enable_ext1_wakeup(btnMask, ESP_EXT1_WAKEUP_ANY_LOW);

    Serial.printf("[HW] Entering deep sleep for %lu s (buttons A/B/C armed)\n",
                  (unsigned long)sleepSeconds);
    Serial.flush();
    delay(30);
    esp_deep_sleep_start();
}

bool HwManager::wasWokenByButton() const {
    return esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1;
}

bool HwManager::wasWokenByRtc() const {
    auto c = esp_sleep_get_wakeup_cause();
    return (c == ESP_SLEEP_WAKEUP_TIMER || c == ESP_SLEEP_WAKEUP_EXT0);
}

uint64_t HwManager::getWakeButtonMask() const {
    if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT1) return 0;
    return esp_sleep_get_ext1_wakeup_status();
}
