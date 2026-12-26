#include "ui_renderer.h"
#include "fonts_de.h"
#include "gfx_widgets.h"
#include "panchang.h"
#include "panchang_dev.h"

#include <math.h>

static const char* const WEEKDAYS_SHORT[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
static const char* const MONTHS_SHORT[12]  = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                              "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
static const char* const MONTHS_FULL[12]   = {"JANUARY", "FEBRUARY", "MARCH", "APRIL",
                                              "MAY", "JUNE", "JULY", "AUGUST",
                                              "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"};

static uint32_t computeHourSeed(const struct tm& t) {
    // Deterministic hourly index so German Word & Gita Verse rotate once per hour
    uint32_t year = (uint32_t)(t.tm_year + 1900);
    return year * 8784UL + (uint32_t)t.tm_yday * 24UL + (uint32_t)t.tm_hour;
}

static void formatTimeStr(const struct tm& t, bool use24h, char* buf, size_t sz, char* ampmBuf = nullptr) {
    int h = t.tm_hour;
    if (!use24h) {
        if (ampmBuf) strcpy(ampmBuf, h >= 12 ? "PM" : "AM");
        h = h % 12;
        if (h == 0) h = 12;
    } else if (ampmBuf) {
        ampmBuf[0] = '\0';
    }
    // Hourly display shows crisp HH:00 (or exact HH:MM if manually refreshed mid-hour)
    snprintf(buf, sz, "%02d:%02d", h, t.tm_min);
}

// ============================================================================
// Master Dispatch
// ============================================================================
void UiRenderer::renderCurrentScreen(M5Canvas& cv, const DeviceConfig& cfg,
                                     const RuntimeState& state, const struct tm& nowTm,
                                     const WeatherCache& weather, const NewsCache& news,
                                     ContentStore& store) {
    cv.fillSprite(S6_WHITE);

    if (state.overlay == OverlayMode::CONFIG_PORTAL) {
        renderConfigPortalOverlay(cv, state);
        return;
    }
    if (state.overlay == OverlayMode::BLE_PHOTO_RX) {
        renderBlePhotoOverlay(cv, state);
        return;
    }

    GfxWidgets::setDailyArtEnabled(true);
    switch (state.current_view) {
        case AppView::DASHBOARD:  renderDashboard(cv, cfg, state, nowTm, weather, news, store); break;
        case AppView::CALENDAR:   renderCalendar(cv, cfg, state, nowTm); break;
        case AppView::PANCHANG:   renderPanchang(cv, cfg, state, nowTm); break;
        case AppView::WEATHER:    renderWeather(cv, cfg, state, nowTm, weather); break;
        case AppView::NEWS:       renderNews(cv, cfg, state, nowTm, news); break;
        case AppView::DICTIONARY: renderDictionary(cv, cfg, state, nowTm, store); break;
        case AppView::GITA:       renderGita(cv, cfg, state, nowTm, store); break;
        case AppView::PHOTO:      renderPhoto(cv, cfg, state, nowTm, store); break;
        case AppView::RADIO:      renderRadio(cv, cfg, state, nowTm); break;
        case AppView::TRENDS:     renderTrends(cv, cfg, state, nowTm, store); break;
        case AppView::DAILY_ART:  renderDailyArt(cv, cfg, state, nowTm, store); break;
        default:                  renderDashboard(cv, cfg, state, nowTm, weather, news, store); break;
    }
}

// ============================================================================
// Top Status Bar (Visual icons: Date | Onboard SHT40 Indoor | Wi-Fi | Battery)
// ============================================================================
void UiRenderer::drawTopStatusBar(M5Canvas& cv, const DeviceConfig& cfg,
                                  const RuntimeState& state, const struct tm& nowTm) {
    cv.fillRect(0, 0, SCREEN_W, 36, S6_BLACK);
    cv.drawFastHLine(0, 36, SCREEN_W, S6_BLUE);
    cv.drawFastHLine(0, 37, SCREEN_W, S6_BLUE);

    PanchangInfo p = Panchang::compute(nowTm, cfg.cities[cfg.active_city_1 < cfg.city_count ? cfg.active_city_1 : 0], 0);

    using GfxWidgets::Rect;
    // Fixed-size regions across 600x36 bar, 2px horizontal gaps, full height (y=0..35, h=36, cy=18)
    const Rect moonR     = {  2, 0,  24, 36};
    const Rect dateR     = { 28, 0, 152, 36};
    const Rect panchangR = {182, 0, 147, 36};

    // Composite Temperature region (Thermometer icon + text)
    const Rect tempIconR = {331, 0,  14, 36};
    const Rect tempTextR = {347, 0,  34, 36};
    // Composite Humidity region (Droplet icon + text)
    const Rect humIconR  = {383, 0,  14, 36};
    const Rect humTextR  = {399, 0,  40, 36};

    // Hardware scroll buttons at x=441..475 (Btn B @ 458) and x=527..561 (Btn A @ 544)
    const Rect batR      = {477, 0,  48, 36};
    const Rect wifiR     = {563, 0,  35, 36};

    // 1. Moon phase
    GfxWidgets::drawMoonPhase(cv, moonR.cx(), moonR.cy(), 10, p.moon_phase, true);

    // 2. Date (auto-fitted vertically & horizontally inside dateR)
    char dateBuf[24];
    snprintf(dateBuf, sizeof(dateBuf), "%s %02d %s",
             WEEKDAYS_SHORT[constrain(nowTm.tm_wday, 0, 6)], nowTm.tm_mday,
             MONTHS_SHORT[constrain(nowTm.tm_mon, 0, 11)]);
    GfxWidgets::drawFittedInRect(cv, dateR, String(dateBuf), S6_WHITE, middle_center);

    // 3. Devanagari Panchangam
    PanchangDev::drawHeaderFitted(cv, panchangR.x, panchangR.cy(), panchangR.w, panchangR.h, p, S6_YELLOW);

    // 5. Composite Temperature (Thermometer icon + auto-fitted text) & Humidity (Droplet icon + auto-fitted text)
    if (state.sht.valid) {
        GfxWidgets::drawThermometerIcon(cv, tempIconR.cx() - 6, tempIconR.cy() - 8, S6_YELLOW);
        char tBuf[12];
        snprintf(tBuf, sizeof(tBuf), "%.0f\xC2\xB0", state.sht.temp_c);
        GfxWidgets::drawFittedInRect(cv, tempTextR, String(tBuf), S6_WHITE, middle_center);

        GfxWidgets::drawDropletIcon(cv, humIconR.cx() - 6, humIconR.cy() - 8, S6_BLUE);
        char hBuf[12];
        snprintf(hBuf, sizeof(hBuf), "%.0f%%", state.sht.humidity);
        GfxWidgets::drawFittedInRect(cv, humTextR, String(hBuf), S6_WHITE, middle_center);
    }

    // 6. Battery
    int batW = state.usb_powered ? 37 : 29;
    GfxWidgets::drawBatteryIcon(cv, batR.cx() - batW / 2, batR.cy() - 7,
                                state.battery_pct >= 0 ? state.battery_pct : 50,
                                state.usb_powered);

    // 7. Top scroll button notches (not vertically aligned to bar)
    bool volMode = (state.current_view == AppView::RADIO && state.radio_playing);
    GfxWidgets::drawTopButtonHints(cv, volMode);

    // 8. Wi-Fi
    GfxWidgets::drawWifiIcon(cv, wifiR.cx() - 12, wifiR.cy() - 11,
                             state.wifi_connected || (state.wifi_configured && state.last_sync_ok),
                             state.wifi_configured);
}

// ============================================================================
// 1. DEFAULT SCREEN: "Desk Command Dashboard" (Graphics-first, low-text)
// ============================================================================
void UiRenderer::renderDashboard(M5Canvas& cv, const DeviceConfig& cfg,
                                 const RuntimeState& state, const struct tm& nowTm,
                                 const WeatherCache& weather, const NewsCache& news,
                                 ContentStore& store) {
    drawTopStatusBar(cv, cfg, state, nowTm);

    const int year = nowTm.tm_year + 1900;
    const int mon  = nowTm.tm_mon + 1;
    const int day  = nowTm.tm_mday;
    const int doy  = GfxWidgets::dayOfYear(year, mon, day);
    const int diy  = GfxWidgets::daysInYear(year);
    const int dim  = GfxWidgets::daysInMonth(year, mon);
    const int rem  = diy - doy;

    const float yearPct  = (float)doy * 100.0f / (float)diy;
    const float monthPct = ((float)(mon - 1) + (float)day / (float)dim) * 100.0f / 12.0f;
    const float dayPct   = (float)day * 100.0f / (float)dim;

    // Vertical divider between Left (Clock + Concentric Rings) and Right (Weather + Word + Gita)
    cv.drawFastVLine(246, 44, SCREEN_H - 82, S6_BLACK);

    // ---------------- LEFT COLUMN: ANALOG+DIGITAL CLOCK + MINI CALENDAR + 3 PROGRESS BARS ----------------
    // Row 1 (y=44..108): Analog clock (left) + Digital clock (right), vertically aligned on cy=76
    GfxWidgets::drawAnalogClock(cv, 46, 76, 30, nowTm.tm_hour, nowTm.tm_min);
    {
        char hm[12], ap[4];
        formatTimeStr(nowTm, cfg.use_24h, hm, sizeof(hm), ap);
        if (ap[0]) {
            cv.setFont(&fonts::FreeSansBold9pt7b);
            int apW = (int)cv.textWidth(ap);
            cv.setTextDatum(middle_right);
            cv.setTextColor(S6_BLUE);
            cv.drawString(ap, 236, 83);

            int availW = 236 - apW - 6 - 82;
            cv.setFont(&fonts::FreeSansBold24pt7b);
            if ((int)cv.textWidth(hm) > availW) {
                cv.setFont(&fonts::FreeSansBold18pt7b);
            }
            cv.setTextDatum(middle_right);
            cv.setTextColor(S6_BLACK);
            cv.drawString(hm, 236 - apW - 6, 78);
        } else {
            cv.setFont(&fonts::FreeSansBold24pt7b);
            cv.setTextDatum(middle_right);
            cv.setTextColor(S6_BLACK);
            cv.drawString(hm, 234, 78);
        }
    }

    // Thin black divider (equal 7px spacing above & below: clock@108 -> line@115 -> cal@122)
    cv.drawFastHLine(20, 115, 206, S6_BLACK);

    // Row 2 (y=122..262): Current Month Mini Calendar (dynamically spaced rows + taller month header)
    {
        const int calX = 12;
        const int calY = 122;
        const int calW = 222;
        char mHdr[20];
        snprintf(mHdr, sizeof(mHdr), "%s %04d", MONTHS_SHORT[constrain(nowTm.tm_mon, 0, 11)], year);
        cv.fillRoundRect(calX, calY, calW, 22, 4, S6_BLUE);
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_WHITE);
        cv.drawString(mHdr, calX + calW / 2, calY + 11);

        static const char* WDAYS1[7] = {"S", "M", "T", "W", "T", "F", "S"};
        const int colW = 31;
        const int startX = calX + 3;
        const int wdY = calY + 36;
        for (int c = 0; c < 7; ++c) {
            cv.setTextDatum(middle_center);
            cv.setTextColor(c == 0 ? S6_RED : S6_BLACK);
            cv.drawString(WDAYS1[c], startX + c * colW + colW / 2, wdY);
        }

        struct tm first = nowTm;
        first.tm_mday = 1;
        mktime(&first);
        int firstWday = constrain(first.tm_wday, 0, 6); // 0=Sun..6=Sat
        int numRows = (firstWday + dim + 6) / 7;
        int gridY = calY + 47; // 169..262 -> 93px available
        int rowH = (262 - gridY) / max(4, numRows);
        for (int d = 1; d <= dim; ++d) {
            int idx = firstWday + (d - 1);
            int r = idx / 7;
            int c = idx % 7;
            if (r >= 6) break;
            int cx = startX + c * colW + colW / 2;
            int cy = gridY + r * rowH + rowH / 2;
            if (d == day) {
                cv.fillRoundRect(cx - 12, cy - 8, 24, 16, 3, S6_RED);
                cv.setTextColor(S6_WHITE);
            } else {
                cv.setTextColor(c == 0 ? S6_RED : S6_BLACK);
            }
            char dbuf[4];
            snprintf(dbuf, sizeof(dbuf), "%d", d);
            cv.setTextDatum(middle_center);
            cv.drawString(dbuf, cx, cy);
        }
    }

    // Thin black divider (equal 7px spacing above & below: cal@262 -> line@269 -> bars@276)
    cv.drawFastHLine(20, 269, 206, S6_BLACK);

    // Row 3 (y=276..350): Three Horizontal Progress Bars (lower & closer together)
    {
        const int bx = 12;
        const int bw = 222;

        // 1. Year progress bar (Blue) with embedded done / left / % text
        const int y1 = 276, h1 = 26;
        cv.drawRect(bx, y1, bw, h1, S6_BLACK);
        int fillW = constrain((int)roundf(yearPct * (float)(bw - 2) / 100.0f), 0, bw - 2);
        if (fillW > 0) cv.fillRect(bx + 1, y1 + 1, fillW, h1 - 2, S6_BLUE);
        char ybuf[32];
        snprintf(ybuf, sizeof(ybuf), "%dd | %dd left (%d%%)", doy, rem, (int)roundf(yearPct));
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_WHITE);
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                if (dx || dy) cv.drawString(ybuf, bx + bw / 2 + dx, y1 + h1 / 2 + dy);
        cv.setTextColor(S6_BLACK);
        cv.drawString(ybuf, bx + bw / 2, y1 + h1 / 2);

        // 2. Months progress bar: 12 boxes (Green), completed full, ongoing month proportional to day/dim
        const int y2 = 306, h2 = 20;
        const int boxW2 = bw / 12; // 18px * 12 = 216px
        const int ox2 = bx + (bw - boxW2 * 12) / 2;
        for (int m = 1; m <= 12; ++m) {
            int x = ox2 + (m - 1) * boxW2;
            cv.fillRect(x + 1, y2 + 1, boxW2 - 2, h2 - 2, S6_WHITE);
            if (m < mon) {
                cv.fillRect(x + 1, y2 + 1, boxW2 - 2, h2 - 2, S6_GREEN);
            } else if (m == mon) {
                int pw = constrain((day * (boxW2 - 2)) / max(1, dim), 1, boxW2 - 2);
                cv.fillRect(x + 1, y2 + 1, pw, h2 - 2, S6_GREEN);
            }
            cv.drawRect(x, y2, boxW2, h2, S6_BLACK);
        }

        // 3. Days-in-month progress bar: dim boxes (Red), no text
        const int y3 = 330, h3 = 20;
        const int boxW3 = bw / dim; // 7px * 31 = 217px
        const int ox3 = bx + (bw - boxW3 * dim) / 2;
        for (int d = 1; d <= dim; ++d) {
            int x = ox3 + (d - 1) * boxW3;
            cv.fillRect(x + 1, y3 + 1, max(1, boxW3 - 2), h3 - 2, (d <= day) ? S6_RED : S6_WHITE);
            cv.drawRect(x, y3, boxW3, h3, S6_BLACK);
        }
    }

    // ---------------- RIGHT COLUMN TOP: FULL-WIDTH 2-CITY WEATHER (x=256..588) ----------------
    const int rx = 256;
    const int rw = 332;                // Full width to x=588 (above the side notch!)
    const int cardW = (rw - 8) / 2;    // 162px each

    for (int s = 0; s < 2; ++s) {
        int cx = rx + s * (cardW + 8);
        int cy = 44;
        int ch = 104;
        cv.drawRoundRect(cx, cy, cardW, ch, 8, S6_BLACK);
        cv.fillRoundRect(cx + 1, cy + 1, cardW - 2, 22, 7, s == 0 ? S6_BLUE : S6_GREEN);

        uint8_t cityIdx = (s == 0) ? cfg.active_city_1 : cfg.active_city_2;
        const char* cityName = (cityIdx < cfg.city_count) ? cfg.cities[cityIdx].name : "City";

        GfxWidgets::drawFittedString(cv, cx + 8, cy + 12, cardW - 16, 20, String(cityName), S6_WHITE, middle_left);

        const CityWeather& cw = weather.slot[s];
        if (cw.valid) {
            GfxWidgets::drawWeatherIcon(cv, cx + 30, cy + 56, 36, cw.wmo_code);
            GfxWidgets::drawTempString(cv, cx + 60, cy + 52, cw.temp_c, false, false,
                                       &fonts::FreeSansBold18pt7b, S6_BLACK, middle_left);

            // Compact Hi/Lo + Raindrop % (right-aligned inside card border)
            char tStr[16];
            snprintf(tStr, sizeof(tStr), "%.0f/%.0f", cw.temp_max, cw.temp_min);
            cv.setFont(&fonts::FreeSansBold9pt7b);
            cv.setTextDatum(middle_left);
            cv.setTextColor(S6_RED);
            cv.drawString(tStr, cx + 60, cy + 79);

            snprintf(tStr, sizeof(tStr), "%u%%", cw.precip_prob);
            cv.setTextDatum(middle_right);
            cv.setTextColor(S6_BLUE);
            int pW = cv.textWidth(tStr);
            cv.drawString(tStr, cx + cardW - 8, cy + 79);
            GfxWidgets::drawDropletIcon(cv, cx + cardW - 22 - pW, cy + 70, S6_BLUE);
        } else {
            // Offline / not synced yet — icon-first placeholder
            GfxWidgets::drawWeatherIcon(cv, cx + 32, cy + 58, 34, 2);
            cv.setFont(&fonts::FreeSansBold9pt7b);
            cv.setTextDatum(middle_left);
            cv.setTextColor(S6_BLACK);
            cv.drawString(state.wifi_configured ? "Offline" : "No Wi-Fi", cx + 62, cy + 54);
            GfxWidgets::drawGearIcon(cv, cx + 72, cy + 78, S6_BLUE, S6_WHITE);
            GfxWidgets::drawArrowIcon(cv, cx + 92, cy + 78, 2, S6_BLUE);
        }
    }

    // ---------------- RIGHT COLUMN MIDDLE: GERMAN WORD (notch-safe Rect) ----------------
    uint32_t hourSeed = computeHourSeed(nowTm);
    GermanWord gw;
    bool hasWord = store.loadGermanWord(hourSeed, state.dict_offset, gw);

    GfxWidgets::Rect wordBox = GfxWidgets::Rect{rx, 156, rw, 84}.notchSafe();
    cv.drawRoundRect(wordBox.x, wordBox.y, wordBox.w, wordBox.h, 8, S6_BLACK);
    GfxWidgets::Rect wordInner = wordBox.inset(8, 8);
    if (hasWord) {
        GfxWidgets::Rect topRow = wordInner.takeTop(30, 4);
        const char* badge = gw.article[0] ? gw.article : gw.pos;
        int bw = GfxWidgets::drawArticleBadge(cv, topRow.x, topRow.y, badge);
        topRow.takeLeft(bw, 8);
        GfxWidgets::drawFittedInRect(cv, topRow, String(gw.word), S6_BLACK, middle_left);
        GfxWidgets::drawWrappedInRect(cv, wordInner, String(gw.english), S6_BLUE);
    } else {
        GfxWidgets::drawFittedInRect(cv, wordInner, "Dictionary missing (uploadfs)", S6_RED, middle_center);
    }

    // ---------------- RIGHT COLUMN BOTTOM: FULL-WIDTH SANSKRIT GITA / PANCHANG / NEWS ----------------
    const int gy = 248;
    const int gh = 112;
    cv.drawRoundRect(rx, gy, rw, gh, 8, S6_RED);

    if (cfg.dash_footer == DashboardFooterMode::NEWS_HEADLINE && news.count > 0) {
        cv.fillRoundRect(rx + 8, gy + 8, 56, 20, 4, S6_RED);
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_WHITE);
        cv.drawString(news.items[0].region, rx + 36, gy + 18);

        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_BLUE);
        cv.drawString(news.items[0].source, rx + 72, gy + 18);

        cv.setFont(&fonts::FreeSansBold9pt7b);
        GfxWidgets::drawWrappedText(cv, rx + 10, gy + 36, rw - 20, 3, 22, String(news.items[0].title), S6_BLACK);
    } else if (cfg.dash_footer == DashboardFooterMode::PANCHANG_SUMMARY) {
        PanchangInfo pi = Panchang::compute(nowTm, cfg.cities[cfg.active_city_1 < cfg.city_count ? cfg.active_city_1 : 0], 0);
        using namespace PanchangDev;
        GfxWidgets::drawStarIcon(cv, rx + 20, gy + 22, 7, S6_RED);
        drawId(cv, rx + 34, gy + 8, DEV_LABEL + 2, false, S6_RED);
        drawIdFitted(cv, rx + 96, gy + 22, rw - 104, 34, DEV_NAK + pi.nak_idx, S6_BLACK);

        GfxWidgets::drawDualRingsIcon(cv, rx + 20, gy + 54, S6_GREEN, S6_BLUE);
        drawId(cv, rx + 34, gy + 40, DEV_LABEL + 3, false, S6_GREEN);
        drawIdFitted(cv, rx + 96, gy + 54, rw - 104, 34, DEV_YOGA + pi.yoga_idx, S6_BLACK);

        GfxWidgets::drawSunriseIcon(cv, rx + 22, gy + 88, S6_RED);
        GfxWidgets::drawSunsetIcon(cv, rx + 184, gy + 88, S6_BLUE);
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_BLACK);
        cv.drawString(pi.sunrise_str, rx + 38, gy + 89);
        cv.drawString(pi.sunset_str, rx + 200, gy + 89);
    } else {
        GitaVerse gv;
        if (store.loadGitaVerse(hourSeed, state.gita_offset, gv)) {
            // Full-height 2-line Sanskrit verse centered across full 332x112 card (no top red BG badge)
            const int areaY = gy + 4;
            const int areaH = gh - 8; // 104px
            int bx = rx + (rw - (int)gv.mini_w) / 2;
            int by = areaY + (areaH - (int)gv.mini_h) / 2;
            GfxWidgets::drawMonoBitmap(cv, max(rx + 6, bx), max(areaY, by),
                                       gv.mini_w, gv.mini_h, gv.mini_bitmap, S6_BLACK);
            gv.clear();
        } else {
            GfxWidgets::drawFittedString(cv, rx + rw / 2, gy + gh / 2, rw - 20, 26,
                                         "Gita pack missing (uploadfs)", S6_RED, middle_center);
        }
    }

    GfxWidgets::drawAppDock(cv, AppView::DASHBOARD, "Sync");
}

// ============================================================================
// 2. CALENDAR & YEAR PROGRESS VIEW
// ============================================================================
void UiRenderer::renderCalendar(M5Canvas& cv, const DeviceConfig& cfg,
                                const RuntimeState& state, const struct tm& nowTm) {
    drawTopStatusBar(cv, cfg, state, nowTm);

    const int year = nowTm.tm_year + 1900;
    const int mon  = nowTm.tm_mon + 1;
    const int day  = nowTm.tm_mday;
    const int doy  = GfxWidgets::dayOfYear(year, mon, day);
    const int diy  = GfxWidgets::daysInYear(year);
    const int dim  = GfxWidgets::daysInMonth(year, mon);
    const int rem  = diy - doy;

    const float yearPct  = (float)doy * 100.0f / (float)diy;
    const float monthPct = ((float)(mon - 1) + (float)day / (float)dim) * 100.0f / 12.0f;
    const float dayPct   = (float)day * 100.0f / (float)dim;

    // Left: Crisp Monthly Calendar Grid aligned to standard CONTENT_RECT (14..586, 44..358)
    char hdr[32];
    snprintf(hdr, sizeof(hdr), "%s  %04d", MONTHS_FULL[constrain(mon - 1, 0, 11)], year);
    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextDatum(top_left);
    cv.setTextColor(S6_BLUE);
    cv.drawString(hdr, 14, 44);

    static const char* const colNames[7] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
    const int gx = 14;
    const int gy = 80;
    const int cellW = 46;
    const int cellH = 38;

    for (int c = 0; c < 7; ++c) {
        cv.fillRect(gx + c * cellW, gy, cellW - 2, 24, (c == 0 || c == 6) ? S6_RED : S6_BLACK);
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_WHITE);
        cv.drawString(colNames[c], gx + c * cellW + cellW / 2 - 1, gy + 12);
    }

    // Determine weekday of the 1st of month (Sunday=0 .. Saturday=6)
    struct tm first = nowTm;
    first.tm_mday = 1;
    mktime(&first);
    int startCol = constrain(first.tm_wday, 0, 6);

    int curCol = startCol;
    int curRow = 0;
    for (int d = 1; d <= dim; ++d) {
        int x = gx + curCol * cellW;
        int y = gy + 28 + curRow * cellH;
        bool isToday = (d == day);
        bool isWeekend = (curCol == 0 || curCol == 6);

        if (isToday) {
            cv.fillRoundRect(x + 2, y + 2, cellW - 6, cellH - 6, 6, S6_YELLOW);
            cv.drawRoundRect(x + 2, y + 2, cellW - 6, cellH - 6, 6, S6_BLACK);
            cv.drawRoundRect(x + 3, y + 3, cellW - 8, cellH - 8, 5, S6_BLACK);
        } else {
            cv.drawRect(x + 1, y + 1, cellW - 4, cellH - 4, S6_BLACK);
        }

        char dbuf[4];
        snprintf(dbuf, sizeof(dbuf), "%d", d);
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(isToday ? S6_BLACK : (isWeekend ? S6_RED : S6_BLACK));
        cv.drawString(dbuf, x + cellW / 2 - 1, y + cellH / 2);

        curCol++;
        if (curCol >= 7) { curCol = 0; curRow++; }
    }

    // Right: Concentric rings naturally clear of notch + full-width bottom bars (x=356..588)
    const int ringCx = 466;
    const int ringCy = 152;
    GfxWidgets::drawConcentricYearRings(cv, ringCx, ringCy, 94, yearPct, monthPct, dayPct, doy, diy);

    const int bx = 356;
    const int bw = 232; // 356..588 (below notch!)
    char statBuf[40];

    cv.drawRoundRect(bx, 264, bw, 34, 6, S6_BLACK);
    int fillW = (int)((bw - 4) * yearPct / 100.0f);
    cv.fillRoundRect(bx + 2, 266, max(4, fillW), 30, 5, S6_BLUE);
    snprintf(statBuf, sizeof(statBuf), "Day %d   |   %d left", doy, rem);
    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(middle_center);
    cv.setTextColor(fillW > bw / 2 ? S6_WHITE : S6_BLACK);
    cv.drawString(statBuf, bx + bw / 2, 281);

    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(middle_left);
    cv.fillCircle(bx + 8, 316, 5, S6_BLUE);
    snprintf(statBuf, sizeof(statBuf), "%.0f%%", yearPct);
    cv.setTextColor(S6_BLUE);
    cv.drawString(statBuf, bx + 18, 316);

    cv.fillCircle(bx + 82, 316, 5, S6_GREEN);
    snprintf(statBuf, sizeof(statBuf), "%d/12", mon);
    cv.setTextColor(S6_GREEN);
    cv.drawString(statBuf, bx + 92, 316);

    cv.fillCircle(bx + 162, 316, 5, S6_RED);
    snprintf(statBuf, sizeof(statBuf), "%d/%d", day, dim);
    cv.setTextColor(S6_RED);
    cv.drawString(statBuf, bx + 172, 316);

    int weekNum = (doy - 1) / 7 + 1;
    snprintf(statBuf, sizeof(statBuf), "W%02d", weekNum);
    cv.fillRoundRect(bx + 78, 332, 76, 22, 5, S6_YELLOW);
    cv.drawRoundRect(bx + 78, 332, 76, 22, 5, S6_BLACK);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_BLACK);
    cv.drawString(statBuf, bx + 116, 343);

    GfxWidgets::drawAppDock(cv, AppView::CALENDAR, "Refresh");
}

// ============================================================================
// 3. WEATHER DETAIL (2 Full-Width Cities Side-by-Side + Onboard SHT40 Desk Bar)
// ============================================================================
void UiRenderer::renderWeather(M5Canvas& cv, const DeviceConfig& cfg,
                               const RuntimeState& state, const struct tm& nowTm,
                               const WeatherCache& weather) {
    drawTopStatusBar(cv, cfg, state, nowTm);

    const int cardW = 282; // 14..296 and 304..586 (full width; notch cleanly cuts into Card 2 right padding)
    const int cardH = 248;
    static const char* const slotHours[4] = {"06h", "12h", "18h", "22h"};

    for (int s = 0; s < 2; ++s) {
        int x = 14 + s * (cardW + 8);
        int y = 44;
        uint16_t hdrCol = (s == 0) ? S6_BLUE : S6_GREEN;

        cv.drawRoundRect(x, y, cardW, cardH, 10, S6_BLACK);
        cv.fillRoundRect(x + 1, y + 1, cardW - 2, 34, 9, hdrCol);

        uint8_t ci = (s == 0) ? cfg.active_city_1 : cfg.active_city_2;
        const char* cname = (ci < cfg.city_count) ? cfg.cities[ci].name : "City";
        const char* cc    = (ci < cfg.city_count) ? cfg.cities[ci].country : "";

        GfxWidgets::drawFittedString(cv, x + 12, y + 18, cardW - 58, 28, String(cname), S6_WHITE, middle_left);

        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_right);
        cv.setTextColor(S6_YELLOW);
        cv.drawString(cc, x + cardW - 12, y + 18);

        const CityWeather& cw = weather.slot[s];
        if (cw.valid) {
            GfxWidgets::drawWeatherIcon(cv, x + 52, y + 84, 56, cw.wmo_code);

            GfxWidgets::drawTempString(cv, x + 100, y + 76, cw.temp_c, true, true,
                                       &fonts::FreeSansBold24pt7b, S6_BLACK, middle_left);

            // Crisp Hi / Lo arrow icons with geometric degree rings
            GfxWidgets::drawArrowIcon(cv, x + 106, y + 114, 0, S6_RED);
            GfxWidgets::drawTempString(cv, x + 116, y + 114, cw.temp_max, false, false,
                                       &fonts::FreeSansBold9pt7b, S6_RED, middle_left);
            GfxWidgets::drawArrowIcon(cv, x + 174, y + 114, 1, S6_BLUE);
            GfxWidgets::drawTempString(cv, x + 184, y + 114, cw.temp_min, false, false,
                                       &fonts::FreeSansBold9pt7b, S6_BLUE, middle_left);

            // Metrics strip with intuitive icons (Raindrop %, Humidity droplet, Wind)
            char buf[24];
            cv.drawFastHLine(x + 12, y + 134, cardW - 24, S6_BLACK);
            GfxWidgets::drawDropletIcon(cv, x + 16, y + 143, S6_BLUE);
            snprintf(buf, sizeof(buf), "%u%%", cw.precip_prob);
            cv.setFont(&fonts::FreeSansBold9pt7b);
            cv.setTextDatum(middle_left);
            cv.setTextColor(S6_BLUE);
            cv.drawString(buf, x + 32, y + 152);

            GfxWidgets::drawDropletIcon(cv, x + 96, y + 143, S6_GREEN);
            snprintf(buf, sizeof(buf), "%u%%", cw.humidity);
            cv.setTextColor(S6_GREEN);
            cv.drawString(buf, x + 112, y + 152);

            GfxWidgets::drawWindIcon(cv, x + 176, y + 144, S6_BLACK);
            snprintf(buf, sizeof(buf), "%.0f", cw.wind_kmh);
            cv.setTextColor(S6_BLACK);
            cv.drawString(buf, x + 198, y + 152);

            // 4-slot Day Timeline (06h / 12h / 18h / 22h) — Card 2 keeps 22h left of x=574
            cv.drawFastHLine(x + 12, y + 170, cardW - 24, S6_BLACK);
            int timelineW = (s == 1) ? (cardW - 30) : (cardW - 16);
            int subW = timelineW / 4;
            for (int k = 0; k < 4; ++k) {
                int sx = x + 8 + k * subW + subW / 2;
                cv.setFont(&fonts::FreeSansBold9pt7b);
                cv.setTextDatum(middle_center);
                cv.setTextColor(S6_BLUE);
                cv.drawString(slotHours[k], sx, y + 182);

                GfxWidgets::drawWeatherIcon(cv, sx, y + 206, 24, cw.hour_codes[k]);

                if (!isnan(cw.hour_temps[k])) {
                    GfxWidgets::drawTempString(cv, sx, y + 234, cw.hour_temps[k], false, false,
                                               &fonts::FreeSansBold9pt7b, S6_BLACK, middle_center);
                }
            }
        } else {
            GfxWidgets::drawWeatherIcon(cv, x + cardW / 2, y + 115, 56, 2);
            cv.setFont(&fonts::FreeSansBold12pt7b);
            cv.setTextDatum(middle_center);
            cv.setTextColor(S6_RED);
            cv.drawString("No Forecast Yet", x + cardW / 2, y + 174);
            GfxWidgets::drawWifiIcon(cv, x + cardW / 2 - 36, y + 196, false, state.wifi_configured);
            GfxWidgets::drawArrowIcon(cv, x + cardW / 2, y + 204, 2, S6_BLACK);
            GfxWidgets::drawGearIcon(cv, x + cardW / 2 + 24, y + 204, S6_BLUE, S6_WHITE);
        }
    }

    // Bottom Full-Width Indoor Desk SHT40 Sensor Panel (14..586) via Rect partitioning
    GfxWidgets::Rect deskBox = {14, 302, SCREEN_W - 28, 54};
    cv.fillRoundRect(deskBox.x, deskBox.y, deskBox.w, deskBox.h, 8, S6_YELLOW);
    cv.drawRoundRect(deskBox.x, deskBox.y, deskBox.w, deskBox.h, 8, S6_BLACK);
    GfxWidgets::Rect dIn = deskBox.inset(14, 8);

    GfxWidgets::Rect dHomeIc = dIn.takeLeft(20, 6);
    GfxWidgets::drawHomeIcon(cv, dHomeIc.x, dHomeIc.cy() - 9, S6_BLACK);
    GfxWidgets::Rect dLbl = dIn.takeLeft(72, 16);
    GfxWidgets::drawFittedInRect(cv, dLbl, "DESK", S6_BLACK, middle_left);

    if (strlen(weather.updated_str) > 0) {
        char ub[24];
        snprintf(ub, sizeof(ub), "Sync %s", weather.updated_str);
        GfxWidgets::Rect syncR = dIn.takeRight(116, 10);
        GfxWidgets::drawFittedInRect(cv, syncR, ub, S6_BLACK, middle_right);
    }

    if (state.sht.valid) {
        GfxWidgets::Rect thIc = dIn.takeLeft(14, 6);
        GfxWidgets::drawThermometerIcon(cv, thIc.x, thIc.cy() - 9, S6_RED);
        GfxWidgets::Rect tR = dIn.takeLeft(110, 16);
        GfxWidgets::drawTempString(cv, tR.x, tR.cy(), state.sht.temp_c, true, true,
                                   &fonts::FreeSansBold18pt7b, S6_BLACK, middle_left);

        GfxWidgets::Rect drIc = dIn.takeLeft(14, 6);
        GfxWidgets::drawDropletIcon(cv, drIc.x, drIc.cy() - 9, S6_BLUE);
        char sbuf[20];
        snprintf(sbuf, sizeof(sbuf), "%.0f%% RH", state.sht.humidity);
        GfxWidgets::drawFittedInRect(cv, dIn, sbuf, S6_BLUE, middle_left);
    } else {
        GfxWidgets::drawFittedInRect(cv, dIn, "SHT40 offline", S6_BLACK, middle_left);
    }

    GfxWidgets::drawAppDock(cv, AppView::WEATHER, "Next");
}

// ============================================================================
// 4. NEWS READER (India & Germany Configurable RSS Feeds + Offline Cache)
// ============================================================================
void UiRenderer::renderNews(M5Canvas& cv, const DeviceConfig& cfg,
                            const RuntimeState& state, const struct tm& nowTm,
                            const NewsCache& news) {
    drawTopStatusBar(cv, cfg, state, nowTm);

    const uint8_t perPage = 4;
    uint8_t totalPages = max((uint8_t)1, (uint8_t)((news.count + perPage - 1) / perPage));
    uint8_t page = state.news_page % totalPages;

    // Standard content rectangle across all screens: x=14..586 (572w), y=44..358 (314h)
    GfxWidgets::Rect content = {14, 44, SCREEN_W - 28, SCREEN_H - 86};
    GfxWidgets::Rect hdrR = content.takeTop(24, 6);

    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextDatum(middle_left);
    cv.setTextColor(S6_RED);
    cv.drawString("HEADLINES", hdrR.x, hdrR.cy());

    char pbuf[32];
    snprintf(pbuf, sizeof(pbuf), "%u / %u  %s", page + 1, totalPages,
             strlen(news.updated_str) ? news.updated_str : "Offline");
    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(middle_right);
    cv.setTextColor(S6_BLUE);
    cv.drawString(pbuf, hdrR.right(), hdrR.cy());
    cv.drawFastHLine(hdrR.x, hdrR.bottom() + 2, hdrR.w, S6_BLACK);

    if (news.count == 0) {
        cv.setFont(&fonts::FreeSansBold12pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_BLACK);
        cv.drawString("No Cached News Headlines", SCREEN_W / 2, 180);
        // Clean icon prompt: Wi-Fi + Arrow + Setup Gear
        GfxWidgets::drawWifiIcon(cv, 252, 206, false, state.wifi_configured);
        GfxWidgets::drawArrowIcon(cv, 300, 214, 2, S6_BLACK);
        GfxWidgets::drawGearIcon(cv, 336, 214, S6_BLUE, S6_WHITE);
    } else {
        GfxWidgets::Rect listBox = content;
        for (uint8_t i = 0; i < perPage; ++i) {
            uint8_t idx = page * perPage + i;
            if (idx >= news.count) break;
            const NewsItem& item = news.items[idx];
            GfxWidgets::Rect rowR = listBox.row(i, perPage, 6).notchSafe();

            uint16_t bg = S6_BLUE;
            uint16_t fg = S6_WHITE;
            if (strcmp(item.region, "IN") == 0) { bg = S6_GREEN; fg = S6_WHITE; }
            else if (strcmp(item.region, "DE") == 0) { bg = S6_YELLOW; fg = S6_BLACK; }

            GfxWidgets::Rect leftCol = rowR.takeLeft(44, 10);
            int badgeY = rowR.y + max(0, (rowR.h - 22) / 2);
            cv.fillRoundRect(leftCol.x, badgeY, 42, 22, 5, bg);
            cv.drawRoundRect(leftCol.x, badgeY, 42, 22, 5, S6_BLACK);
            GfxWidgets::drawFittedInRect(cv, {leftCol.x, badgeY, 42, 22}, String(item.region), fg, middle_center);

            // Vertically centered headline on the right area (consistent German-capable 9pt font, up to 3 lines)
            cv.setFont(&FreeSansBoldDe9pt);
            const int lineH = 20;
            std::vector<String> lines;
            String cur;
            int wStart = 0;
            String titleStr(item.title);
            while (wStart < (int)titleStr.length()) {
                while (wStart < (int)titleStr.length() && titleStr[wStart] == ' ') wStart++;
                if (wStart >= (int)titleStr.length()) break;
                int wEnd = titleStr.indexOf(' ', wStart);
                if (wEnd < 0) wEnd = titleStr.length();
                String word = titleStr.substring(wStart, wEnd);
                String trial = cur.length() ? (cur + " " + word) : word;
                if ((int)cv.textWidth(trial) <= rowR.w) {
                    cur = trial;
                } else {
                    if (cur.length()) {
                        lines.push_back(cur);
                        if ((int)lines.size() >= 3) { cur = ""; break; }
                    }
                    cur = word;
                }
                wStart = wEnd + 1;
            }
            if (cur.length() && (int)lines.size() < 3) lines.push_back(cur);
            int totalH = (int)lines.size() * lineH;
            int ty = rowR.y + max(0, (rowR.h - totalH) / 2);
            cv.setTextDatum(top_left);
            cv.setTextColor(S6_BLACK);
            for (const auto& ln : lines) {
                cv.drawString(ln, rowR.x, ty);
                ty += lineH;
            }

            if (i < perPage - 1) {
                int divY = rowR.bottom() + 3;
                int divR = (divY >= 158 && divY <= 230) ? 570 : content.right();
                cv.drawFastHLine(content.x, divY, divR - content.x, S6_BLACK);
            }
        }
    }

    GfxWidgets::drawAppDock(cv, AppView::NEWS, "Next");
}

// ============================================================================
// 5. GERMAN -> ENGLISH DICTIONARY (Refreshes Hourly + Color-Coded Grammar)
// ============================================================================
void UiRenderer::renderDictionary(M5Canvas& cv, const DeviceConfig& cfg,
                                  const RuntimeState& state, const struct tm& nowTm,
                                  ContentStore& store) {
    drawTopStatusBar(cv, cfg, state, nowTm);

    uint32_t seed = computeHourSeed(nowTm);
    GermanWord gw;
    bool ok = store.loadGermanWord(seed, state.dict_offset, gw);

    // Subtle German tricolor stripe graphic on top-left aligned to CONTENT_RECT (14..586, 44..358)
    cv.fillRect(14, 44, 28, 6, S6_BLACK);
    cv.fillRect(14, 50, 28, 6, S6_RED);
    cv.fillRect(14, 56, 28, 6, S6_YELLOW);
    cv.drawRect(14, 44, 28, 18, S6_BLACK);

    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextDatum(middle_left);
    cv.setTextColor(S6_BLUE);
    cv.drawString("DE", 52, 53);
    GfxWidgets::drawArrowIcon(cv, 94, 53, 2, S6_BLUE);
    cv.drawString("EN", 106, 53);

    const int cardX = 14;
    const int cardW = SCREEN_W - 28; // 14..586 (572px, consistent CONTENT_RECT)

    if (ok) {
        char idxBuf[20];
        snprintf(idxBuf, sizeof(idxBuf), "#%u / %u", gw.index + 1, gw.total);
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_right);
        cv.setTextColor(S6_BLACK);
        cv.drawString(idxBuf, cardX + cardW, 57);

        // Main Word Card (full width; inner English text stops left of x=564 clear of notch)
        cv.drawRoundRect(cardX, 80, cardW, 144, 12, S6_BLACK);
        cv.drawRoundRect(cardX + 1, 81, cardW - 2, 142, 11, S6_BLACK);

        // Color-coded article / POS badge (Blue=der, Red=die, Green=das, Yellow=verb/adj)
        const char* badge = gw.article[0] ? gw.article : gw.pos;
        int bw = GfxWidgets::drawArticleBadge(cv, cardX + 16, 98, badge);

        GfxWidgets::drawFittedString(cv, cardX + 16 + bw + 12, 114, cardW - (bw + 44), 44, String(gw.word), S6_BLACK, middle_left);

        cv.drawFastHLine(cardX + 16, 148, cardW - 32, S6_BLUE);

        // English Meaning (wrapped safely clear of bezel notch at x=576..600)
        GfxWidgets::Rect meanBox = GfxWidgets::Rect{cardX + 16, 156, cardW - 32, 60}.notchSafe();
        GfxWidgets::drawWrappedInRect(cv, meanBox, String(gw.english), S6_BLUE);

        // Example Sentence Box (entirely below notch, full width)
        GfxWidgets::Rect exBox = {cardX, 238, cardW, 112};
        cv.fillRoundRect(exBox.x, exBox.y, exBox.w, exBox.h, 10, S6_WHITE);
        cv.drawRoundRect(exBox.x, exBox.y, exBox.w, exBox.h, 10, S6_GREEN);
        cv.fillRect(exBox.x, exBox.y, 8, exBox.h, S6_GREEN);

        String exDe(gw.example_de);
        String exEn(gw.example_en);
        if (exDe.length() == 0) {
            if (strcmp(gw.article, "der") == 0) {
                exDe = "Wir sprechen heute über den " + String(gw.word) + ".";
                exEn = "Today we are talking about the " + String(gw.english) + ".";
            } else if (strcmp(gw.article, "die") == 0) {
                exDe = "Wo ist die " + String(gw.word) + "?";
                exEn = "Where is the " + String(gw.english) + "?";
            } else if (strcmp(gw.article, "das") == 0) {
                exDe = "Das " + String(gw.word) + " ist sehr wichtig.";
                exEn = "The " + String(gw.english) + " is very important.";
            } else if (strcmp(gw.pos, "verb") == 0) {
                exDe = "Wir können das heute " + String(gw.word) + ".";
                exEn = "We can " + String(gw.english) + " today.";
            } else if (strcmp(gw.pos, "adjective") == 0) {
                exDe = "Das ist heute wirklich sehr " + String(gw.word) + ".";
                exEn = "That is really very " + String(gw.english) + " today.";
            } else {
                exDe = "Man benutzt \"" + String(gw.word) + "\" oft im Alltag.";
                exEn = "\"" + String(gw.english) + "\" is often used in everyday life.";
            }
        }

        GfxWidgets::Rect exIn = exBox.inset(18, 8);
        GfxWidgets::Rect deR = exIn.takeTop(exIn.h / 2 - 2, 4);
        GfxWidgets::drawWrappedInRect(cv, deR, exDe, S6_BLACK);
        GfxWidgets::drawWrappedInRect(cv, exIn, exEn, S6_RED);
    } else {
        cv.setFont(&fonts::FreeSansBold12pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_RED);
        cv.drawString("Upload LittleFS data (pio run -t uploadfs)", SCREEN_W / 2, 195);
    }

    GfxWidgets::drawAppDock(cv, AppView::DICTIONARY, "Next");
}

// ============================================================================
// 6. BHAGAVAD GITA (HarfBuzz-Shaped Devanagari + English Meaning)
// ============================================================================
void UiRenderer::renderGita(M5Canvas& cv, const DeviceConfig& cfg,
                            const RuntimeState& state, const struct tm& nowTm,
                            ContentStore& store) {
    drawTopStatusBar(cv, cfg, state, nowTm);

    uint32_t seed = computeHourSeed(nowTm);
    GitaVerse gv;
    bool ok = store.loadGitaVerse(seed, state.gita_offset, gv);

    // Full-width ornate double Spectra 6 border (white-halo notch cuts cleanly into right border)
    const int bx0 = 14, bw = 572; // 14..586
    const int centerX = bx0 + bw / 2; // 300
    cv.drawRoundRect(bx0, 44, bw, SCREEN_H - 82, 10, S6_RED);
    cv.drawRoundRect(bx0 + 4, 48, bw - 8, SCREEN_H - 90, 8, S6_BLACK);

    if (ok) {
        // Chapter & Verse Pill
        char ref[36];
        snprintf(ref, sizeof(ref), "BHAGAVAD GITA   %u . %u", gv.chapter, gv.verse);
        cv.fillRoundRect(centerX - 120, 56, 240, 28, 14, S6_RED);
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_WHITE);
        cv.drawString(ref, centerX, 70);

        // Crisp HarfBuzz-Shaped Devanagari Shloka Bitmap (max 532px -> spans <= 34..566, clear of notch)
        int sx = centerX - (int)gv.full_w / 2;
        int sy = 94;
        GfxWidgets::drawMonoBitmap(cv, max(bx0 + 16, sx), sy, gv.full_w, gv.full_h, gv.full_bitmap, S6_BLACK);

        // Stylized Lotus Divider (spans 62..538, clear of notch)
        int divY = min(218, sy + (int)gv.full_h + 14);
        GfxWidgets::drawLotusDivider(cv, centerX, divY, bw - 96);

        // English Meaning (bounded cleanly inside ornate frame)
        GfxWidgets::Rect meanR = {32, divY + 12, 532, (44 + SCREEN_H - 82) - (divY + 20)};
        GfxWidgets::drawWrappedInRect(cv, meanR, gv.meaning, S6_BLUE);

        gv.clear();
    } else {
        cv.setFont(&fonts::FreeSansBold12pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_RED);
        cv.drawString("Gita pack missing (upload LittleFS)", centerX, 195);
    }

    GfxWidgets::drawAppDock(cv, AppView::GITA, "Next");
}

// ============================================================================
// 7. PHOTO FRAME (Full-Bleed 600x400 Spectra 6 Art + BLE / Wi-Fi / SD Photos)
// ============================================================================
void UiRenderer::renderPhoto(M5Canvas& cv, const DeviceConfig& cfg,
                             const RuntimeState& state, const struct tm& nowTm,
                             ContentStore& store) {
    auto photos = store.listPhotos();
    if (photos.empty()) {
        drawTopStatusBar(cv, cfg, state, nowTm);
        cv.setFont(&fonts::FreeSansBold12pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_BLUE);
        cv.drawString("PHOTO FRAME", SCREEN_W / 2, 145);
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextColor(S6_BLACK);
        cv.drawString("Send photos via Bluetooth (BLE), Web Portal, or SD", SCREEN_W / 2, 190);
        GfxWidgets::drawAppDock(cv, AppView::PHOTO, "BLE");
        return;
    }

    size_t idx = 0;
    bool pinnedFound = false;
    if (strlen(cfg.pinned_photo) > 0) {
        for (size_t i = 0; i < photos.size(); ++i) {
            if (photos[i].name == cfg.pinned_photo) {
                idx = i;
                pinnedFound = true;
                break;
            }
        }
    }
    if (!pinnedFound) {
        uint32_t seed = computeHourSeed(nowTm);
        int32_t raw = ((int32_t)(seed % photos.size()) + state.photo_offset) % (int32_t)photos.size();
        if (raw < 0) raw += photos.size();
        idx = (size_t)raw;
    }

    // Full-bleed edge-to-edge Spectra 6 artwork (greeting card caption is baked into daily.s6)
    store.renderPhotoToCanvas(cv, photos[idx]);

    // Tiny unobtrusive corner badge showing photo index
    char tag[24];
    snprintf(tag, sizeof(tag), "%u/%u", (unsigned)(idx + 1), (unsigned)photos.size());
    cv.fillRoundRect(SCREEN_W - 58, SCREEN_H - 26, 50, 20, 6, S6_WHITE);
    cv.drawRoundRect(SCREEN_W - 58, SCREEN_H - 26, 50, 20, 6, S6_BLACK);
    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_BLACK);
    cv.drawString(tag, SCREEN_W - 33, SCREEN_H - 16);
}

// ============================================================================
// 8. INTERNET MEDIA PLAYER (Built-in ES8311 + 1W Speaker)
// ============================================================================
void UiRenderer::renderRadio(M5Canvas& cv, const DeviceConfig& cfg,
                             const RuntimeState& state, const struct tm& nowTm) {
    drawTopStatusBar(cv, cfg, state, nowTm);

    // Left: Bold Graphic Soundwave / Speaker Icon + Volume Gauge
    GfxWidgets::drawSoundWaveIcon(cv, 122, 168, 54, state.radio_playing);

    // Status pill under icon
    cv.fillRoundRect(42, 246, 160, 32, 8, state.radio_playing ? S6_GREEN : S6_RED);
    cv.drawRoundRect(42, 246, 160, 32, 8, S6_BLACK);
    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_WHITE);
    cv.drawString(state.radio_playing ? "ON AIR" : "STOPPED", 122, 262);

    // 10-segment visual Volume Bar
    int bars = map(cfg.volume, 0, 255, 1, 10);
    for (int i = 0; i < 10; ++i) {
        int bx = 42 + i * 16;
        int bh = 10 + i * 2;
        uint16_t col = (i < bars) ? (i >= 8 ? S6_RED : S6_BLUE) : S6_WHITE;
        cv.fillRect(bx, 318 - bh, 12, bh, col);
        cv.drawRect(bx, 318 - bh, 12, bh, S6_BLACK);
    }

    // Right: Station List (Rect-partitioned, notch-safe)
    cv.drawFastVLine(236, 46, SCREEN_H - 86, S6_BLACK);
    GfxWidgets::Rect stList = {248, 50, 340, 300};
    for (uint8_t i = 0; i < cfg.radio_count && i < 6; ++i) {
        bool active = (i == cfg.active_radio_idx);
        GfxWidgets::Rect rowR = stList.row(i, 6, 6).notchSafe();
        if (active) {
            cv.fillRoundRect(rowR.x, rowR.y, rowR.w, rowR.h, 8, S6_YELLOW);
            cv.drawRoundRect(rowR.x, rowR.y, rowR.w, rowR.h, 8, S6_BLACK);
            cv.drawRoundRect(rowR.x + 1, rowR.y + 1, rowR.w - 2, rowR.h - 2, 7, S6_BLACK);
        } else {
            cv.drawRoundRect(rowR.x, rowR.y, rowR.w, rowR.h, 8, S6_BLACK);
        }

        GfxWidgets::Rect rIn = rowR.inset(10, 6);
        GfxWidgets::Rect regR = rIn.takeLeft(46, 10);
        cv.fillRoundRect(regR.x, regR.cy() - 11, regR.w, 22, 5, active ? S6_BLUE : S6_BLACK);
        GfxWidgets::drawFittedInRect(cv, {regR.x, regR.cy() - 11, regR.w, 22}, String(cfg.radio_stations[i].region), S6_WHITE, middle_center);
        GfxWidgets::drawFittedInRect(cv, rIn, String(cfg.radio_stations[i].name), S6_BLACK, middle_left);
    }

    GfxWidgets::drawAppDock(cv, AppView::RADIO,
                            state.radio_playing ? "Stop Vol" : "Play");
}

// ============================================================================
// 9. DEVICE TRENDS (4 Quadrants: Smooth Area Graphs + Sun/Moon Sky Timeline)
// ============================================================================
static float catmullRom(float p0, float p1, float p2, float p3, float t) {
    float t2 = t * t;
    float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) + (-p0 + p2) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

void UiRenderer::renderTrends(M5Canvas& cv, const DeviceConfig& cfg,
                              const RuntimeState& state, const struct tm& nowTm,
                              ContentStore& store) {
    drawTopStatusBar(cv, cfg, state, nowTm);
    using GfxWidgets::Rect;

    struct tm dayTm = nowTm;
    dayTm.tm_hour = 0; dayTm.tm_min = 0; dayTm.tm_sec = 0;
    time_t todayStart = mktime(&dayTm);
    time_t targetStart = todayStart - (time_t)state.trends_day_offset * 86400L;
    struct tm dispTm;
    localtime_r(&targetStart, &dispTm);

    TrendSample samples[96];
    size_t nSamples = store.loadTrendsForDay((uint32_t)targetStart, samples, 96);

    Rect body = {14, 44, SCREEN_W - 28, SCREEN_H - 82}; // 572 x 318
    Rect hdrR = body.takeTop(20, 4);

    char dayLbl[28];
    if (state.trends_day_offset == 0) snprintf(dayLbl, sizeof(dayLbl), "Today");
    else if (state.trends_day_offset == 1) snprintf(dayLbl, sizeof(dayLbl), "Yesterday");
    else snprintf(dayLbl, sizeof(dayLbl), "%02d %s", dispTm.tm_mday, MONTHS_SHORT[constrain(dispTm.tm_mon, 0, 11)]);
    GfxWidgets::drawFittedInRect(cv, hdrR, dayLbl, S6_BLUE, middle_center);

    // 2x2 Quadrant Grid
    Rect row0 = body.row(0, 2, 6);
    Rect row1 = body.row(1, 2, 6);
    Rect quads[4] = {
        row0.col(0, 2, 8),
        row0.col(1, 2, 8).notchSafe(),
        row1.col(0, 2, 8),
        row1.col(1, 2, 8).notchSafe()
    };

    const uint16_t colors[3] = {S6_RED, S6_BLUE, S6_GREEN};
    const float minSpans[3]  = {4.0f, 10.0f, 20.0f};

    // Quadrants 0, 1, 2: Smooth Area Graphs (Temp, Humidity, Battery) — axis markers only, no text values
    for (int m = 0; m < 3; ++m) {
        Rect qR = quads[m];
        cv.drawRoundRect(qR.x, qR.y, qR.w, qR.h, 8, S6_BLACK);

        // Compact icon badge in top-right corner of quadrant
        if (m == 0)      GfxWidgets::drawThermometerIcon(cv, qR.right() - 20, qR.y + 6, S6_RED);
        else if (m == 1) GfxWidgets::drawDropletIcon(cv, qR.right() - 20, qR.y + 6, S6_BLUE);
        else             GfxWidgets::drawBatteryIcon(cv, qR.right() - (state.usb_powered ? 43 : 35), qR.y + 7,
                                                     max(0, state.battery_pct), state.usb_powered);

        // Reserve left Y-axis strip (32px) and bottom X-axis strip (14px)
        Rect inner = qR.inset(6, 6);
        Rect yAxisR = inner.takeLeft(32, 4);
        Rect xAxisR = inner.takeBottom(13, 2);
        Rect plotR  = inner;

        // Collect valid points
        float vals[96], xs[96];
        int vc = 0;
        float vmin = 1e9f, vmax = -1e9f;
        for (size_t i = 0; i < nSamples; ++i) {
            float v = 0;
            bool ok = false;
            if (m == 0 && samples[i].temp_x10 != INT16_MIN) { v = samples[i].temp_x10 / 10.0f; ok = true; }
            else if (m == 1 && samples[i].hum_x10 != UINT16_MAX) { v = samples[i].hum_x10 / 10.0f; ok = true; }
            else if (m == 2 && samples[i].batt_pct >= 0) { v = (float)samples[i].batt_pct; ok = true; }
            if (!ok) continue;

            uint32_t dt = (samples[i].epoch >= (uint32_t)targetStart) ? (samples[i].epoch - (uint32_t)targetStart) : 0;
            if (dt > 86400UL) dt = 86400UL;
            xs[vc] = (float)plotR.x + ((float)dt / 86400.0f) * (float)(plotR.w - 2);
            vals[vc] = v;
            if (v < vmin) vmin = v;
            if (v > vmax) vmax = v;
            vc++;
        }

        float lo = 0, hi = 100;
        if (m == 0) { lo = 15.0f; hi = 35.0f; }
        if (vc > 0 && m != 2) {
            lo = vmin; hi = vmax;
            if (hi - lo < minSpans[m]) {
                float mid = (hi + lo) * 0.5f;
                lo = mid - minSpans[m] * 0.5f;
                hi = mid + minSpans[m] * 0.5f;
            } else {
                float pad = (hi - lo) * 0.12f;
                lo -= pad; hi += pad;
            }
            if (m == 1) { lo = max(0.0f, lo); hi = min(100.0f, hi); }
        }

        // Y-axis tick markers (top, mid, bottom)
        const int yBase = plotR.bottom() - 1;
        const int pH = max(8, plotR.h - 4);
        const int yTop = yBase - pH;
        cv.drawFastVLine(plotR.x, yTop, pH + 1, S6_BLACK);
        cv.drawFastHLine(plotR.x, yBase, plotR.w, S6_BLACK);

        cv.setFont(&fonts::Font0);
        cv.setTextColor(S6_BLACK);
        cv.setTextDatum(middle_right);
        char yLbl[8];
        float yVals[3] = {hi, (hi + lo) * 0.5f, lo};
        int   yPos[3]  = {yTop + 3, (yTop + yBase) / 2, yBase - 2};
        for (int k = 0; k < 3; ++k) {
            cv.drawFastHLine(plotR.x - 3, yPos[k], 3, S6_BLACK);
            snprintf(yLbl, sizeof(yLbl), "%.0f", yVals[k]);
            cv.drawString(yLbl, plotR.x - 5, yPos[k]);
        }

        // X-axis markers (0, 6, 12, 18, 24)
        cv.setTextDatum(top_center);
        for (int t = 0; t <= 4; ++t) {
            int tx = plotR.x + (plotR.w * t) / 4;
            cv.drawFastVLine(tx, yBase, 3, S6_BLACK);
            snprintf(yLbl, sizeof(yLbl), "%d", t * 6);
            textdatum_t d = (t == 0) ? top_left : (t == 4 ? top_right : top_center);
            cv.setTextDatum(d);
            cv.drawString(yLbl, tx, xAxisR.y + 2);
        }

        if (vc == 0) continue;

        float ys[96];
        for (int i = 0; i < vc; ++i) {
            float norm = (hi > lo) ? ((vals[i] - lo) / (hi - lo)) : 0.5f;
            ys[i] = (float)yBase - constrain(norm, 0.0f, 1.0f) * (float)pH;
        }

        // Smooth Catmull-Rom area graph (no point-to-point dots)
        if (vc == 1) {
            int py = (int)roundf(ys[0]);
            for (int px = plotR.x + 1; px < plotR.right(); px += 2) {
                cv.drawFastVLine(px, py, yBase - py, colors[m]);
            }
            cv.drawWideLine(plotR.x + 1, py, plotR.right() - 1, py, 2.0f, S6_BLACK);
        } else {
            int prevX = (int)roundf(xs[0]);
            int prevY = (int)roundf(ys[0]);
            for (int i = 0; i < vc - 1; ++i) {
                int i0 = max(0, i - 1);
                int i1 = i;
                int i2 = i + 1;
                int i3 = min(vc - 1, i + 2);
                const int steps = max(4, (int)(xs[i2] - xs[i1]) / 2);
                for (int s = 1; s <= steps; ++s) {
                    float t = (float)s / (float)steps;
                    int cx = (int)roundf(xs[i1] + t * (xs[i2] - xs[i1]));
                    float sy = catmullRom(ys[i0], ys[i1], ys[i2], ys[i3], t);
                    int cy = constrain((int)roundf(sy), yTop, yBase);
                    if (cx > prevX) {
                        for (int px = prevX; px < cx; ++px) {
                            if ((px & 1) == 0 && yBase > cy) {
                                cv.drawFastVLine(px, cy, yBase - cy, colors[m]);
                            }
                        }
                    }
                    cv.drawWideLine(prevX, prevY, cx, cy, 2.2f, S6_BLACK);
                    prevX = cx;
                    prevY = cy;
                }
            }
        }
    }

    // Quadrant 3 (Bottom-Right): Relative Sun & Moon Sky Timeline (00h..24h)
    {
        Rect qR = quads[3];
        cv.drawRoundRect(qR.x, qR.y, qR.w, qR.h, 8, S6_BLACK);
        Rect inner = qR.inset(8, 6);
        Rect xAxisR = inner.takeBottom(13, 2);

        const CityConfig& city = cfg.cities[cfg.active_city_1 < cfg.city_count ? cfg.active_city_1 : 0];
        PanchangInfo pi = Panchang::compute(dispTm, city, 0);

        // Approximate Moonrise / Moonset from Moon Phase (0=New rises ~sunrise, 0.5=Full rises ~sunset)
        float moonrise = fmodf(pi.sunrise_hr + pi.moon_phase * 24.0f, 24.0f);
        float moonset  = fmodf(moonrise + 12.4f, 24.0f);

        const int horizonY = inner.y + inner.h / 2;
        const int skyH     = max(16, horizonY - inner.y - 8);
        const int belowH   = max(16, xAxisR.y - horizonY - 8);
        const int x0       = inner.x + 2;
        const int w        = inner.w - 4;
        auto hrToX = [&](float hr) { return x0 + (int)roundf((constrain(hr, 0.0f, 24.0f) / 24.0f) * w); };

        float sunDaySpan   = max(1.0f, pi.sunset_hr - pi.sunrise_hr);
        float sunNightSpan = max(1.0f, 24.0f - sunDaySpan);
        auto sunYAt = [&](float hr) -> int {
            if (hr >= pi.sunrise_hr && hr <= pi.sunset_hr) {
                float f = (hr - pi.sunrise_hr) / sunDaySpan;
                return horizonY - (int)roundf(sinf(f * (float)M_PI) * skyH);
            }
            float el = (hr > pi.sunset_hr) ? (hr - pi.sunset_hr) : (24.0f - pi.sunset_hr + hr);
            float f = constrain(el / sunNightSpan, 0.0f, 1.0f);
            return horizonY + (int)roundf(sinf(f * (float)M_PI) * belowH);
        };

        float moonSpan = (moonset >= moonrise) ? (moonset - moonrise) : (24.0f - moonrise + moonset);
        float moonDownSpan = max(1.0f, 24.0f - moonSpan);
        auto isMoonUp = [&](float hr) -> bool {
            return (moonset >= moonrise) ? (hr >= moonrise && hr <= moonset)
                                         : (hr >= moonrise || hr <= moonset);
        };
        auto moonYAt = [&](float hr) -> int {
            if (isMoonUp(hr) && moonSpan > 0.5f) {
                float el = (hr >= moonrise) ? (hr - moonrise) : (24.0f - moonrise + hr);
                float f = constrain(el / moonSpan, 0.0f, 1.0f);
                return horizonY - (int)roundf(sinf(f * (float)M_PI) * (skyH * 0.80f));
            }
            float el = (hr >= moonset) ? (hr - moonset) : (24.0f - moonset + hr);
            float f = constrain(el / moonDownSpan, 0.0f, 1.0f);
            return horizonY + (int)roundf(sinf(f * (float)M_PI) * (belowH * 0.80f));
        };

        // Horizon line + 00..24 axis markers
        cv.drawFastHLine(x0, horizonY, w, S6_BLACK);
        cv.setFont(&fonts::Font0);
        cv.setTextColor(S6_BLACK);
        char tLbl[6];
        for (int t = 0; t <= 4; ++t) {
            int tx = x0 + (w * t) / 4;
            cv.drawFastVLine(tx, horizonY - 2, 5, S6_BLACK);
            snprintf(tLbl, sizeof(tLbl), "%d", t * 6);
            textdatum_t d = (t == 0) ? top_left : (t == 4 ? top_right : top_center);
            cv.setTextDatum(d);
            cv.drawString(tLbl, tx, xAxisR.y + 2);
        }

        // Full 24h Sun path (solid Red above horizon, dotted Red below horizon)
        int prevSx = hrToX(0.0f), prevSy = sunYAt(0.0f);
        for (int s = 1; s <= 48; ++s) {
            float hr = (float)s * 0.5f;
            int sx = hrToX(hr), sy = sunYAt(hr);
            bool above = (hr >= pi.sunrise_hr && hr <= pi.sunset_hr);
            if (above || (s & 1)) cv.drawWideLine(prevSx, prevSy, sx, sy, above ? 2.0f : 1.2f, S6_RED);
            prevSx = sx; prevSy = sy;
        }
        GfxWidgets::drawSunriseIcon(cv, hrToX(pi.sunrise_hr), horizonY + 8, S6_RED);
        GfxWidgets::drawSunsetIcon(cv,  hrToX(pi.sunset_hr),  horizonY + 8, S6_BLUE);

        // Full 24h Moon path (dashed Blue above horizon, sparser Blue below horizon)
        int prevMx = hrToX(0.0f), prevMy = moonYAt(0.0f);
        for (int s = 1; s <= 48; ++s) {
            float hr = (float)s * 0.5f;
            int mx = hrToX(hr), my = moonYAt(hr);
            bool above = isMoonUp(hr);
            if ((above && (s & 1)) || (!above && (s % 3 == 0))) {
                cv.drawWideLine(prevMx, prevMy, mx, my, above ? 1.8f : 1.1f, S6_BLUE);
            }
            prevMx = mx; prevMy = my;
        }

        // Current Sun & Moon locations at their current 24h elevations (always shown)
        float nowHr = (state.trends_day_offset == 0) ? ((float)nowTm.tm_hour + (float)nowTm.tm_min / 60.0f) : 12.0f;
        int nowX = hrToX(nowHr);
        for (int gy = inner.y; gy < xAxisR.y; gy += 4) cv.drawPixel(nowX, gy, S6_BLACK);

        int sunY = sunYAt(nowHr);
        cv.fillCircle(nowX, sunY, 7, S6_YELLOW);
        cv.drawCircle(nowX, sunY, 7, S6_RED);
        for (int k = 0; k < 8; ++k) {
            float a = k * 0.785398f;
            cv.drawLine(nowX + (int)roundf(9 * cosf(a)), sunY + (int)roundf(9 * sinf(a)),
                        nowX + (int)roundf(11 * cosf(a)), sunY + (int)roundf(11 * sinf(a)), S6_RED);
        }

        int moonY = moonYAt(nowHr);
        GfxWidgets::drawMoonPhase(cv, nowX, moonY, 7, pi.moon_phase, false, S6_BLUE);
    }

    GfxWidgets::drawAppDock(cv, AppView::TRENDS, "Prev Day");
}

// ============================================================================
// 10. DAILY AI ART GREETING CARD (Dedicated Full-Bleed Screen + Refresh via C)
// ============================================================================
void UiRenderer::renderDailyArt(M5Canvas& cv, const DeviceConfig& cfg,
                                const RuntimeState& state, const struct tm& nowTm,
                                ContentStore& store) {
    struct tm dayTm = nowTm;
    dayTm.tm_hour = 0; dayTm.tm_min = 0; dayTm.tm_sec = 0;
    uint32_t todayStart = (uint32_t)mktime(&dayTm);
    char ymd[16];
    snprintf(ymd, sizeof(ymd), "%04d-%02d-%02d", nowTm.tm_year + 1900, nowTm.tm_mon + 1, nowTm.tm_mday);

    PhotoEntry daily;
    uint16_t totalToday = 0;
    if (store.resolveDailyArtForDay(todayStart, ymd, state.daily_art_offset, daily, totalToday) &&
        store.renderPhotoToCanvas(cv, daily)) {
        char hint[20];
        if (totalToday > 1) {
            snprintf(hint, sizeof(hint), "Next %u/%u", (unsigned)((state.daily_art_offset % totalToday) + 1), (unsigned)totalToday);
        } else {
            snprintf(hint, sizeof(hint), "Refresh");
        }
        GfxWidgets::drawRightButtonHint(cv, hint);
        return;
    }

    drawTopStatusBar(cv, cfg, state, nowTm);
    GfxWidgets::Rect box = {24, 90, SCREEN_W - 48, 200};
    cv.drawRoundRect(box.x, box.y, box.w, box.h, 12, S6_BLUE);
    GfxWidgets::Rect in = box.inset(16, 20);
    GfxWidgets::drawFittedInRect(cv, in.takeTop(40, 10), "DAILY AI GREETING", S6_BLUE, middle_center);
    GfxWidgets::drawWrappedInRect(cv, in, "Press right-edge button (C) to generate today's greeting card", S6_BLACK);
    GfxWidgets::drawAppDock(cv, AppView::DAILY_ART, "Refresh");
}

// ============================================================================
// OVERLAY 1: Secure Self-Service Wi-Fi & Configuration Portal (QR Codes)
// ============================================================================
void UiRenderer::renderConfigPortalOverlay(M5Canvas& cv, const RuntimeState& state) {
    cv.fillRect(0, 0, SCREEN_W, 44, S6_BLUE);
    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_WHITE);
    cv.drawString(state.portal_is_ap ? "SECURE SETUP PORTAL (WPA2)" : "DEVICE CONFIGURATION PORTAL",
                  SCREEN_W / 2, 22);

    if (state.portal_is_ap) {
        // Dual QR codes: 1) Join WPA2 Wi-Fi  2) Open Portal URL
        char wifiQr[120];
        snprintf(wifiQr, sizeof(wifiQr), "WIFI:T:WPA;S:%s;P:%s;;",
                 state.portal_ssid, state.portal_pass);

        GfxWidgets::drawQrCode(cv, 36, 74, 180, wifiQr);
        GfxWidgets::drawQrCode(cv, 384, 74, 180, state.portal_url);

        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(top_center);
        cv.setTextColor(S6_BLUE);
        cv.drawString("1. Scan to Join Wi-Fi", 126, 264);
        cv.setTextColor(S6_GREEN);
        cv.drawString("2. Open Config Page", 474, 264);

        // Clear text fallback in middle / bottom
        cv.fillRoundRect(36, 294, SCREEN_W - 72, 54, 8, S6_YELLOW);
        cv.drawRoundRect(36, 294, SCREEN_W - 72, 54, 8, S6_BLACK);
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_BLACK);
        char info[96];
        snprintf(info, sizeof(info), "SSID: %s    PASS: %s", state.portal_ssid, state.portal_pass);
        cv.drawString(info, SCREEN_W / 2, 312);
        cv.setTextColor(S6_BLUE);
        cv.drawString(state.portal_url, SCREEN_W / 2, 334);
    } else {
        // Connected on LAN: Big scannable QR for m5desk.local / IP
        GfxWidgets::drawQrCode(cv, 46, 76, 220, state.portal_url);

        cv.setFont(&fonts::FreeSansBold12pt7b);
        cv.setTextDatum(top_left);
        cv.setTextColor(S6_BLACK);
        cv.drawString("Scan QR or visit:", 292, 92);

        cv.fillRoundRect(292, 126, 276, 44, 8, S6_YELLOW);
        cv.drawRoundRect(292, 126, 276, 44, 8, S6_BLACK);
        GfxWidgets::drawFittedString(cv, 430, 148, 260, 36, String(state.portal_url), S6_BLACK, middle_center);

        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(top_left);
        cv.setTextColor(S6_BLUE);
        cv.drawString("Also: http://m5desk.local", 292, 186);
        cv.setTextColor(S6_BLACK);
        cv.drawString("- Select 2 Active Cities", 292, 222);
        cv.drawString("- News, Radio & Clock Style", 292, 246);
        cv.drawString("- Upload Spectra 6 Photos", 292, 270);
    }

    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_RED);
    cv.drawString("Press any button to exit Setup Mode (auto-exits after 10 min idle)",
                  SCREEN_W / 2, SCREEN_H - 18);
}

// ============================================================================
// OVERLAY 2: Bluetooth LE Photo Transfer Mode (Web Bluetooth)
// ============================================================================
void UiRenderer::renderBlePhotoOverlay(M5Canvas& cv, const RuntimeState& state) {
    cv.fillRect(0, 0, SCREEN_W, 44, S6_BLUE);
    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_WHITE);
    cv.drawString("BLUETOOTH (BLE) PHOTO RECEIVER", SCREEN_W / 2, 22);

    // Bold Bluetooth Rune Graphic
    int cx = 135, cy = 190;
    cv.fillCircle(cx, cy, 74, S6_BLUE);
    cv.drawCircle(cx, cy, 74, S6_BLACK);
    cv.drawWideLine(cx, cy - 42, cx, cy + 42, 5.0f, S6_WHITE);
    cv.drawWideLine(cx, cy - 42, cx + 28, cy - 18, 5.0f, S6_WHITE);
    cv.drawWideLine(cx + 28, cy - 18, cx - 22, cy + 18, 5.0f, S6_WHITE);
    cv.drawWideLine(cx, cy + 42, cx + 28, cy + 18, 5.0f, S6_WHITE);
    cv.drawWideLine(cx + 28, cy + 18, cx - 22, cy - 18, 5.0f, S6_WHITE);

    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextDatum(top_left);
    cv.setTextColor(S6_BLACK);
    cv.drawString("Device Name:", 248, 92);

    cv.fillRoundRect(248, 122, 316, 42, 8, S6_YELLOW);
    cv.drawRoundRect(248, 122, 316, 42, 8, S6_BLACK);
    GfxWidgets::drawFittedString(cv, 406, 143, 300, 36, String(state.ble_device_name), S6_BLACK, middle_center);

    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(top_left);
    cv.setTextColor(S6_BLUE);
    cv.drawString("1. Open web/ble_photo_uploader.html", 248, 186);
    cv.drawString("   in Chrome (Android / Desktop)", 248, 210);
    cv.setTextColor(S6_GREEN);
    cv.drawString("2. Pick Photo -> Connect -> Send", 248, 244);

    cv.setTextColor(S6_BLACK);
    cv.drawString(state.ble_status, 248, 286);

    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_RED);
    cv.drawString("Press any button to return to Photo Frame", SCREEN_W / 2, SCREEN_H - 18);
}

// ============================================================================
// PANCHANGAM VIEW (Maharashtra Date/Drik Amanta, Primary City)
// Pure Devanagari + crisp vector icons + times (zero English hints)
// ============================================================================
void UiRenderer::renderPanchang(M5Canvas& cv, const DeviceConfig& cfg,
                                const RuntimeState& state, const struct tm& nowTm) {
    drawTopStatusBar(cv, cfg, state, nowTm);
    PanchangInfo p = Panchang::compute(nowTm, cfg.cities[cfg.active_city_1 < cfg.city_count ? cfg.active_city_1 : 0],
                                       state.panchang_day_offset);
    using namespace PanchangDev;

    // ---------------- LEFT CARD (x=12..226, y=44..358) ----------------
    cv.fillRoundRect(12, 44, 214, 28, 6, S6_RED);
    drawId(cv, 20, 44, DEV_LABEL + 0, false, S6_WHITE); // पंचांग
    GfxWidgets::drawFittedString(cv, 218, 58, 128, 24, String(p.city_name), S6_WHITE, middle_right);

    cv.drawRoundRect(12, 72, 214, 286, 6, S6_BLACK);
    GfxWidgets::drawMoonPhase(cv, 119, 112, 34, p.moon_phase, false);

    int hw = headerWidth(p, true);
    drawHeader(cv, 119 - hw / 2, 150, p, true, S6_BLACK);
    drawId(cv, 119, 190, idTithi(p), true, S6_RED, 1);

    // Vrata pill (yellow + star + Devanagari) or Ritu · Vara
    int vid = idVrata(p);
    if (vid >= 0) {
        cv.fillRoundRect(22, 232, 194, 30, 15, S6_YELLOW);
        cv.drawRoundRect(22, 232, 194, 30, 15, S6_RED);
        int vw = widthOf(vid, false);
        int totalV = 16 + vw;
        int vx0 = 119 - totalV / 2;
        GfxWidgets::drawStarIcon(cv, vx0 + 5, 247, 6, S6_RED);
        drawId(cv, vx0 + 16, 233, vid, false, S6_RED);
    } else {
        int rw = widthOf(DEV_RITU + p.ritu_idx, false);
        int vw = widthOf(DEV_VARA + p.vara_idx, false);
        int x0 = 119 - (rw + 14 + vw) / 2;
        drawId(cv, x0, 233, DEV_RITU + p.ritu_idx, false, S6_GREEN);
        cv.fillCircle(x0 + rw + 7, 247, 2, S6_BLACK);
        drawId(cv, x0 + rw + 14, 233, DEV_VARA + p.vara_idx, false, S6_BLACK);
    }

    // Shaka year + Samvatsara (pure Devanagari digits)
    {
        int sy = p.shaka_year, w = 0;
        int total = widthOf(DEV_LABEL + 9, false) + 6 + 4 * widthOf(DEV_DIGIT, false) + 6 + widthOf(DEV_SAMV + p.samv_idx, false);
        int x0 = 119 - total / 2;
        w += drawId(cv, x0, 266, DEV_LABEL + 9, false, S6_BLACK) + 6;
        int dg[4] = {sy / 1000 % 10, sy / 100 % 10, sy / 10 % 10, sy % 10};
        for (int i = 0; i < 4; ++i) w += drawId(cv, x0 + w, 266, DEV_DIGIT + dg[i], false, S6_BLACK);
        w += 6;
        drawId(cv, x0 + w, 266, DEV_SAMV + p.samv_idx, false, S6_BLUE);
    }

    // Daylight bar (sunrise -> sunset) with Green Abhijit and Red Rahu Kaal segments
    const int bx = 24, bw = 190, by = 302;
    float span = p.sunset_hr - p.sunrise_hr;
    if (span < 1) span = 12;
    cv.fillRoundRect(bx, by, bw, 10, 5, S6_YELLOW);
    int a0 = bx + (int)((p.abhijit_start - p.sunrise_hr) / span * bw);
    int a1 = bx + (int)((p.abhijit_end - p.sunrise_hr) / span * bw);
    int r0 = bx + (int)((p.rahu_start - p.sunrise_hr) / span * bw);
    int r1 = bx + (int)((p.rahu_end - p.sunrise_hr) / span * bw);
    cv.fillRect(constrain(a0, bx, bx + bw - 2), by + 1, max(4, a1 - a0), 8, S6_GREEN);
    cv.fillRect(constrain(r0, bx, bx + bw - 2), by + 1, max(4, r1 - r0), 8, S6_RED);
    cv.drawRoundRect(bx, by, bw, 10, 5, S6_BLACK);

    // Sunrise / Sunset icons + times (zero English text)
    GfxWidgets::drawSunriseIcon(cv, 34, 332, S6_RED);
    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextColor(S6_BLACK);
    cv.setTextDatum(middle_left);
    cv.drawString(p.sunrise_str, 48, 333);

    cv.setTextDatum(middle_right);
    cv.drawString(p.sunset_str, 198, 333);
    GfxWidgets::drawSunsetIcon(cv, 212, 332, S6_BLUE);

    // ---------------- RIGHT 4 LIMB CARDS (x=236..588 full; rows 2-3 hug notch at x=570) ----------------
    const int rx = 236, rwFull = 352, rwNotch = 334;
    for (int i = 0; i < 4; ++i) {
        int y = 44 + i * 52;
        bool hugsNotch = (y + 46 > 158 && y < 230); // rows 2 & 3
        int rowW = hugsNotch ? rwNotch : rwFull;
        uint16_t accent = (i == 0) ? S6_BLUE : (i == 1) ? S6_RED : (i == 2) ? S6_GREEN : S6_BLACK;
        cv.drawRoundRect(rx, y, rowW, 46, 6, S6_BLACK);
        cv.fillRect(rx + 1, y + 4, 6, 38, accent);

        // Category icon
        if (i == 0)      GfxWidgets::drawMoonPhase(cv, rx + 20, y + 23, 8, p.moon_phase, false);
        else if (i == 1) GfxWidgets::drawStarIcon(cv, rx + 20, y + 23, 8, S6_RED);
        else if (i == 2) GfxWidgets::drawDualRingsIcon(cv, rx + 20, y + 23, S6_GREEN, S6_BLUE);
        else             GfxWidgets::drawBalanceTileIcon(cv, rx + 20, y + 23, S6_BLACK);

        int lblId = DEV_LABEL + 1 + i; // तिथी, नक्षत्र, योग, करण
        int lw = drawId(cv, rx + 36, y + 9, lblId, false, accent);

        if (i < 3) {
            int valId = (i == 0) ? idTithi(p) : (i == 1) ? (DEV_NAK + p.nak_idx) : (DEV_YOGA + p.yoga_idx);
            drawId(cv, rx + 36 + lw + 8, y + 3, valId, true, S6_BLACK);

            const char* end = (i == 0) ? p.tithi_end : (i == 1) ? p.nak_end : p.yoga_end;
            if (end[0] == 'F') {
                drawId(cv, rx + rowW - 8, y + 9, DEV_LABEL + 15, false, S6_BLUE, 2); // दिवसभर
            } else if (end[0]) {
                cv.setFont(&fonts::FreeSansBold9pt7b);
                cv.setTextDatum(middle_right);
                cv.setTextColor(S6_BLUE);
                cv.drawString(end, rx + rowW - 8, y + 23);
                int ew = cv.textWidth(end);
                GfxWidgets::drawArrowIcon(cv, rx + rowW - 18 - ew, y + 23, 2, S6_BLUE);
            }
        } else {
            // Row 3: Karana (SM) + Moon Rashi (SM) + Sun Rashi (SM) inside x=236..570
            drawId(cv, rx + 36 + lw + 6, y + 9, DEV_KARANA + p.karana_idx, false, S6_BLACK);
            GfxWidgets::drawMoonPhase(cv, 382, y + 23, 7, p.moon_phase, false);
            drawId(cv, 394, y + 9, DEV_RASHI + p.moon_rashi_idx, false, S6_BLUE);
            cv.fillCircle(476, y + 23, 6, S6_YELLOW);
            cv.drawCircle(476, y + 23, 6, S6_RED);
            drawId(cv, 487, y + 9, DEV_RASHI + p.sun_rashi_idx, false, S6_RED);
        }
    }

    // ---------------- DUAL MUHURTA CARDS (y=252..300, full width 236..588) ----------------
    cv.drawRoundRect(rx, 252, 172, 48, 8, S6_GREEN);
    cv.drawRoundRect(rx + 1, 253, 170, 46, 7, S6_GREEN);
    cv.fillCircle(rx + 14, 265, 5, S6_GREEN);
    drawId(cv, rx + 24, 251, DEV_LABEL + 7, false, S6_GREEN); // अभिजित
    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_BLACK);
    cv.drawString(p.abhijit_str, rx + 86, 286);

    cv.drawRoundRect(416, 252, 172, 48, 8, S6_RED);
    cv.drawRoundRect(417, 253, 170, 46, 7, S6_RED);
    cv.fillCircle(430, 265, 5, S6_RED);
    drawId(cv, 440, 251, DEV_LABEL + 8, false, S6_RED); // राहुकाल
    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_RED);
    cv.drawString(p.rahu_str, 502, 286);

    // ---------------- BOTTOM INFO BAR (y=306..354, full width 236..588, pure Devanagari) ----------------
    cv.fillRoundRect(rx, 306, rwFull, 48, 8, S6_YELLOW);
    cv.drawRoundRect(rx, 306, rwFull, 48, 8, S6_BLACK);
    {
        int idDay  = state.panchang_day_offset ? (DEV_LABEL + 11) : (DEV_LABEL + 10); // उद्या / आज
        int idVara = DEV_VARA + p.vara_idx;
        int idMR   = DEV_RASHI + p.moon_rashi_idx;
        int idSR   = DEV_RASHI + p.sun_rashi_idx;
        int totalW = widthOf(idDay, false) + 14 + widthOf(idVara, false) + 28 + widthOf(idMR, false) + 28 + widthOf(idSR, false);
        int x = rx + (rwFull - totalW) / 2;
        x += drawId(cv, x, 316, idDay, false, S6_BLACK);
        cv.fillCircle(x + 7, 330, 2, S6_BLACK);
        x += 14;
        x += drawId(cv, x, 316, idVara, false, S6_BLUE);
        GfxWidgets::drawMoonPhase(cv, x + 15, 330, 7, p.moon_phase, false);
        x += 28;
        x += drawId(cv, x, 316, idMR, false, S6_BLACK);
        cv.fillCircle(x + 15, 330, 6, S6_YELLOW);
        cv.drawCircle(x + 15, 330, 6, S6_RED);
        x += 28;
        drawId(cv, x, 316, idSR, false, S6_RED);
    }

    GfxWidgets::drawAppDock(cv, AppView::PANCHANG, state.panchang_day_offset ? "Today" : "Tomorrow");
}
