#include "ui_renderer.h"
#include "gfx_widgets.h"
#include "panchang.h"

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

    // Moon phase disc + English date + Tithi, grouped on the left
    GfxWidgets::drawMoonPhase(cv, 22, 18, 8, p.moon_phase, true);
    cv.drawCircle(22, 18, 9, S6_WHITE);
    char dateBuf[24];
    snprintf(dateBuf, sizeof(dateBuf), "%s %02d %s",
             WEEKDAYS_SHORT[constrain(nowTm.tm_wday, 0, 6)], nowTm.tm_mday,
             MONTHS_SHORT[constrain(nowTm.tm_mon, 0, 11)]);
    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(middle_left);
    cv.setTextColor(S6_WHITE);
    cv.drawString(dateBuf, 38, 18);
    cv.drawFastVLine(128, 9, 18, S6_WHITE);
    cv.setFont(&fonts::DejaVu12);
    cv.setTextColor(S6_YELLOW);
    cv.drawString(p.header_short, 137, 18);

    // Onboard SHT40 indoor climate (offline)
    if (state.sht.valid) {
        const int ix = 338;
        GfxWidgets::drawHomeIcon(cv, ix, 9, S6_YELLOW);
        GfxWidgets::drawTempString(cv, ix + 20, 18, state.sht.temp_c, false, false,
                                   &fonts::FreeSansBold9pt7b, S6_WHITE, middle_left);
        GfxWidgets::drawDropletIcon(cv, ix + 70, 10, S6_BLUE);
        char hBuf[12];
        snprintf(hBuf, sizeof(hBuf), "%.0f%%", state.sht.humidity);
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_WHITE);
        cv.drawString(hBuf, ix + 82, 18);
    }

    GfxWidgets::drawWifiIcon(cv, 498, 10, state.wifi_connected, state.wifi_configured);
    GfxWidgets::drawBatteryIcon(cv, 532, 11, state.battery_pct >= 0 ? state.battery_pct : 50,
                                state.usb_powered);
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
    cv.drawFastVLine(254, 42, SCREEN_H - 80, S6_BLACK);

    // ---------------- LEFT COLUMN: CLOCK + CONCENTRIC PROGRESS RINGS ----------------
    if (cfg.clock_style == ClockStyle::ANALOG_FACE) {
        GfxWidgets::drawAnalogClock(cv, 62, 92, 42, nowTm.tm_hour, nowTm.tm_min);
        char hm[12], ap[4];
        formatTimeStr(nowTm, cfg.use_24h, hm, sizeof(hm), ap);
        cv.setFont(&fonts::FreeSansBold18pt7b);
        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_BLACK);
        cv.drawString(hm, 114, 88);
        if (ap[0]) {
            cv.setFont(&fonts::DejaVu12);
            cv.setTextColor(S6_BLUE);
            cv.drawString(ap, 116, 114);
        }
    } else {
        char hm[12], ap[4];
        formatTimeStr(nowTm, cfg.use_24h, hm, sizeof(hm), ap);
        cv.setFont(&fonts::FreeSansBold24pt7b);
        cv.setTextSize(1);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_BLACK);
        cv.drawString(hm, 126, 78);
        if (ap[0]) {
            cv.setFont(&fonts::FreeSansBold9pt7b);
            cv.setTextColor(S6_RED);
            cv.drawString(ap, 224, 82);
        }
    }

    // Concentric Progress Rings (Outer=Year Blue, Mid=Months Green, Inner=Month Days Red)
    GfxWidgets::drawConcentricYearRings(cv, 100, 232, 80, yearPct, monthPct, dayPct, doy, diy);

    // Minimalist color-dot numeric legend right beside rings (minimal words!)
    const int lx = 190;
    const int ly = 176;
    char lbuf[20];
    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(middle_left);

    // Year (Blue)
    cv.fillCircle(lx, ly, 5, S6_BLUE);
    cv.drawCircle(lx, ly, 5, S6_BLACK);
    snprintf(lbuf, sizeof(lbuf), "%d%%", (int)roundf(yearPct));
    cv.setTextColor(S6_BLUE);
    cv.drawString(lbuf, lx + 10, ly);

    // Months (Green)
    cv.fillCircle(lx, ly + 30, 5, S6_GREEN);
    cv.drawCircle(lx, ly + 30, 5, S6_BLACK);
    snprintf(lbuf, sizeof(lbuf), "%d/12", mon);
    cv.setTextColor(S6_GREEN);
    cv.drawString(lbuf, lx + 10, ly + 30);

    // Days in month (Red)
    cv.fillCircle(lx, ly + 60, 5, S6_RED);
    cv.drawCircle(lx, ly + 60, 5, S6_BLACK);
    snprintf(lbuf, sizeof(lbuf), "%d/%d", day, dim);
    cv.setTextColor(S6_RED);
    cv.drawString(lbuf, lx + 10, ly + 60);

    // Remaining days badge (Yellow pill with crisp Black text)
    cv.fillRoundRect(16, 326, 224, 28, 6, S6_YELLOW);
    cv.drawRoundRect(16, 326, 224, 28, 6, S6_BLACK);
    snprintf(lbuf, sizeof(lbuf), "+%dd  |  -%dd left", doy, rem);
    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_BLACK);
    cv.drawString(lbuf, 128, 340);

    // ---------------- RIGHT COLUMN TOP: TWO CONFIGURED CITIES WEATHER ----------------
    const int rx = 264;
    const int rw = SCREEN_W - rx - 10; // 326px
    const int cardW = (rw - 8) / 2;    // 159px each

    for (int s = 0; s < 2; ++s) {
        int cx = rx + s * (cardW + 8);
        int cy = 44;
        int ch = 104;
        cv.drawRoundRect(cx, cy, cardW, ch, 8, S6_BLACK);
        cv.fillRoundRect(cx + 1, cy + 1, cardW - 2, 22, 7, s == 0 ? S6_BLUE : S6_GREEN);

        uint8_t cityIdx = (s == 0) ? cfg.active_city_1 : cfg.active_city_2;
        const char* cityName = (cityIdx < cfg.city_count) ? cfg.cities[cityIdx].name : "City";

        cv.setFont(&fonts::DejaVu12);
        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_WHITE);
        cv.drawString(cityName, cx + 8, cy + 12);

        const CityWeather& cw = weather.slot[s];
        if (cw.valid) {
            GfxWidgets::drawWeatherIcon(cv, cx + 34, cy + 56, 38, cw.wmo_code);
            GfxWidgets::drawTempString(cv, cx + 68, cy + 52, cw.temp_c, false, false,
                                       &fonts::FreeSansBold18pt7b, S6_BLACK, middle_left);

            // Compact Hi/Lo + Raindrop %
            char tStr[16];
            snprintf(tStr, sizeof(tStr), "%.0f/%.0f", cw.temp_max, cw.temp_min);
            cv.setFont(&fonts::DejaVu12);
            cv.setTextDatum(middle_left);
            cv.setTextColor(S6_RED);
            cv.drawString(tStr, cx + 68, cy + 78);

            GfxWidgets::drawDropletIcon(cv, cx + 114, cy + 71, S6_BLUE);
            snprintf(tStr, sizeof(tStr), "%u%%", cw.precip_prob);
            cv.setTextColor(S6_BLUE);
            cv.drawString(tStr, cx + 126, cy + 78);
        } else {
            // Offline / not synced yet — clean visual placeholder
            GfxWidgets::drawWeatherIcon(cv, cx + 34, cy + 58, 36, 2);
            cv.setFont(&fonts::DejaVu12);
            cv.setTextDatum(middle_left);
            cv.setTextColor(S6_BLACK);
            cv.drawString(state.wifi_configured ? "Offline" : "No Wi-Fi", cx + 68, cy + 56);
            cv.setTextColor(S6_BLUE);
            cv.drawString("Hold B", cx + 68, cy + 76);
        }
    }

    // ---------------- RIGHT COLUMN MIDDLE: GERMAN -> ENGLISH WORD OF THE HOUR ----------------
    uint32_t hourSeed = computeHourSeed(nowTm);
    GermanWord gw;
    bool hasWord = store.loadGermanWord(hourSeed, state.dict_offset, gw);

    const int wy = 158;
    const int wh = 86;
    cv.drawRoundRect(rx, wy, rw, wh, 8, S6_BLACK);
    if (hasWord) {
        GfxWidgets::drawArticleBadge(cv, rx + 8, wy + 8, gw.article);
        cv.setFont(&fonts::FreeSansBold12pt7b);
        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_BLACK);
        cv.drawString(gw.word, rx + 78, wy + 23);

        cv.setFont(&fonts::FreeSans9pt7b);
        GfxWidgets::drawWrappedText(cv, rx + 10, wy + 44, rw - 18, 2, 18, String(gw.english), S6_BLUE);
    }

    // ---------------- RIGHT COLUMN BOTTOM: BHAGAVAD GITA OR NEWS STRIP ----------------
    const int gy = 252;
    const int gh = 104;
    cv.drawRoundRect(rx, gy, rw, gh, 8, S6_RED);

    if (cfg.dash_footer == DashboardFooterMode::NEWS_HEADLINE && news.count > 0) {
        cv.fillRoundRect(rx + 8, gy + 8, 56, 20, 4, S6_RED);
        cv.setFont(&fonts::DejaVu12);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_WHITE);
        cv.drawString(news.items[0].region, rx + 36, gy + 18);

        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_BLUE);
        cv.drawString(news.items[0].source, rx + 72, gy + 18);

        cv.setFont(&fonts::FreeSans9pt7b);
        GfxWidgets::drawWrappedText(cv, rx + 10, gy + 34, rw - 20, 3, 20, String(news.items[0].title), S6_BLACK);
    } else if (cfg.dash_footer == DashboardFooterMode::PANCHANG_SUMMARY) {
        PanchangInfo pi = Panchang::compute(nowTm, cfg.cities[cfg.active_city_1 < cfg.city_count ? cfg.active_city_1 : 0], 0);
        cv.setFont(&fonts::DejaVu12);
        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_RED);
        cv.drawString("Nakshatra", rx + 10, gy + 16);
        cv.drawString("Yoga", rx + 10, gy + 40);
        cv.drawString("Sunrise", rx + 10, gy + 64);
        cv.drawString("Sunset", rx + 170, gy + 64);
        cv.setTextColor(S6_BLACK);
        cv.drawString(pi.nakshatra, rx + 90, gy + 16);
        cv.drawString(pi.yoga, rx + 90, gy + 40);
        cv.drawString(pi.sunrise_str, rx + 90, gy + 64);
        cv.drawString(pi.sunset_str, rx + 240, gy + 64);
        if (pi.vrata[0]) {
            cv.setTextColor(S6_BLUE);
            cv.drawString(pi.vrata, rx + 10, gy + 88);
        }
    } else {
        GitaVerse gv;
        if (store.loadGitaVerse(hourSeed, state.gita_offset, gv)) {
            char ref[16];
            snprintf(ref, sizeof(ref), "BG %u.%u", gv.chapter, gv.verse);
            cv.fillRoundRect(rx + 8, gy + 7, 64, 20, 5, S6_RED);
            cv.setFont(&fonts::DejaVu12);
            cv.setTextDatum(middle_center);
            cv.setTextColor(S6_WHITE);
            cv.drawString(ref, rx + 40, gy + 17);

            // HarfBuzz-shaped crisp Devanagari first-line bitmap
            GfxWidgets::drawMonoBitmap(cv, rx + 8, gy + 30, gv.mini_w, gv.mini_h, gv.mini_bitmap, S6_BLACK);

            // Concise English essence
            cv.setFont(&fonts::DejaVu12);
            GfxWidgets::drawWrappedText(cv, rx + 8, gy + 70, rw - 16, 2, 15, gv.meaning, S6_BLUE);
            gv.clear();
        }
    }

    GfxWidgets::drawAppDock(cv, AppView::DASHBOARD, "B: Sync");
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

    // Left: Crisp Monthly Calendar Grid
    char hdr[32];
    snprintf(hdr, sizeof(hdr), "%s  %04d", MONTHS_FULL[constrain(mon - 1, 0, 11)], year);
    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextDatum(top_left);
    cv.setTextColor(S6_BLUE);
    cv.drawString(hdr, 18, 46);

    static const char* const colNames[7] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
    const int gx = 16;
    const int gy = 80;
    const int cellW = 46;
    const int cellH = 38;

    for (int c = 0; c < 7; ++c) {
        cv.fillRect(gx + c * cellW, gy, cellW - 2, 24, (c >= 5) ? S6_RED : S6_BLACK);
        cv.setFont(&fonts::DejaVu12);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_WHITE);
        cv.drawString(colNames[c], gx + c * cellW + cellW / 2 - 1, gy + 12);
    }

    // Determine weekday of the 1st of month (Monday=0 .. Sunday=6)
    struct tm first = nowTm;
    first.tm_mday = 1;
    mktime(&first);
    int startCol = (first.tm_wday + 6) % 7;

    int curCol = startCol;
    int curRow = 0;
    for (int d = 1; d <= dim; ++d) {
        int x = gx + curCol * cellW;
        int y = gy + 28 + curRow * cellH;
        bool isToday = (d == day);
        bool isWeekend = (curCol >= 5);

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

    // Right: Large Concentric Progress Rings + Visual Bar Counters
    const int ringCx = 468;
    const int ringCy = 152;
    GfxWidgets::drawConcentricYearRings(cv, ringCx, ringCy, 96, yearPct, monthPct, dayPct, doy, diy);

    // 3 Color-Coded Progress Stat Pills below rings
    const int bx = 356;
    const int bw = 228;
    char statBuf[40];

    // Elapsed vs Remaining bar
    cv.drawRoundRect(bx, 264, bw, 34, 6, S6_BLACK);
    int fillW = (int)((bw - 4) * yearPct / 100.0f);
    cv.fillRoundRect(bx + 2, 266, max(4, fillW), 30, 5, S6_BLUE);
    snprintf(statBuf, sizeof(statBuf), "Day %d   |   %d left", doy, rem);
    cv.setFont(&fonts::FreeSansBold9pt7b);
    cv.setTextDatum(middle_center);
    cv.setTextColor(fillW > bw / 2 ? S6_WHITE : S6_BLACK);
    cv.drawString(statBuf, bx + bw / 2, 281);

    // Mini legend row: Year / Month / Day %
    cv.setFont(&fonts::DejaVu12);
    cv.setTextDatum(middle_left);
    cv.fillCircle(bx + 8,  316, 5, S6_BLUE);
    snprintf(statBuf, sizeof(statBuf), "Yr %.1f%%", yearPct);
    cv.setTextColor(S6_BLUE);
    cv.drawString(statBuf, bx + 18, 316);

    cv.fillCircle(bx + 92, 316, 5, S6_GREEN);
    snprintf(statBuf, sizeof(statBuf), "Mo %d/12", mon);
    cv.setTextColor(S6_GREEN);
    cv.drawString(statBuf, bx + 102, 316);

    cv.fillCircle(bx + 166, 316, 5, S6_RED);
    snprintf(statBuf, sizeof(statBuf), "%d/%d", day, dim);
    cv.setTextColor(S6_RED);
    cv.drawString(statBuf, bx + 176, 316);

    // Week of year badge
    int weekNum = (doy - 1) / 7 + 1;
    snprintf(statBuf, sizeof(statBuf), "W%02d", weekNum);
    cv.fillRoundRect(bx + 76, 332, 76, 22, 5, S6_YELLOW);
    cv.drawRoundRect(bx + 76, 332, 76, 22, 5, S6_BLACK);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_BLACK);
    cv.drawString(statBuf, bx + 114, 343);

    GfxWidgets::drawAppDock(cv, AppView::CALENDAR, "B: Refresh");
}

// ============================================================================
// 3. WEATHER DETAIL (2 Selected Cities Side-by-Side + Onboard SHT40 Desk Bar)
// ============================================================================
void UiRenderer::renderWeather(M5Canvas& cv, const DeviceConfig& cfg,
                               const RuntimeState& state, const struct tm& nowTm,
                               const WeatherCache& weather) {
    drawTopStatusBar(cv, cfg, state, nowTm);

    const int cardW = 282;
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

        cv.setFont(&fonts::FreeSansBold12pt7b);
        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_WHITE);
        cv.drawString(cname, x + 12, y + 18);

        cv.setFont(&fonts::DejaVu12);
        cv.setTextDatum(middle_right);
        cv.setTextColor(S6_YELLOW);
        cv.drawString(cc, x + cardW - 12, y + 18);

        const CityWeather& cw = weather.slot[s];
        if (cw.valid) {
            GfxWidgets::drawWeatherIcon(cv, x + 54, y + 84, 58, cw.wmo_code);

            GfxWidgets::drawTempString(cv, x + 102, y + 76, cw.temp_c, true, true,
                                       &fonts::FreeSansBold24pt7b, S6_BLACK, middle_left);

            // Crisp Hi / Lo with geometric degree rings
            cv.setFont(&fonts::FreeSansBold9pt7b);
            cv.setTextDatum(middle_left);
            cv.setTextColor(S6_RED);
            cv.drawString("H", x + 104, y + 114);
            GfxWidgets::drawTempString(cv, x + 122, y + 114, cw.temp_max, false, false,
                                       &fonts::FreeSansBold9pt7b, S6_RED, middle_left);
            cv.setTextColor(S6_BLUE);
            cv.drawString("L", x + 178, y + 114);
            GfxWidgets::drawTempString(cv, x + 194, y + 114, cw.temp_min, false, false,
                                       &fonts::FreeSansBold9pt7b, S6_BLUE, middle_left);

            // Metrics strip with intuitive icons (Raindrop, Humidity, Wind)
            char buf[24];
            cv.drawFastHLine(x + 12, y + 134, cardW - 24, S6_BLACK);
            GfxWidgets::drawDropletIcon(cv, x + 16, y + 143, S6_BLUE);
            snprintf(buf, sizeof(buf), "%u%%", cw.precip_prob);
            cv.setFont(&fonts::FreeSansBold9pt7b);
            cv.setTextDatum(middle_left);
            cv.setTextColor(S6_BLUE);
            cv.drawString(buf, x + 32, y + 152);

            snprintf(buf, sizeof(buf), "RH %u%%", cw.humidity);
            cv.setTextColor(S6_GREEN);
            cv.drawString(buf, x + 92, y + 152);

            GfxWidgets::drawWindIcon(cv, x + 174, y + 144, S6_BLACK);
            snprintf(buf, sizeof(buf), "%.0f", cw.wind_kmh);
            cv.setTextColor(S6_BLACK);
            cv.drawString(buf, x + 196, y + 152);

            // 4-slot Day Timeline (06h / 12h / 18h / 22h) with mini weather icons
            cv.drawFastHLine(x + 12, y + 170, cardW - 24, S6_BLACK);
            int subW = (cardW - 16) / 4;
            for (int k = 0; k < 4; ++k) {
                int sx = x + 8 + k * subW + subW / 2;
                cv.setFont(&fonts::DejaVu12);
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
            cv.drawString("No Forecast Yet", x + cardW / 2, y + 176);
            cv.setFont(&fonts::DejaVu12);
            cv.setTextColor(S6_BLACK);
            cv.drawString("Press B to Sync or Hold B for Setup", x + cardW / 2, y + 204);
        }
    }

    // Bottom Indoor Desk SHT40 Sensor Panel (works 100% offline!)
    const int iy = 302;
    cv.fillRoundRect(14, iy, SCREEN_W - 28, 54, 8, S6_YELLOW);
    cv.drawRoundRect(14, iy, SCREEN_W - 28, 54, 8, S6_BLACK);

    GfxWidgets::drawHomeIcon(cv, 28, iy + 19, S6_BLACK);
    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextDatum(middle_left);
    cv.setTextColor(S6_BLACK);
    cv.drawString("DESK", 52, iy + 27);

    if (state.sht.valid) {
        GfxWidgets::drawThermometerIcon(cv, 152, iy + 18, S6_RED);
        GfxWidgets::drawTempString(cv, 172, iy + 27, state.sht.temp_c, true, true,
                                   &fonts::FreeSansBold18pt7b, S6_BLACK, middle_left);

        GfxWidgets::drawDropletIcon(cv, 312, iy + 19, S6_BLUE);
        char sbuf[20];
        snprintf(sbuf, sizeof(sbuf), "%.0f%% RH", state.sht.humidity);
        cv.setFont(&fonts::FreeSansBold18pt7b);
        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_BLUE);
        cv.drawString(sbuf, 332, iy + 27);
    } else {
        cv.setFont(&fonts::FreeSans9pt7b);
        cv.drawString("SHT40 offline", 160, iy + 27);
    }

    if (strlen(weather.updated_str) > 0) {
        char ub[24];
        snprintf(ub, sizeof(ub), "Sync %s", weather.updated_str);
        cv.setFont(&fonts::DejaVu12);
        cv.setTextDatum(middle_right);
        cv.setTextColor(S6_BLACK);
        cv.drawString(ub, SCREEN_W - 26, iy + 27);
    }

    GfxWidgets::drawAppDock(cv, AppView::WEATHER, "B: Next Pair");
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

    // Header strip
    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextDatum(middle_left);
    cv.setTextColor(S6_RED);
    cv.drawString("HEADLINES", 16, 52);

    char pbuf[32];
    snprintf(pbuf, sizeof(pbuf), "%u / %u  %s", page + 1, totalPages,
             strlen(news.updated_str) ? news.updated_str : "Offline");
    cv.setFont(&fonts::DejaVu12);
    cv.setTextDatum(middle_right);
    cv.setTextColor(S6_BLUE);
    cv.drawString(pbuf, SCREEN_W - 16, 52);
    cv.drawFastHLine(16, 66, SCREEN_W - 32, S6_BLACK);

    if (news.count == 0) {
        cv.setFont(&fonts::FreeSansBold12pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_BLACK);
        cv.drawString("No Cached News Headlines", SCREEN_W / 2, 185);
        cv.setFont(&fonts::DejaVu12);
        cv.setTextColor(S6_BLUE);
        cv.drawString("Connect Wi-Fi (Hold B) to fetch India & Germany RSS feeds", SCREEN_W / 2, 218);
    } else {
        int y = 76;
        for (uint8_t i = 0; i < perPage; ++i) {
            uint8_t idx = page * perPage + i;
            if (idx >= news.count) break;
            const NewsItem& item = news.items[idx];

            // Color-coded region badge (IN = Green, DE = Black+Yellow, other = Blue)
            uint16_t bg = S6_BLUE;
            uint16_t fg = S6_WHITE;
            if (strcmp(item.region, "IN") == 0) { bg = S6_GREEN; fg = S6_WHITE; }
            else if (strcmp(item.region, "DE") == 0) { bg = S6_YELLOW; fg = S6_BLACK; }

            cv.fillRoundRect(16, y + 4, 42, 22, 5, bg);
            cv.drawRoundRect(16, y + 4, 42, 22, 5, S6_BLACK);
            cv.setFont(&fonts::DejaVu12);
            cv.setTextDatum(middle_center);
            cv.setTextColor(fg);
            cv.drawString(item.region, 37, y + 15);

            // Source pill
            cv.setTextDatum(middle_left);
            cv.setTextColor(S6_BLUE);
            cv.drawString(item.source, 66, y + 15);

            // Headline (max 2 clean lines)
            cv.setFont(&fonts::FreeSans9pt7b);
            GfxWidgets::drawWrappedText(cv, 66, y + 27, SCREEN_W - 84, 2, 19, String(item.title), S6_BLACK);

            y += 71;
            if (i < perPage - 1) {
                cv.drawFastHLine(16, y - 4, SCREEN_W - 32, S6_BLACK);
            }
        }
    }

    GfxWidgets::drawAppDock(cv, AppView::NEWS, "B: Next Page");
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

    // Subtle German tricolor stripe graphic on top-left (Black / Red / Yellow)
    cv.fillRect(20, 48, 28, 6, S6_BLACK);
    cv.fillRect(20, 54, 28, 6, S6_RED);
    cv.fillRect(20, 60, 28, 6, S6_YELLOW);
    cv.drawRect(20, 48, 28, 18, S6_BLACK);

    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextDatum(middle_left);
    cv.setTextColor(S6_BLUE);
    cv.drawString("DE  ->  EN", 58, 57);

    if (ok) {
        char idxBuf[20];
        snprintf(idxBuf, sizeof(idxBuf), "#%u / %u", gw.index + 1, gw.total);
        cv.setFont(&fonts::DejaVu12);
        cv.setTextDatum(middle_right);
        cv.setTextColor(S6_BLACK);
        cv.drawString(idxBuf, SCREEN_W - 20, 57);

        // Main Word Card
        cv.drawRoundRect(20, 80, SCREEN_W - 40, 144, 12, S6_BLACK);
        cv.drawRoundRect(21, 81, SCREEN_W - 42, 142, 11, S6_BLACK);

        // Color-coded article / POS badge (Blue=der, Red=die, Green=das, Yellow=verb/adj)
        GfxWidgets::drawArticleBadge(cv, 36, 98, gw.article);

        cv.setFont(&fonts::FreeSansBold24pt7b);
        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_BLACK);
        cv.drawString(gw.word, 112, 114);

        cv.drawFastHLine(36, 148, SCREEN_W - 72, S6_BLUE);

        // English Meaning
        cv.setFont(&fonts::FreeSansBold12pt7b);
        GfxWidgets::drawWrappedText(cv, 36, 162, SCREEN_W - 72, 2, 26, String(gw.english), S6_BLUE);

        // Example Sentence Box
        cv.fillRoundRect(20, 238, SCREEN_W - 40, 112, 10, S6_WHITE);
        cv.drawRoundRect(20, 238, SCREEN_W - 40, 112, 10, S6_GREEN);
        cv.fillRect(20, 238, 8, 112, S6_GREEN);

        cv.setFont(&fonts::FreeSansBold9pt7b);
        GfxWidgets::drawWrappedText(cv, 40, 250, SCREEN_W - 76, 2, 22, String(gw.example_de), S6_BLACK);

        cv.setFont(&fonts::FreeSans9pt7b);
        GfxWidgets::drawWrappedText(cv, 40, 298, SCREEN_W - 76, 2, 20, String(gw.example_en), S6_RED);
    } else {
        cv.setFont(&fonts::FreeSansBold12pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_RED);
        cv.drawString("Upload LittleFS data (pio run -t uploadfs)", SCREEN_W / 2, 195);
    }

    GfxWidgets::drawAppDock(cv, AppView::DICTIONARY, "B: Next Word");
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

    // Ornate double Spectra 6 border
    cv.drawRoundRect(14, 42, SCREEN_W - 28, SCREEN_H - 80, 10, S6_RED);
    cv.drawRoundRect(18, 46, SCREEN_W - 36, SCREEN_H - 88, 8, S6_BLACK);

    if (ok) {
        // Chapter & Verse Pill
        char ref[36];
        snprintf(ref, sizeof(ref), "BHAGAVAD GITA   %u . %u", gv.chapter, gv.verse);
        cv.fillRoundRect(SCREEN_W / 2 - 120, 54, 240, 28, 14, S6_RED);
        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_WHITE);
        cv.drawString(ref, SCREEN_W / 2, 68);

        // Crisp HarfBuzz-Shaped Devanagari Shloka Bitmap (centered!)
        int bx = (SCREEN_W - (int)gv.full_w) / 2;
        int by = 92;
        GfxWidgets::drawMonoBitmap(cv, max(26, bx), by, gv.full_w, gv.full_h, gv.full_bitmap, S6_BLACK);

        // Stylized Lotus Divider
        int divY = min(216, by + (int)gv.full_h + 14);
        GfxWidgets::drawLotusDivider(cv, SCREEN_W / 2, divY, SCREEN_W - 96);

        // English Meaning
        cv.setFont(&fonts::FreeSans9pt7b);
        GfxWidgets::drawWrappedText(cv, 32, divY + 16, SCREEN_W - 64, 5, 22, gv.meaning, S6_BLUE);

        gv.clear();
    } else {
        cv.setFont(&fonts::FreeSansBold12pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_RED);
        cv.drawString("Gita pack missing (upload LittleFS)", SCREEN_W / 2, 195);
    }

    GfxWidgets::drawAppDock(cv, AppView::GITA, "B: Next Verse");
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
        cv.setFont(&fonts::FreeSans9pt7b);
        cv.setTextColor(S6_BLACK);
        cv.drawString("Send photos via Bluetooth (BLE), Web Portal, or SD", SCREEN_W / 2, 190);
        GfxWidgets::drawAppDock(cv, AppView::PHOTO, "B: BLE Photo");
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

    // Full-bleed edge-to-edge Spectra 6 artwork (zero clutter!)
    store.renderPhotoToCanvas(cv, photos[idx]);

    // Tiny unobtrusive corner badge showing photo index + BLE hint
    char tag[24];
    snprintf(tag, sizeof(tag), "%u/%u", (unsigned)(idx + 1), (unsigned)photos.size());
    cv.fillRoundRect(SCREEN_W - 58, SCREEN_H - 26, 50, 20, 6, S6_WHITE);
    cv.drawRoundRect(SCREEN_W - 58, SCREEN_H - 26, 50, 20, 6, S6_BLACK);
    cv.setFont(&fonts::DejaVu12);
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
    GfxWidgets::drawSoundWaveIcon(cv, 125, 168, 56, state.radio_playing);

    // Status pill under icon
    cv.fillRoundRect(46, 246, 160, 32, 8, state.radio_playing ? S6_GREEN : S6_RED);
    cv.drawRoundRect(46, 246, 160, 32, 8, S6_BLACK);
    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_WHITE);
    cv.drawString(state.radio_playing ? "ON AIR" : "STOPPED", 126, 262);

    // 10-segment visual Volume Bar
    int bars = map(cfg.volume, 0, 255, 1, 10);
    for (int i = 0; i < 10; ++i) {
        int bx = 46 + i * 16;
        int bh = 10 + i * 2;
        uint16_t col = (i < bars) ? (i >= 8 ? S6_RED : S6_BLUE) : S6_WHITE;
        cv.fillRect(bx, 318 - bh, 12, bh, col);
        cv.drawRect(bx, 318 - bh, 12, bh, S6_BLACK);
    }

    // Right: Station List (Highlight active station in Yellow)
    cv.drawFastVLine(238, 46, SCREEN_H - 86, S6_BLACK);
    int y = 50;
    for (uint8_t i = 0; i < cfg.radio_count && i < 6; ++i) {
        bool active = (i == cfg.active_radio_idx);
        if (active) {
            cv.fillRoundRect(252, y, SCREEN_W - 268, 44, 8, S6_YELLOW);
            cv.drawRoundRect(252, y, SCREEN_W - 268, 44, 8, S6_BLACK);
            cv.drawRoundRect(253, y + 1, SCREEN_W - 270, 42, 7, S6_BLACK);
        } else {
            cv.drawRoundRect(252, y, SCREEN_W - 268, 44, 8, S6_BLACK);
        }

        // Region pill
        cv.fillRoundRect(262, y + 11, 46, 22, 5, active ? S6_BLUE : S6_BLACK);
        cv.setFont(&fonts::DejaVu12);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_WHITE);
        cv.drawString(cfg.radio_stations[i].region, 285, y + 22);

        cv.setFont(&fonts::FreeSansBold9pt7b);
        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_BLACK);
        cv.drawString(cfg.radio_stations[i].name, 318, y + 22);

        y += 50;
    }

    GfxWidgets::drawAppDock(cv, AppView::RADIO,
                            state.radio_playing ? "B: Stop  A/C: Vol" : "B: Play / Next");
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
        cv.setFont(&fonts::FreeSansBold12pt7b);
        cv.setTextDatum(middle_center);
        cv.setTextColor(S6_BLACK);
        cv.drawString(state.portal_url, 430, 148);

        cv.setFont(&fonts::FreeSans9pt7b);
        cv.setTextDatum(top_left);
        cv.setTextColor(S6_BLUE);
        cv.drawString("Also: http://m5desk.local", 292, 186);
        cv.setTextColor(S6_BLACK);
        cv.drawString("- Select 2 Active Cities", 292, 222);
        cv.drawString("- News, Radio & Clock Style", 292, 246);
        cv.drawString("- Upload Spectra 6 Photos", 292, 270);
    }

    cv.setFont(&fonts::DejaVu12);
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
    cv.setTextDatum(middle_center);
    cv.drawString(state.ble_device_name, 406, 143);

    cv.setFont(&fonts::FreeSans9pt7b);
    cv.setTextDatum(top_left);
    cv.setTextColor(S6_BLUE);
    cv.drawString("1. Open web/ble_photo_uploader.html", 248, 186);
    cv.drawString("   in Chrome (Android / Desktop)", 248, 210);
    cv.setTextColor(S6_GREEN);
    cv.drawString("2. Pick Photo -> Connect -> Send", 248, 244);

    cv.setTextColor(S6_BLACK);
    cv.drawString(state.ble_status, 248, 286);

    cv.setFont(&fonts::DejaVu12);
    cv.setTextDatum(middle_center);
    cv.setTextColor(S6_RED);
    cv.drawString("Press any button to return to Photo Frame", SCREEN_W / 2, SCREEN_H - 18);
}

// ============================================================================
// PANCHANGAM VIEW (Maharashtra, Primary City)
// ============================================================================
void UiRenderer::renderPanchang(M5Canvas& cv, const DeviceConfig& cfg,
                                const RuntimeState& state, const struct tm& nowTm) {
    drawTopStatusBar(cv, cfg, state, nowTm);
    PanchangInfo p = Panchang::compute(nowTm, cfg.cities[cfg.active_city_1 < cfg.city_count ? cfg.active_city_1 : 0],
                                       state.panchang_day_offset);
    char buf[48];

    // Left card
    cv.fillRoundRect(14, 46, 216, 24, 6, S6_RED);
    snprintf(buf, sizeof(buf), "PANCHANG  %s (%s)", p.city_name, p.city_cc);
    cv.setFont(&fonts::DejaVu12);
    cv.setTextDatum(middle_left);
    cv.setTextColor(S6_WHITE);
    cv.drawString(buf, 22, 58);
    cv.drawRoundRect(14, 70, 216, 280, 6, S6_BLACK);
    GfxWidgets::drawMoonPhase(cv, 122, 118, 36, p.moon_phase, false);
    cv.setTextDatum(middle_center);
    cv.setFont(&fonts::FreeSansBold12pt7b);
    cv.setTextColor(S6_BLACK);
    cv.drawString(p.masa_en, 122, 176);
    cv.setFont(&fonts::DejaVu12);
    snprintf(buf, sizeof(buf), "%s %s", p.paksha, p.tithi_name);
    cv.setTextColor(S6_RED);
    cv.drawString(buf, 122, 200);
    snprintf(buf, sizeof(buf), "Shaka %d  %s", p.shaka_year, p.samvatsara);
    cv.setTextColor(S6_BLUE);
    cv.drawString(buf, 122, 222);
    cv.setTextColor(S6_BLACK);
    cv.drawString(p.vrata[0] ? p.vrata : p.ritu, 122, 246);

    // Daylight bar (sunrise -> sunset) with Abhijit (green) and Rahu Kaal (red)
    const int bx = 28, bw = 188, by = 290;
    float span = p.sunset_hr - p.sunrise_hr;
    if (span < 1) span = 12;
    cv.fillRect(bx, by, bw, 14, S6_YELLOW);
    int a0 = bx + (int)((p.abhijit_start - p.sunrise_hr) / span * bw);
    int a1 = bx + (int)((p.abhijit_end - p.sunrise_hr) / span * bw);
    int r0 = bx + (int)((p.rahu_start - p.sunrise_hr) / span * bw);
    int r1 = bx + (int)((p.rahu_end - p.sunrise_hr) / span * bw);
    cv.fillRect(a0, by, max(2, a1 - a0), 14, S6_GREEN);
    cv.fillRect(r0, by, max(2, r1 - r0), 14, S6_RED);
    cv.drawRect(bx, by, bw, 14, S6_BLACK);
    cv.setTextDatum(middle_left);
    cv.setTextColor(S6_BLACK);
    cv.drawString(p.sunrise_str, bx, by + 30);
    cv.setTextDatum(middle_right);
    cv.drawString(p.sunset_str, bx + bw, by + 30);

    // Right cards
    struct Row { const char* label; const char* val; const char* end; uint16_t col; };
    char tl[40]; snprintf(tl, sizeof(tl), "%s", p.tithi_name);
    Row rows[4] = {
        {"Tithi", tl, p.tithi_end, S6_RED},
        {"Nakshatra", p.nakshatra, p.nak_end, S6_BLUE},
        {"Yoga", p.yoga, p.yoga_end, S6_GREEN},
        {"Karana", p.karana, "", S6_BLACK},
    };
    for (int i = 0; i < 4; i++) {
        int y = 46 + i * 52;
        cv.drawRoundRect(242, y, 344, 46, 6, S6_BLACK);
        cv.fillRect(243, y + 6, 5, 34, rows[i].col);
        cv.setFont(&fonts::DejaVu12);
        cv.setTextDatum(middle_left);
        cv.setTextColor(S6_BLACK);
        cv.drawString(rows[i].label, 256, y + 13);
        cv.setFont(&fonts::FreeSansBold12pt7b);
        cv.drawString(rows[i].val, 256, y + 32);
        if (rows[i].end[0]) {
            cv.setFont(&fonts::DejaVu12);
            cv.setTextDatum(middle_right);
            cv.setTextColor(S6_BLUE);
            snprintf(buf, sizeof(buf), "upto %s", rows[i].end);
            cv.drawString(buf, 576, y + 23);
        }
    }
    cv.drawRoundRect(242, 254, 168, 40, 6, S6_BLACK);
    cv.drawRoundRect(418, 254, 168, 40, 6, S6_BLACK);
    cv.setFont(&fonts::DejaVu12);
    cv.setTextDatum(middle_left);
    cv.setTextColor(S6_GREEN);
    cv.drawString("Abhijit", 252, 266);
    cv.setTextColor(S6_RED);
    cv.drawString("Rahu Kaal", 428, 266);
    cv.setTextColor(S6_BLACK);
    cv.drawString(p.abhijit_str, 252, 284);
    cv.drawString(p.rahu_str, 428, 284);
    cv.fillRoundRect(242, 302, 344, 28, 6, S6_YELLOW);
    cv.setTextDatum(middle_center);
    snprintf(buf, sizeof(buf), "%s  |  Moon %s  Sun %s",
             state.panchang_day_offset ? "+1 DAY" : "TODAY", p.moon_rashi, p.sun_rashi);
    cv.drawString(buf, 414, 316);

    GfxWidgets::drawAppDock(cv, AppView::PANCHANG, state.panchang_day_offset ? "B: Today" : "B: Tomorrow");
}
