#pragma once

#include <Arduino.h>
#include <M5Unified.h>
#include <M5PM1.h>
#include <Adafruit_NeoPixel.h>
#include <time.h>
#include "app_types.h"

class HwManager {
public:
    bool begin();

    // Sensors & Power
    ShtReading readSht40(float tempOffsetC);
    bool isUsbPowered();
    int getBatteryPercent();
    int getBatteryMv();

    // RTC (RX8130CE via M5Unified)
    bool isRtcValid();
    bool getLocalTime(struct tm& outTm);
    uint32_t getEpoch();
    bool setRtcFromTm(const struct tm& tmVal);
    bool setRtcFromEpoch(time_t epoch, const char* tzPosix);
    void applyTimezone(const char* tzPosix);

    // microSD (M5PM1 power-controlled)
    bool mountSdIfInserted();
    void unmountAndPowerDownSd();
    bool isSdMounted() const { return _sdMounted; }

    // RGB LEDs (GPIO21, powered by M5PM1 LDO)
    void setLeds(uint8_t r, uint8_t g, uint8_t b, uint8_t brightness = 40);
    void setAppPreviewLed(AppView view);
    void ledsOff();

    // Subtle audio tick feedback (respects mute setting)
    void playTick(bool enabled, uint16_t freqHz = 2200, uint16_t ms = 25);
    void playConfirmChime(bool enabled);

    // Battery-first Deep Sleep with RX8130CE RTC wake + 3-Button GPIO wake
    void enterDeepSleepUntilNextRefresh(uint32_t sleepSeconds);

    // Wakeup reason helpers
    bool wasWokenByButton() const;
    bool wasWokenByRtc() const;
    uint64_t getWakeButtonMask() const;

    M5PM1& pm1() { return _pm1; }

private:
    M5PM1 _pm1;
    Adafruit_NeoPixel _pixels{RGB_LED_COUNT, PIN_RGB_LED, NEO_GRB + NEO_KHZ800};
    bool _pm1Ready = false;
    bool _sdMounted = false;

    static uint8_t crc8Sht40(const uint8_t* data, size_t len);
};
