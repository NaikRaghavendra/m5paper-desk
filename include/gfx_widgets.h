#pragma once

#include <Arduino.h>
#include <M5Unified.h>
#include <time.h>
#include "app_types.h"

/**
 * Intuitive Spectra 6 vector graphics widgets designed to minimize text
 * and maximize glanceability on a 600x400 6-color reflective e-ink panel.
 */
namespace GfxWidgets {

// Deterministic non-overlapping rectangle layout primitive
struct Rect {
    int x;
    int y;
    int w;
    int h;

    Rect(int x_ = 0, int y_ = 0, int w_ = 0, int h_ = 0) : x(x_), y(y_), w(w_), h(h_) {}

    int right()  const { return x + w; }
    int bottom() const { return y + h; }
    int cx()     const { return x + w / 2; }
    int cy()     const { return y + h / 2; }

    Rect inset(int dx, int dy) const {
        return {x + dx, y + dy, max(0, w - 2 * dx), max(0, h - 2 * dy)};
    }
    Rect takeLeft(int takeW, int gap = 0) {
        int tw = min(takeW, w);
        Rect r = {x, y, tw, h};
        int adv = min(w, tw + gap);
        x += adv; w -= adv;
        return r;
    }
    Rect takeRight(int takeW, int gap = 0) {
        int tw = min(takeW, w);
        Rect r = {x + w - tw, y, tw, h};
        w = max(0, w - tw - gap);
        return r;
    }
    Rect takeTop(int takeH, int gap = 0) {
        int th = min(takeH, h);
        Rect r = {x, y, w, th};
        int adv = min(h, th + gap);
        y += adv; h -= adv;
        return r;
    }
    Rect takeBottom(int takeH, int gap = 0) {
        int th = min(takeH, h);
        Rect r = {x, y + h - th, w, th};
        h = max(0, h - th - gap);
        return r;
    }
    Rect col(int idx, int count, int gap = 0) const {
        int cw = (w - gap * (count - 1)) / count;
        return {x + idx * (cw + gap), y, cw, h};
    }
    Rect row(int idx, int count, int gap = 0) const {
        int rh = (h - gap * (count - 1)) / count;
        return {x, y + idx * (rh + gap), w, rh};
    }
    Rect notchSafe(int notchLeft = 570, int notchTop = 158, int notchBottom = 230) const {
        if (y < notchBottom && bottom() > notchTop && right() > notchLeft) {
            return {x, y, max(0, notchLeft - x), h};
        }
        return *this;
    }
};

// Crisp thick circular arc (startDeg = -90 is 12 o'clock, clockwise)
void drawThickArc(M5Canvas& cv, int cx, int cy, int rOuter, int rInner,
                  float startDeg, float sweepDeg, uint16_t color);

// Concentric 3-ring progress dial:
//   Outer (Blue)  = % of year completed
//   Middle (Green) = % of months elapsed in year
//   Inner (Red)   = % of days completed in current month
void drawConcentricYearRings(M5Canvas& cv, int cx, int cy, int outerR,
                             float yearPct, float monthPct, float dayPct,
                             int dayOfYear, int daysInYear);

// Bauhaus minimalist analog clock (ideal for hourly updates)
void drawAnalogClock(M5Canvas& cv, int cx, int cy, int radius, int hour, int minute);

// High-contrast weather icons from Open-Meteo WMO code (0..99)
void drawWeatherIcon(M5Canvas& cv, int cx, int cy, int size, uint8_t wmoCode);

// Status bar icons (minimal text, intuitive symbols)
void drawBatteryIcon(M5Canvas& cv, int x, int y, int pct, bool usbCharging);
void drawWifiIcon(M5Canvas& cv, int x, int y, bool connected, bool configured);
void drawThermometerIcon(M5Canvas& cv, int x, int y, uint16_t color);
void drawDropletIcon(M5Canvas& cv, int x, int y, uint16_t color);
void drawHomeIcon(M5Canvas& cv, int x, int y, uint16_t color);
void drawWindIcon(M5Canvas& cv, int x, int y, uint16_t color);
void drawMoonPhase(M5Canvas& cv, int cx, int cy, int radius, float phase0to1, bool darkBg = false, uint16_t litColor = S6_YELLOW);
void drawSoundWaveIcon(M5Canvas& cv, int cx, int cy, int radius, bool active);
void drawLotusDivider(M5Canvas& cv, int cx, int y, int width);

// Reusable vector icons for Panchangam, Weather, and Setup prompts
void drawSunriseIcon(M5Canvas& cv, int cx, int cy, uint16_t color);
void drawSunsetIcon(M5Canvas& cv, int cx, int cy, uint16_t color);
void drawStarIcon(M5Canvas& cv, int cx, int cy, int r, uint16_t color);
void drawDualRingsIcon(M5Canvas& cv, int cx, int cy, uint16_t col1, uint16_t col2);
void drawBalanceTileIcon(M5Canvas& cv, int cx, int cy, uint16_t color);
void drawGearIcon(M5Canvas& cv, int cx, int cy, uint16_t color, uint16_t bgCol = S6_WHITE);
// dir: 0=up, 1=down, 2=right, 3=left
void drawArrowIcon(M5Canvas& cv, int cx, int cy, uint8_t dir, uint16_t color);

// Crisp numeric temperature with geometric degree ring (avoids missing 0xB0 glyph in 7-bit fonts)
void drawTempString(M5Canvas& cv, int x, int y, float tempC, bool showDecimal,
                    bool showUnitC, const lgfx::IFont* font, uint16_t color,
                    textdatum_t datum = middle_left);

// Color-coded German article/POS pill badge (Blue=der, Red=die, Green=das, Yellow+Black=other)
int drawArticleBadge(M5Canvas& cv, int x, int y, const char* article);

// Hardware-accurate edge button indicators for M5PaperColor C151 (setRotation(3)):
//   Top edge:   Btn B (G9, x=458) = Prev/Vol-, Btn A (G10, x=544) = Next/Vol+
//   Right edge: Btn C (G1, y=194) = Action / Hold Gear for Setup
void drawTopButtonHints(M5Canvas& cv, bool volMode);
void drawRightButtonHint(M5Canvas& cv, const char* hint);

// Bottom navigation dock with crisp miniature vector icons for all 9 apps + right-edge Btn C hint
void setDailyArtEnabled(bool enabled);
void drawAppDock(M5Canvas& cv, AppView active, const char* actionHint);

// Render 1-bit MSB-first monochrome bitmap (used for HarfBuzz-shaped Devanagari Gita verses)
void drawMonoBitmap(M5Canvas& cv, int x, int y, uint16_t w, uint16_t h,
                    const uint8_t* bitmap, uint16_t fgColor);

// Render crisp QR code (using ricmoo/QRCode)
void drawQrCode(M5Canvas& cv, int x, int y, int boxSize, const char* payload);

// Single-line dynamic text helper: picks largest bold font fitting (maxW, maxH), trims with "..." only if needed
void drawFittedString(M5Canvas& cv, int x, int y, int maxW, int maxH,
                      const String& text, uint16_t color, textdatum_t datum = middle_left);

// Rect-based single-line fitted text (auto-anchors to datum inside r)
void drawFittedInRect(M5Canvas& cv, const Rect& r, const String& text,
                      uint16_t color, textdatum_t datum = middle_center);

// Word-wrapped text helper returning final Y
int drawWrappedText(M5Canvas& cv, int x, int y, int maxW, int maxLines,
                    int lineHeight, const String& text, uint16_t color);

// Rect-based word-wrapped text (fills r using largest bold font that fits both width & height)
int drawWrappedInRect(M5Canvas& cv, const Rect& r, const String& text, uint16_t color);

// Helper: leap year & calendar math
bool isLeapYear(int year);
int daysInMonth(int year, int month1to12);
int daysInYear(int year);
int dayOfYear(int year, int month1to12, int day1to31);

} // namespace GfxWidgets
