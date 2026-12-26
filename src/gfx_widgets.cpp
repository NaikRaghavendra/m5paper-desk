#include "gfx_widgets.h"
#include "fonts_de.h"

#include <math.h>
#include <qrcode.h>

namespace GfxWidgets {

bool isLeapYear(int year) {
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int daysInMonth(int year, int month1to12) {
    static const int d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month1to12 < 1 || month1to12 > 12) return 30;
    if (month1to12 == 2 && isLeapYear(year)) return 29;
    return d[month1to12 - 1];
}

int daysInYear(int year) {
    return isLeapYear(year) ? 366 : 365;
}

int dayOfYear(int year, int month1to12, int day1to31) {
    int total = 0;
    for (int m = 1; m < month1to12; ++m) total += daysInMonth(year, m);
    return total + day1to31;
}

// ============================================================================
// Crisp Flat Spectra 6 Thick Arc (No anti-aliasing blur — razor sharp pigments)
// ============================================================================
void drawThickArc(M5Canvas& cv, int cx, int cy, int rOuter, int rInner,
                  float startDeg, float sweepDeg, uint16_t color) {
    if (sweepDeg <= 0.1f) return;
    if (sweepDeg >= 360.0f) sweepDeg = 360.0f;

    // M5GFX fillArc uses degrees where 0 = 3 o'clock, clockwise
    // Wait: M5GFX fillArc handles crisp solid arcs natively!
    float a0 = startDeg;
    float a1 = startDeg + sweepDeg;
    if (a0 < 0) { a0 += 360.0f; a1 += 360.0f; }
    cv.fillArc(cx, cy, rOuter, rInner, a0, a1, color);
}

// ============================================================================
// Concentric Year / Month / Day Progress Rings
//   Outer  (BLUE)  : % Year completed
//   Middle (GREEN) : % Months elapsed in year
//   Inner  (RED)   : % Days completed in current month
// ============================================================================
void drawConcentricYearRings(M5Canvas& cv, int cx, int cy, int outerR,
                             float yearPct, float monthPct, float dayPct,
                             int doy, int diy) {
    const int ringW = max(9, outerR / 8);
    const int gap   = max(4, outerR / 19);

    const int r1Out = outerR;
    const int r1In  = r1Out - ringW;

    const int r2Out = r1In - gap;
    const int r2In  = r2Out - ringW;

    const int r3Out = r2In - gap;
    const int r3In  = r3Out - ringW;

    // Crisp dotted/outlined empty tracks in pure Black on White (no gray on Spectra 6)
    cv.drawCircle(cx, cy, r1Out, S6_BLACK);
    cv.drawCircle(cx, cy, r1In,  S6_BLACK);
    cv.drawCircle(cx, cy, r2Out, S6_BLACK);
    cv.drawCircle(cx, cy, r2In,  S6_BLACK);
    cv.drawCircle(cx, cy, r3Out, S6_BLACK);
    cv.drawCircle(cx, cy, r3In,  S6_BLACK);

    // Subtle track hatch ticks at 12, 3, 6, 9 o'clock
    for (int k = 0; k < 4; ++k) {
        float rad = k * (float)M_PI / 2.0f;
        int x0 = cx + (int)(cosf(rad) * (r1Out + 2));
        int y0 = cy + (int)(sinf(rad) * (r1Out + 2));
        int x1 = cx + (int)(cosf(rad) * (r1Out + 6));
        int y1 = cy + (int)(sinf(rad) * (r1Out + 6));
        cv.drawLine(x0, y0, x1, y1, S6_BLACK);
    }

    // Active pigment sweeps starting from 12 o'clock (-90 deg)
    drawThickArc(cv, cx, cy, r1Out - 1, r1In + 1, -90.0f, constrain(yearPct, 0.0f, 100.0f) * 3.6f, S6_BLUE);
    drawThickArc(cv, cx, cy, r2Out - 1, r2In + 1, -90.0f, constrain(monthPct, 0.0f, 100.0f) * 3.6f, S6_GREEN);
    drawThickArc(cv, cx, cy, r3Out - 1, r3In + 1, -90.0f, constrain(dayPct, 0.0f, 100.0f) * 3.6f, S6_RED);

    // Re-stroke clean crisp ring borders over filled arcs
    cv.drawCircle(cx, cy, r1Out, S6_BLACK);
    cv.drawCircle(cx, cy, r1In,  S6_BLACK);
    cv.drawCircle(cx, cy, r2Out, S6_BLACK);
    cv.drawCircle(cx, cy, r2In,  S6_BLACK);
    cv.drawCircle(cx, cy, r3Out, S6_BLACK);
    cv.drawCircle(cx, cy, r3In,  S6_BLACK);

    // Center badge: big year percentage + day count fitted inside inner ring chord
    char pctBuf[12], dayBuf[16];
    snprintf(pctBuf, sizeof(pctBuf), "%d%%", (int)roundf(yearPct));
    snprintf(dayBuf, sizeof(dayBuf), "%d/%d", doy, diy);

    int chordW = max(24, (int)(2.0f * sqrtf(max(0.0f, (float)(r3In * r3In) - 121.0f))) - 8);
    drawFittedString(cv, cx, cy - 7, chordW, 24, String(pctBuf), S6_BLACK, middle_center);
    drawFittedString(cv, cx, cy + 11, chordW, 18, String(dayBuf), S6_BLUE, middle_center);
}

// ============================================================================
// Bauhaus Analog Clock (Bold Spectra 6 colors, ultra-legible at a glance)
// ============================================================================
void drawAnalogClock(M5Canvas& cv, int cx, int cy, int radius, int hour, int minute) {
    cv.fillCircle(cx, cy, radius, S6_WHITE);
    cv.drawCircle(cx, cy, radius, S6_BLACK);
    cv.drawCircle(cx, cy, radius - 1, S6_BLACK);

    // 12 hour markers (cardinal 12/3/6/9 in Red/Blue bold ticks)
    for (int i = 0; i < 12; ++i) {
        float ang = (i * 30.0f - 90.0f) * (float)M_PI / 180.0f;
        int len = (i % 3 == 0) ? 10 : 5;
        int x0 = cx + (int)(cosf(ang) * (radius - 3));
        int y0 = cy + (int)(sinf(ang) * (radius - 3));
        int x1 = cx + (int)(cosf(ang) * (radius - 3 - len));
        int y1 = cy + (int)(sinf(ang) * (radius - 3 - len));
        uint16_t col = (i == 0) ? S6_RED : S6_BLACK;
        cv.drawLine(x0, y0, x1, y1, col);
        if (i % 3 == 0) {
            cv.drawLine(x0 + 1, y0, x1 + 1, y1, col);
            cv.drawLine(x0, y0 + 1, x1, y1 + 1, col);
        }
    }

    // Hour hand (slim Black)
    float hrAng = (((hour % 12) + minute / 60.0f) * 30.0f - 90.0f) * (float)M_PI / 180.0f;
    int hx = cx + (int)(cosf(hrAng) * (radius * 0.54f));
    int hy = cy + (int)(sinf(hrAng) * (radius * 0.54f));
    cv.drawWideLine(cx, cy, hx, hy, 2.5f, S6_BLACK);

    // Minute hand (medium Black)
    float minAng = (minute * 6.0f - 90.0f) * (float)M_PI / 180.0f;
    int mx = cx + (int)(cosf(minAng) * (radius * 0.76f));
    int my = cy + (int)(sinf(minAng) * (radius * 0.76f));
    cv.drawWideLine(cx, cy, mx, my, 2.5f, S6_BLACK);

    // Center red dot
    cv.fillCircle(cx, cy, 4, S6_RED);
    cv.drawCircle(cx, cy, 4, S6_BLACK);
}

// ============================================================================
// Intuitive Vector Weather Icons (Open-Meteo WMO codes -> bold 6-color art)
// ============================================================================
static void drawCloudShape(M5Canvas& cv, int cx, int cy, int s, uint16_t fillCol) {
    int r1 = s / 3;
    int r2 = s / 4;
    cv.fillCircle(cx - r2, cy + 2, r2, fillCol);
    cv.fillCircle(cx, cy - r2 / 2, r1, fillCol);
    cv.fillCircle(cx + r1, cy + 2, r2, fillCol);
    cv.fillRect(cx - r2, cy + 2, r1 + r2, r2 + 1, fillCol);

    // Crisp black outline for e-ink clarity
    cv.drawCircle(cx - r2, cy + 2, r2, S6_BLACK);
    cv.drawCircle(cx, cy - r2 / 2, r1, S6_BLACK);
    cv.drawCircle(cx + r1, cy + 2, r2, S6_BLACK);
    cv.fillCircle(cx - r2, cy + 2, r2 - 2, fillCol);
    cv.fillCircle(cx, cy - r2 / 2, r1 - 2, fillCol);
    cv.fillCircle(cx + r1, cy + 2, r2 - 2, fillCol);
    cv.fillRect(cx - r2, cy + 1, r1 + r2, r2 - 1, fillCol);
    cv.drawFastHLine(cx - r2, cy + r2 + 2, r1 + r2, S6_BLACK);
}

static void drawSunShape(M5Canvas& cv, int cx, int cy, int r) {
    for (int i = 0; i < 8; ++i) {
        float ang = i * 45.0f * (float)M_PI / 180.0f;
        int x0 = cx + (int)(cosf(ang) * (r + 3));
        int y0 = cy + (int)(sinf(ang) * (r + 3));
        int x1 = cx + (int)(cosf(ang) * (r + 8));
        int y1 = cy + (int)(sinf(ang) * (r + 8));
        cv.drawWideLine(x0, y0, x1, y1, 2.0f, S6_RED);
    }
    cv.fillCircle(cx, cy, r, S6_YELLOW);
    cv.drawCircle(cx, cy, r, S6_BLACK);
}

void drawWeatherIcon(M5Canvas& cv, int cx, int cy, int size, uint8_t wmoCode) {
    int r = size / 3;
    if (wmoCode == 0) {
        drawSunShape(cv, cx, cy, r);
    } else if (wmoCode <= 2) {
        drawSunShape(cv, cx - r / 2, cy - r / 2, r * 2 / 3);
        drawCloudShape(cv, cx + 3, cy + 5, size * 3 / 4, S6_WHITE);
    } else if (wmoCode == 3) {
        drawCloudShape(cv, cx - 2, cy, size * 4 / 5, S6_WHITE);
    } else if (wmoCode == 45 || wmoCode == 48) {
        drawCloudShape(cv, cx, cy - 6, size * 2 / 3, S6_WHITE);
        for (int i = 0; i < 3; ++i) {
            int y = cy + 9 + i * 5;
            cv.drawFastHLine(cx - r, y, r * 2, S6_BLUE);
            cv.drawFastHLine(cx - r, y + 1, r * 2, S6_BLUE);
        }
    } else if ((wmoCode >= 51 && wmoCode <= 67) || (wmoCode >= 80 && wmoCode <= 82)) {
        drawCloudShape(cv, cx, cy - 6, size * 3 / 4, S6_WHITE);
        for (int i = -1; i <= 1; ++i) {
            int rx = cx + i * (r / 2 + 2);
            cv.drawWideLine(rx, cy + 9, rx - 3, cy + 18, 2.0f, S6_BLUE);
        }
    } else if ((wmoCode >= 71 && wmoCode <= 77) || wmoCode == 85 || wmoCode == 86) {
        drawCloudShape(cv, cx, cy - 6, size * 3 / 4, S6_WHITE);
        for (int i = -1; i <= 1; ++i) {
            int sx = cx + i * (r / 2 + 3);
            int sy = cy + 14;
            cv.drawLine(sx - 3, sy, sx + 3, sy, S6_BLUE);
            cv.drawLine(sx, sy - 3, sx, sy + 3, S6_BLUE);
            cv.drawLine(sx - 2, sy - 2, sx + 2, sy + 2, S6_BLUE);
            cv.drawLine(sx - 2, sy + 2, sx + 2, sy - 2, S6_BLUE);
        }
    } else if (wmoCode >= 95) {
        drawCloudShape(cv, cx, cy - 7, size * 3 / 4, S6_BLUE);
        cv.fillTriangle(cx + 2, cy + 4, cx - 6, cy + 14, cx + 1, cy + 14, S6_YELLOW);
        cv.fillTriangle(cx, cy + 12, cx - 3, cy + 23, cx + 7, cy + 12, S6_YELLOW);
        cv.drawLine(cx + 2, cy + 4, cx - 6, cy + 14, S6_RED);
        cv.drawLine(cx + 7, cy + 12, cx - 3, cy + 23, S6_RED);
    } else {
        drawCloudShape(cv, cx, cy, size * 3 / 4, S6_WHITE);
    }
}

// ============================================================================
// Minimalist Status Icons & Geometric Temperature Renderer
// ============================================================================
void drawBatteryIcon(M5Canvas& cv, int x, int y, int pct, bool usbCharging) {
    cv.drawRect(x, y, 26, 14, S6_WHITE);
    cv.fillRect(x + 26, y + 4, 3, 6, S6_WHITE);

    int clamped = constrain(pct, 0, 100);
    int fillW = (clamped * 22) / 100;
    uint16_t fillCol = (clamped <= 20) ? S6_RED : (clamped <= 45 ? S6_YELLOW : S6_GREEN);
    if (fillW > 0) {
        cv.fillRect(x + 2, y + 2, fillW, 10, fillCol);
    }
    if (usbCharging) {
        cv.fillTriangle(x + 34, y, x + 30, y + 7, x + 34, y + 7, S6_YELLOW);
        cv.fillTriangle(x + 33, y + 6, x + 37, y + 6, x + 32, y + 14, S6_YELLOW);
    }
}

void drawWifiIcon(M5Canvas& cv, int x, int y, bool connected, bool configured) {
    uint16_t col = connected ? S6_GREEN : (configured ? S6_YELLOW : S6_RED);
    int cx = x + 12;
    int cy = y + 17;
    cv.fillCircle(cx, cy, 3, col);
    drawThickArc(cv, cx, cy, 9, 6, 225.0f, 90.0f, col);
    drawThickArc(cv, cx, cy, 15, 12, 225.0f, 90.0f, col);
    if (!connected) {
        cv.drawWideLine(x + 2, y + 3, x + 22, y + 18, 2.5f, S6_RED);
    }
}

void drawThermometerIcon(M5Canvas& cv, int x, int y, uint16_t color) {
    cv.drawRoundRect(x + 3, y, 6, 12, 3, color);
    cv.fillCircle(x + 6, y + 13, 4, color);
    cv.fillRect(x + 5, y + 5, 2, 7, color);
}

void drawDropletIcon(M5Canvas& cv, int x, int y, uint16_t color) {
    cv.fillTriangle(x + 6, y, x + 1, y + 11, x + 11, y + 11, color);
    cv.fillCircle(x + 6, y + 12, 5, color);
}

void drawHomeIcon(M5Canvas& cv, int x, int y, uint16_t color) {
    cv.fillTriangle(x + 9, y, x, y + 9, x + 18, y + 9, color);
    cv.fillRect(x + 3, y + 9, 12, 9, color);
    cv.fillRect(x + 7, y + 12, 4, 6, S6_BLACK);
}

void drawWindIcon(M5Canvas& cv, int x, int y, uint16_t color) {
    cv.drawFastHLine(x, y + 3, 12, color);
    cv.drawFastHLine(x, y + 4, 12, color);
    cv.drawCircle(x + 12, y + 2, 2, color);
    cv.drawFastHLine(x + 2, y + 8, 14, color);
    cv.drawFastHLine(x + 2, y + 9, 14, color);
    cv.drawFastHLine(x, y + 13, 10, color);
}

void drawMoonPhase(M5Canvas& cv, int cx, int cy, int r, float phase0to1, bool darkBg, uint16_t litColor) {
    // Accurate astronomical lunar disc: Yellow lit portion vs Black shadow
    // phase: 0.0 = New Moon, 0.25 = First Quarter, 0.5 = Full Moon, 0.75 = Last Quarter
    float ph = fmodf(phase0to1, 1.0f);
    if (ph < 0.0f) ph += 1.0f;
    bool waxing = (ph <= 0.5f);
    float k = cosf(ph * 2.0f * (float)M_PI); // +1 at New, 0 at Quarter, -1 at Full

    if (!darkBg && r >= 16) {
        cv.drawCircle(cx, cy, r + 3, S6_BLUE);
    }
    cv.fillCircle(cx, cy, r, S6_BLACK);

    for (int dy = -r + 1; dy <= r - 1; ++dy) {
        float halfW = sqrtf(fmaxf(0.0f, (float)(r * r - dy * dy)));
        float termX = k * halfW; // terminator x offset
        int xStart, xEnd;
        if (waxing) {
            // Right limb (+halfW) is illuminated, terminator sweeps from +halfW -> -halfW
            xStart = (int)ceilf(termX);
            xEnd   = (int)floorf(halfW);
        } else {
            // Left limb (-halfW) is illuminated, terminator sweeps from -halfW -> +halfW
            xStart = (int)ceilf(-halfW);
            xEnd   = (int)floorf(-termX);
        }
        if (xEnd >= xStart) {
            cv.drawFastHLine(cx + xStart, cy + dy, xEnd - xStart + 1, litColor);
        }
    }

    // Crisp 1px contrasting double-rim so both lit (yellow) and shadow (black) limbs
    // stay sharp against black, blue, or white backgrounds
    cv.drawCircle(cx, cy, r, S6_BLACK);
    cv.drawCircle(cx, cy, r + 1, darkBg ? S6_WHITE : S6_BLACK);
}

void drawTempString(M5Canvas& cv, int x, int y, float tempC, bool showDecimal,
                    bool showUnitC, const lgfx::IFont* font, uint16_t color,
                    textdatum_t datum) {
    char num[16];
    if (showDecimal) snprintf(num, sizeof(num), "%.1f", tempC);
    else snprintf(num, sizeof(num), "%.0f", tempC);

    cv.setFont(font);
    cv.setTextColor(color);
    int numW = cv.textWidth(num);
    int fh   = cv.fontHeight();
    int degR = max(2, fh / 10);
    int degSpace = degR * 2 + 4;
    int cW = showUnitC ? cv.textWidth("C") : 0;
    int totalW = numW + degSpace + cW;

    int startX = x;
    if (datum == middle_center || datum == top_center) startX = x - totalW / 2;
    else if (datum == middle_right || datum == top_right) startX = x - totalW;

    cv.setTextDatum(datum == top_left || datum == top_center || datum == top_right ? top_left : middle_left);
    cv.drawString(num, startX, y);

    // Draw crisp geometric degree ring at cap height
    int degX = startX + numW + degR + 2;
    int degY = (datum == top_left || datum == top_center || datum == top_right)
                   ? (y + degR + 2)
                   : (y - fh / 3 + degR);
    cv.drawCircle(degX, degY, degR, color);
    if (degR >= 3) cv.drawCircle(degX, degY, degR - 1, color);

    if (showUnitC) {
        cv.drawString("C", startX + numW + degSpace, y);
    }
}

void drawSoundWaveIcon(M5Canvas& cv, int cx, int cy, int radius, bool active) {
    cv.fillRect(cx - radius, cy - radius / 3, radius / 2, (radius * 2) / 3, S6_BLACK);
    cv.fillTriangle(cx - radius / 2, cy - radius / 3,
                    cx + radius / 6, cy - (radius * 3) / 4,
                    cx + radius / 6, cy + (radius * 3) / 4, S6_BLUE);
    cv.fillTriangle(cx - radius / 2, cy + radius / 3,
                    cx - radius / 2, cy - radius / 3,
                    cx + radius / 6, cy + (radius * 3) / 4, S6_BLUE);

    if (active) {
        drawThickArc(cv, cx + radius / 5, cy, radius * 2 / 3, radius * 2 / 3 - 4, -45.0f, 90.0f, S6_GREEN);
        drawThickArc(cv, cx + radius / 5, cy, radius, radius - 4, -45.0f, 90.0f, S6_RED);
    } else {
        cv.drawWideLine(cx + radius / 3, cy - 10, cx + radius, cy + 10, 3.0f, S6_RED);
        cv.drawWideLine(cx + radius / 3, cy + 10, cx + radius, cy - 10, 3.0f, S6_RED);
    }
}

void drawLotusDivider(M5Canvas& cv, int cx, int y, int width) {
    int half = width / 2;
    cv.drawFastHLine(cx - half, y, half - 22, S6_RED);
    cv.drawFastHLine(cx + 22, y, half - 22, S6_RED);
    cv.fillEllipse(cx - 10, y, 7, 4, S6_RED);
    cv.fillEllipse(cx + 10, y, 7, 4, S6_RED);
    cv.fillEllipse(cx, y - 2, 5, 8, S6_YELLOW);
    cv.drawEllipse(cx, y - 2, 5, 8, S6_RED);
    cv.fillCircle(cx, y + 3, 3, S6_GREEN);
}

int drawArticleBadge(M5Canvas& cv, int x, int y, const char* article) {
    uint16_t bg = S6_YELLOW;
    uint16_t fg = S6_BLACK;
    if (strcmp(article, "der") == 0) { bg = S6_BLUE;  fg = S6_WHITE; }
    else if (strcmp(article, "die") == 0) { bg = S6_RED;   fg = S6_WHITE; }
    else if (strcmp(article, "das") == 0) { bg = S6_GREEN; fg = S6_WHITE; }

    cv.setFont(&fonts::FreeSansBold12pt7b);
    int w = max(58, (int)cv.textWidth(article) + 22);
    cv.fillRoundRect(x, y, w, 30, 8, bg);
    cv.drawRoundRect(x, y, w, 30, 8, S6_BLACK);
    cv.setTextDatum(middle_center);
    cv.setTextColor(fg);
    cv.drawString(article, x + w / 2, y + 15);
    return w;
}

// ============================================================================
// Miniature Vector Icons for the 9-App Bottom Dock (Replaces wordy labels!)
// ============================================================================
static void drawMiniAppIcon(M5Canvas& cv, AppView v, int cx, int cy, uint16_t col, uint16_t bgCol) {
    switch (v) {
        case AppView::DASHBOARD:
            cv.fillRect(cx - 6, cy - 6, 5, 5, col);
            cv.fillRect(cx + 1, cy - 6, 5, 5, col);
            cv.fillRect(cx - 6, cy + 1, 5, 5, col);
            cv.fillRect(cx + 1, cy + 1, 5, 5, col);
            break;
        case AppView::CALENDAR:
            cv.drawRect(cx - 6, cy - 5, 13, 11, col);
            cv.fillRect(cx - 6, cy - 5, 13, 3, col);
            cv.fillRect(cx - 3, cy + 1, 3, 3, col);
            break;
        case AppView::PANCHANG:
            // Crescent moon + star
            cv.fillCircle(cx - 1, cy, 5, col);
            cv.fillCircle(cx + 2, cy - 1, 4, bgCol);
            cv.fillCircle(cx + 4, cy - 2, 1, col);
            break;
        case AppView::WEATHER:
            cv.fillCircle(cx, cy, 4, col);
            for (int k = 0; k < 4; ++k) {
                float a = k * 45.0f * (float)M_PI / 180.0f;
                cv.drawLine(cx + (int)(cosf(a)*7), cy + (int)(sinf(a)*7),
                            cx - (int)(cosf(a)*7), cy - (int)(sinf(a)*7), col);
            }
            break;
        case AppView::NEWS:
            cv.drawRect(cx - 6, cy - 5, 13, 11, col);
            cv.drawFastHLine(cx - 4, cy - 2, 9, col);
            cv.drawFastHLine(cx - 4, cy + 1, 9, col);
            cv.drawFastHLine(cx - 4, cy + 4, 6, col);
            break;
        case AppView::DICTIONARY:
            cv.drawRect(cx - 7, cy - 5, 7, 10, col);
            cv.drawRect(cx,     cy - 5, 7, 10, col);
            break;
        case AppView::GITA:
            cv.fillTriangle(cx, cy - 6, cx - 5, cy + 4, cx + 5, cy + 4, col);
            cv.drawFastHLine(cx - 6, cy + 5, 13, col);
            break;
        case AppView::PHOTO:
            cv.drawRect(cx - 7, cy - 5, 14, 11, col);
            cv.fillTriangle(cx - 5, cy + 5, cx - 1, cy - 1, cx + 3, cy + 5, col);
            cv.fillCircle(cx + 3, cy - 2, 2, col);
            break;
        case AppView::RADIO:
            cv.fillCircle(cx - 3, cy + 3, 3, col);
            cv.drawFastVLine(cx, cy - 6, 9, col);
            cv.drawFastHLine(cx, cy - 6, 5, col);
            cv.drawFastHLine(cx, cy - 4, 5, col);
            break;
        case AppView::TRENDS:
            cv.drawFastVLine(cx - 6, cy - 5, 11, col);
            cv.drawFastHLine(cx - 6, cy + 5, 13, col);
            cv.drawLine(cx - 5, cy + 3, cx - 1, cy - 2, col);
            cv.drawLine(cx - 1, cy - 2, cx + 2, cy + 1, col);
            cv.drawLine(cx + 2, cy + 1, cx + 6, cy - 4, col);
            break;
        case AppView::DAILY_ART:
            // Greeting card / sparkle frame icon
            cv.drawRect(cx - 7, cy - 5, 14, 11, col);
            cv.drawFastVLine(cx + 1, cy - 7, 7, col);
            cv.drawFastHLine(cx - 2, cy - 4, 7, col);
            cv.fillCircle(cx - 3, cy + 1, 2, col);
            break;
        default: break;
    }
}

// ============================================================================
// Reusable Small Vector Icons (Panchangam, Weather, Setup Prompts)
// ============================================================================
void drawSunriseIcon(M5Canvas& cv, int cx, int cy, uint16_t color) {
    // Horizon line + rising half-sun + rays + tiny upward apex
    cv.fillRect(cx - 8, cy + 3, 16, 2, color);
    drawThickArc(cv, cx, cy + 3, 5, 0, -180.0f, 180.0f, color);
    cv.drawLine(cx, cy - 6, cx, cy - 4, color);
    cv.drawLine(cx - 6, cy - 2, cx - 4, cy, color);
    cv.drawLine(cx + 6, cy - 2, cx + 4, cy, color);
    cv.fillTriangle(cx - 2, cy - 4, cx + 2, cy - 4, cx, cy - 7, color);
}

void drawSunsetIcon(M5Canvas& cv, int cx, int cy, uint16_t color) {
    // Horizon line + lower crescent/setting sun + tiny downward apex
    cv.fillRect(cx - 8, cy + 3, 16, 2, color);
    drawThickArc(cv, cx, cy + 3, 5, 0, -180.0f, 180.0f, color);
    cv.fillTriangle(cx - 3, cy - 5, cx + 3, cy - 5, cx, cy - 1, color);
    cv.drawLine(cx - 6, cy - 2, cx - 4, cy, color);
    cv.drawLine(cx + 6, cy - 2, cx + 4, cy, color);
}

void drawStarIcon(M5Canvas& cv, int cx, int cy, int r, uint16_t color) {
    int ri = max(2, (r * 45) / 100);
    int px[10], py[10];
    for (int i = 0; i < 10; ++i) {
        float ang = (-90.0f + i * 36.0f) * (float)M_PI / 180.0f;
        int rr = (i % 2 == 0) ? r : ri;
        px[i] = cx + (int)roundf(cosf(ang) * rr);
        py[i] = cy + (int)roundf(sinf(ang) * rr);
    }
    for (int i = 0; i < 10; ++i) {
        int j = (i + 1) % 10;
        cv.fillTriangle(cx, cy, px[i], py[i], px[j], py[j], color);
    }
}

void drawDualRingsIcon(M5Canvas& cv, int cx, int cy, uint16_t col1, uint16_t col2) {
    cv.drawCircle(cx - 4, cy, 5, col1);
    cv.drawCircle(cx - 4, cy, 4, col1);
    cv.drawCircle(cx + 4, cy, 5, col2);
    cv.drawCircle(cx + 4, cy, 4, col2);
}

void drawBalanceTileIcon(M5Canvas& cv, int cx, int cy, uint16_t color) {
    cv.fillRoundRect(cx - 7, cy - 6, 14, 12, 2, S6_YELLOW);
    cv.drawRoundRect(cx - 7, cy - 6, 14, 12, 2, color);
    cv.fillRect(cx - 1, cy - 6, 2, 12, color);
}

void drawGearIcon(M5Canvas& cv, int cx, int cy, uint16_t color, uint16_t bgCol) {
    cv.fillCircle(cx, cy, 5, color);
    for (int i = 0; i < 8; ++i) {
        float a = i * 0.785398f;
        cv.fillCircle(cx + (int)roundf(6.5f * cosf(a)), cy + (int)roundf(6.5f * sinf(a)), 2, color);
    }
    cv.fillCircle(cx, cy, 2, bgCol);
}

void drawArrowIcon(M5Canvas& cv, int cx, int cy, uint8_t dir, uint16_t color) {
    switch (dir) {
        case 0: // up
            cv.fillTriangle(cx, cy - 4, cx - 4, cy + 3, cx + 4, cy + 3, color);
            break;
        case 1: // down
            cv.fillTriangle(cx, cy + 4, cx - 4, cy - 3, cx + 4, cy - 3, color);
            break;
        case 2: // right
            cv.fillRect(cx - 5, cy - 1, 6, 2, color);
            cv.fillTriangle(cx, cy - 4, cx, cy + 4, cx + 5, cy, color);
            break;
        case 3: // left
            cv.fillRect(cx - 1, cy - 1, 6, 2, color);
            cv.fillTriangle(cx, cy - 4, cx, cy + 4, cx - 5, cy, color);
            break;
    }
}

// ---------------------------------------------------------------------------
// Hardware-accurate edge button indicators for M5PaperColor C151 (rotation 3):
//   Top edge:   Btn B (G9, x=458) = Prev/Vol-, Btn A (G10, x=544) = Next/Vol+
//   Right edge: Btn C (G1, y=194) = Context Action / Hold Gear for Setup Portal
//   Bottom edge: completely flat & button-free (hosts 9-app icon dock only).
// ---------------------------------------------------------------------------
static const int TOP_BTN_X[2] = {458, 544}; // B (left/prev), A (right/next)

static void iconRefresh(M5Canvas& cv, int cx, int cy, uint16_t c) {
    GfxWidgets::drawThickArc(cv, cx, cy, 7, 5, -60, 280, c);
    cv.fillTriangle(cx + 2, cy - 10, cx + 2, cy - 2, cx + 8, cy - 6, c);
}
static void iconChevron(M5Canvas& cv, int cx, int cy, bool right, uint16_t c) {
    int d = right ? 1 : -1;
    cv.fillTriangle(cx - 5 * d, cy - 7, cx - 5 * d, cy + 7, cx + 5 * d, cy, c);
}
static void iconSkip(M5Canvas& cv, int cx, int cy, uint16_t c) {
    cv.fillTriangle(cx - 6, cy - 6, cx - 6, cy + 6, cx + 3, cy, c);
    cv.fillRect(cx + 4, cy - 6, 3, 13, c);
}
static void iconPlay(M5Canvas& cv, int cx, int cy, uint16_t c) {
    cv.fillTriangle(cx - 4, cy - 7, cx - 4, cy + 7, cx + 7, cy, c);
}
static void iconStop(M5Canvas& cv, int cx, int cy, uint16_t c) {
    cv.fillRect(cx - 6, cy - 6, 12, 12, c);
}
static void iconSunMini(M5Canvas& cv, int cx, int cy, uint16_t c) {
    cv.fillCircle(cx, cy, 4, c);
    for (int i = 0; i < 8; ++i) {
        float a = i * 0.785398f;
        cv.drawLine(cx + (int)roundf(6.5f * cosf(a)), cy + (int)roundf(6.5f * sinf(a)),
                    cx + (int)roundf(9.0f * cosf(a)), cy + (int)roundf(9.0f * sinf(a)), c);
    }
}
static void iconBluetooth(M5Canvas& cv, int cx, int cy, uint16_t c) {
    for (int t = 0; t < 2; ++t) {
        cv.drawLine(cx + t, cy - 8, cx + t, cy + 8, c);
        cv.drawLine(cx - 5, cy - 4 + t, cx + 5, cy + 4 + t, c);
        cv.drawLine(cx - 5, cy + 4 + t, cx + 5, cy - 4 + t, c);
        cv.drawLine(cx, cy - 8 + t, cx + 5, cy - 4 + t, c);
        cv.drawLine(cx, cy + 8 + t, cx + 5, cy + 4 + t, c);
    }
}
static void iconSpeaker(M5Canvas& cv, int cx, int cy, bool plus, uint16_t c) {
    cv.fillRect(cx - 9, cy - 3, 5, 6, c);
    cv.fillTriangle(cx - 4, cy - 3, cx - 4, cy + 3, cx + 1, cy + 6, c);
    cv.fillTriangle(cx - 4, cy - 3, cx + 1, cy - 6, cx + 1, cy + 6, c);
    cv.drawFastHLine(cx + 3, cy, 6, c);
    cv.drawFastHLine(cx + 3, cy + 1, 6, c);
    if (plus) {
        cv.drawFastVLine(cx + 5, cy - 2, 6, c);
        cv.drawFastVLine(cx + 6, cy - 2, 6, c);
    }
}

void drawTopButtonHints(M5Canvas& cv, bool volMode) {
    // Cohesive flush top-bezel notches aligned straight under G9 (458) & G10 (544).
    // Flat at y=0 (extending down from the top bezel), rounded bottom corners at y=30.
    for (int i = 0; i < 2; ++i) {
        int cx = TOP_BTN_X[i];
        bool isRight = (i == 1);
        cv.fillRoundRect(cx - 17, -8, 34, 38, 8, S6_WHITE);
        if (volMode) {
            iconSpeaker(cv, cx, 15, isRight, S6_BLACK);
        } else {
            iconChevron(cv, cx, 15, isRight, S6_BLUE);
        }
    }
}

void drawRightButtonHint(M5Canvas& cv, const char* hint) {
    auto has = [&](const char* k) { return hint && strstr(hint, k) != nullptr; };

    // Sleek 22x64 black phone-style side notch merged flush into the right bezel (x=578..600, y=162..226),
    // centered on physical Button C (G1, y=194). A 2px white cutout halo keeps any full-width border crisp.
    cv.fillRoundRect(576, 160, 36, 68, 13, S6_WHITE);
    cv.fillRoundRect(578, 162, 34, 64, 11, S6_BLACK);

    const int cx = 589;
    const int uy = 179;
    if (has("Stop"))          iconStop(cv, cx, uy, S6_YELLOW);
    else if (has("Play"))     iconPlay(cv, cx, uy, S6_YELLOW);
    else if (has("Tomorrow")) {
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_YELLOW);
        cv.drawString("+1", cx, uy);
    }
    else if (has("Today"))    iconSunMini(cv, cx, uy, S6_YELLOW);
    else if (has("BLE"))      iconBluetooth(cv, cx, uy, S6_YELLOW);
    else if (has("Next"))     iconSkip(cv, cx, uy, S6_YELLOW);
    else                      iconRefresh(cv, cx, uy, S6_YELLOW);

    // Subtle divider + white hold-for-setup gear in lower half of notch
    cv.drawFastHLine(582, 195, 14, S6_BLUE);
    drawGearIcon(cv, cx, 211, S6_WHITE, S6_BLACK);
}

static bool s_dailyArtEnabled = true;

void setDailyArtEnabled(bool enabled) {
    s_dailyArtEnabled = enabled;
}

void drawAppDock(M5Canvas& cv, AppView active, const char* actionHint) {
    // Full-width bottom dock with active app icons dead-center across 600px
    const int yTop = SCREEN_H - 34;
    cv.drawFastHLine(12, yTop, SCREEN_W - 24, S6_BLACK);

    const int count = s_dailyArtEnabled ? (int)AppView::COUNT : (int)AppView::DAILY_ART;
    const int spacing = 38;
    const int startX = (SCREEN_W - (count - 1) * spacing) / 2;
    const int iconY  = yTop + 17;

    for (int i = 0; i < count; ++i) {
        int ix = startX + i * spacing;
        bool isAct = (i == (int)active);
        if (isAct) {
            cv.fillRoundRect(ix - 14, iconY - 11, 28, 22, 6, S6_BLUE);
            drawMiniAppIcon(cv, static_cast<AppView>(i), ix, iconY, S6_WHITE, S6_BLUE);
        } else {
            drawMiniAppIcon(cv, static_cast<AppView>(i), ix, iconY, S6_BLACK, S6_WHITE);
        }
    }

    drawRightButtonHint(cv, actionHint ? actionHint : "");
}

// ============================================================================
// 1-bit Monochrome Bitmap Blitter (for HarfBuzz-Shaped Devanagari Gita Verses)
// ============================================================================
void drawMonoBitmap(M5Canvas& cv, int x, int y, uint16_t w, uint16_t h,
                    const uint8_t* bitmap, uint16_t fgColor) {
    if (!bitmap || w == 0 || h == 0) return;
    int stride = (w + 7) / 8;
    for (int row = 0; row < h; ++row) {
        const uint8_t* line = bitmap + row * stride;
        for (int col = 0; col < w; ++col) {
            if (line[col >> 3] & (0x80 >> (col & 7))) {
                cv.drawPixel(x + col, y + row, fgColor);
            }
        }
    }
}

// ============================================================================
// QR Code Renderer (for Secure Self-Service Wi-Fi AP & Config URL)
// ============================================================================
void drawQrCode(M5Canvas& cv, int x, int y, int boxSize, const char* payload) {
    if (!payload || strlen(payload) == 0) return;
    QRCode qrcode;
    uint8_t version = (strlen(payload) > 48) ? 5 : 3;
    uint8_t* qrBytes = (uint8_t*)malloc(qrcode_getBufferSize(version));
    if (!qrBytes) return;

    qrcode_initText(&qrcode, qrBytes, version, ECC_LOW, payload);
    int quiet = 2;
    int totalModules = qrcode.size + quiet * 2;
    int scale = max(2, boxSize / totalModules);
    int actualSize = totalModules * scale;
    int ox = x + (boxSize - actualSize) / 2;
    int oy = y + (boxSize - actualSize) / 2;

    cv.fillRect(x, y, boxSize, boxSize, S6_WHITE);
    cv.drawRect(x, y, boxSize, boxSize, S6_BLACK);

    for (uint8_t r = 0; r < qrcode.size; ++r) {
        for (uint8_t c = 0; c < qrcode.size; ++c) {
            if (qrcode_getModule(&qrcode, c, r)) {
                cv.fillRect(ox + (c + quiet) * scale, oy + (r + quiet) * scale, scale, scale, S6_BLACK);
            }
        }
    }
    free(qrBytes);
}

// ============================================================================
// Word-Wrapped Text Helper
// ============================================================================
// Greedy word wrap into lines for the font currently set on `cv`.
static int wrapLines(M5Canvas& cv, const String& text, int maxW, String* out, int cap) {
    int n = 0;
    String word, line;
    const int len = text.length();
    for (int i = 0; i <= len; ++i) {
        char ch = (i < len) ? text[i] : ' ';
        bool brk = (ch == ' ' || ch == '\n' || ch == '\t');
        if (!brk) { word += ch; continue; }
        if (word.length() > 0) {
            String trial = line.length() > 0 ? (line + " " + word) : word;
            if (cv.textWidth(trial) <= maxW || line.length() == 0) line = trial;
            else { if (n < cap) out[n] = line; n++; line = word; }
            word = "";
        }
        if (ch == '\n' && line.length() > 0) { if (n < cap) out[n] = line; n++; line = ""; }
    }
    if (line.length() > 0) { if (n < cap) out[n] = line; n++; }
    return n;
}

// Picks the largest bold font that fits (maxW, maxH) on a single line;
// trims with "..." only if even the smallest font exceeds maxW.
void drawFittedString(M5Canvas& cv, int x, int y, int maxW, int maxH,
                      const String& text, uint16_t color, textdatum_t datum) {
    static const lgfx::IFont* const FONTS[6] = {
        &FreeSansBoldDe24pt,
        &FreeSansBoldDe18pt,
        &FreeSansBoldDe16pt,
        &FreeSansBoldDe14pt,
        &FreeSansBoldDe12pt,
        &FreeSansBoldDe9pt
    };
    String s = text;
    s.trim();
    for (int fi = 0; fi < 6; ++fi) {
        cv.setFont(FONTS[fi]);
        if (cv.fontHeight() <= maxH && cv.textWidth(s) <= maxW) {
            cv.setTextDatum(datum);
            cv.setTextColor(color);
            cv.drawString(s, x, y);
            return;
        }
    }
    cv.setFont(FONTS[5]);
    while (s.length() > 3 && cv.textWidth(s + "...") > maxW) {
        s.remove(s.length() - 1);
        s.trim();
    }
    if (s != text && s.length() > 0 && cv.textWidth(s) > maxW) {
        s += "...";
    } else if (s.length() < text.length()) {
        s += "...";
    }
    cv.setTextDatum(datum);
    cv.setTextColor(color);
    cv.drawString(s, x, y);
}

void drawFittedInRect(M5Canvas& cv, const Rect& r, const String& text,
                      uint16_t color, textdatum_t datum) {
    if (r.w <= 2 || r.h <= 2) return;
    int ax = r.cx();
    int ay = r.cy();
    if (datum == middle_left || datum == top_left || datum == bottom_left) ax = r.x;
    else if (datum == middle_right || datum == top_right || datum == bottom_right) ax = r.right();
    if (datum == top_left || datum == top_center || datum == top_right) ay = r.y;
    else if (datum == bottom_left || datum == bottom_center || datum == bottom_right) ay = r.bottom();
    drawFittedString(cv, ax, ay, r.w, r.h, text, color, datum);
}

int drawWrappedInRect(M5Canvas& cv, const Rect& r, const String& text, uint16_t color) {
    if (r.w <= 4 || r.h <= 4) return r.y;
    return drawWrappedText(cv, r.x, r.y, r.w, 1, r.h, text, color);
}

// Never cuts text mid-sentence: picks the largest bold font that fits the box
// (maxLines * lineHeight tall); if the text is still too long it is shortened
// to the last complete clause/sentence that fits (word-boundary "..." as last resort).
int drawWrappedText(M5Canvas& cv, int x, int y, int maxW, int maxLines,
                    int lineHeight, const String& text, uint16_t color) {
    static const lgfx::IFont* const FONTS[6] = {
        &FreeSansBoldDe24pt,
        &FreeSansBoldDe18pt,
        &FreeSansBoldDe16pt,
        &FreeSansBoldDe14pt,
        &FreeSansBoldDe12pt,
        &FreeSansBoldDe9pt
    };
    const int boxH = maxLines * lineHeight;
    String lines[12];
    String core = text;      // text without trailing ellipsis
    core.trim();
    bool ell = false;        // true once we had to cut inside a clause
    String work = core;

    for (int attempt = 0; attempt < 80; ++attempt) {
        for (int fi = 0; fi < 6; ++fi) {
            cv.setFont(FONTS[fi]);
            const int fh = cv.fontHeight() + 2;
            const int fit = boxH / fh;
            if (fit < 1) continue;
            int n = wrapLines(cv, work, maxW, lines, 12);
            if (n <= fit && n <= 12) {
                bool allFitW = true;
                for (int i = 0; i < n; ++i) {
                    if (cv.textWidth(lines[i]) > maxW) { allFitW = false; break; }
                }
                if (!allFitW) continue;
                cv.setTextColor(color);
                cv.setTextDatum(top_left);
                int cy = y;
                for (int i = 0; i < n; i++) { cv.drawString(lines[i], x, cy); cy += fh; }
                return cy;
            }
        }
        // Shorten: prefer last sentence/clause boundary, else drop the last word
        int cut = -1;
        if (!ell) {
            for (int i = core.length() - 2; i > 8; --i) {
                char c = core[i];
                if (c == '.' || c == ';' || c == ':' || c == ',') { cut = i; break; }
            }
        }
        if (cut >= 0) {
            core = core.substring(0, cut + 1);
            core.trim();
            char last = core[core.length() - 1];
            if (last == ',' || last == ';' || last == ':') core.remove(core.length() - 1);
            work = core;
            if (!core.endsWith(".")) work += "...";
        } else {
            ell = true;
            int sp = core.lastIndexOf(' ');
            if (sp < 8) break;
            core = core.substring(0, sp);
            core.trim();
            work = core + "...";
        }
    }
    cv.setFont(FONTS[1]);
    cv.setTextColor(color);
    cv.setTextDatum(top_left);
    cv.drawString(work, x, y);
    return y + lineHeight;
}

} // namespace GfxWidgets
