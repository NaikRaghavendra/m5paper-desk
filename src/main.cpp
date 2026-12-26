#include <Arduino.h>
#include <M5Unified.h>
#include <WiFi.h>

#include "app_types.h"
#include "ble_photo.h"
#include "config_manager.h"
#include "content_store.h"
#include "display_guard.h"
#include "hw_manager.h"
#include "net_sync.h"
#include "radio_player.h"
#include "ui_renderer.h"
#include "web_portal.h"

// ============================================================================
// Global Subsystems
// ============================================================================
static ConfigManager    g_cfgMgr;
static HwManager        g_hw;
static DisplayGuard     g_display;
static ContentStore     g_store;
static NetSync          g_net;
static WebPortal        g_portal;
static BlePhotoReceiver g_blePhoto;
static RadioPlayer      g_radio;
static UiRenderer       g_ui;

static DeviceConfig     g_cfg;
static RuntimeState     g_state;
static WeatherCache     g_weather;
static NewsCache        g_news;

// Button-settle navigation state (prevents chained 15s Spectra 6 refreshes!)
static AppView  g_renderedView     = AppView::DASHBOARD;
static bool     g_navPending       = false;
static uint32_t g_lastNavMs        = 0;
static uint32_t g_lastHoldRepeatMs = 0;
static uint32_t g_lastActivityMs   = 0;
static int      g_lastRenderedHr   = -1;

static constexpr uint32_t NAV_SETTLE_MS         = 1250;  // Commit single e-ink refresh 1.25s after last scroll step
static constexpr uint32_t NAV_HOLD_REPEAT_MS    = 320;   // Fast-scroll step rate while holding Prev/Next
static constexpr uint32_t BATTERY_IDLE_SLEEP_MS = 25000; // Enter deep sleep 25s after user finishes interacting
static constexpr uint32_t PORTAL_IDLE_EXIT_S    = 600;   // Auto-exit Config Portal after 10 min idle

// ============================================================================
// Helpers
// ============================================================================
static void refreshSensorsAndPower() {
    g_state.usb_powered = g_hw.isUsbPowered();
    g_state.battery_pct = g_hw.getBatteryPercent();
    g_state.battery_mv  = g_hw.getBatteryMv();
    // Apply slightly stronger thermal compensation when USB-C is charging the battery
    float offset = g_cfg.sht_temp_offset_c + (g_state.usb_powered ? -0.8f : 0.0f);
    g_state.sht = g_hw.readSht40(offset);
}

static void renderAndFlush(bool allowDailyClean = false) {
    refreshSensorsAndPower();
    struct tm nowTm;
    g_hw.getLocalTime(nowTm);
    uint32_t nowEp = g_hw.getEpoch();

    g_state.total_refreshes = g_cfgMgr.getTotalRefreshes();
    g_state.daily_refreshes = g_cfgMgr.getDailyRefreshes(nowTm.tm_yday);

    g_store.appendTrendSample(nowEp, g_state.sht, (int8_t)g_state.battery_pct, g_state.usb_powered);

    g_ui.renderCurrentScreen(g_display.canvas(), g_cfg, g_state, nowTm, g_weather, g_news, g_store);

    bool doClean = allowDailyClean && g_display.needsDailyCleanSweep(g_cfgMgr, nowTm);
    g_display.flushCanvas(g_display.canvas(), g_cfgMgr, nowTm, nowEp, doClean);

    g_state.total_refreshes = g_cfgMgr.getTotalRefreshes();
    g_state.daily_refreshes = g_cfgMgr.getDailyRefreshes(nowTm.tm_yday);
    g_renderedView   = g_state.current_view;
    g_lastRenderedHr = nowTm.tm_hour;
    g_hw.ledsOff();
}

static void performSyncIfDue(bool forceSync = false) {
    if (!g_cfgMgr.hasWifiCredentials()) {
        g_state.wifi_connected = false;
        g_state.last_sync_ok = false;
        return;
    }
    uint32_t nowEp = g_hw.getEpoch();
    uint32_t lastSync = g_cfgMgr.getLastSyncEpoch();
    uint32_t intervalSec = (uint32_t)max((uint8_t)1, g_cfg.sync_interval_hours) * 3600UL;

    bool cacheEmpty = (!g_weather.slot[0].valid && g_news.count == 0);
    if (!forceSync && !cacheEmpty && lastSync > 0 && nowEp > lastSync && (nowEp - lastSync) < intervalSec) {
        g_state.last_sync_ok = true;
        return;
    }

    g_hw.setLeds(0, 120, 255, 35); // Blue pulse while burst-syncing
    bool ok = g_net.performBurstSync(g_cfgMgr, g_hw, g_store, g_cfg, g_weather, g_news, false);
    g_state.wifi_connected = ok;
    g_state.last_sync_ok = ok;
    g_hw.ledsOff();
}

static void enterConfigPortal(bool forceAp = false) {
    if (g_radio.isPlaying()) g_radio.stop(g_state);
    if (g_blePhoto.isRunning()) g_blePhoto.stop();

    g_hw.playConfirmChime(g_cfg.sound_feedback);
    g_hw.setLeds(0, 200, 255, 45);
    g_portal.start(g_cfgMgr, g_store, g_hw, g_cfg, g_state, forceAp);
    g_state.overlay = OverlayMode::CONFIG_PORTAL;
    renderAndFlush(false);
    g_lastActivityMs = millis();
}

static void exitConfigPortal() {
    bool changed = g_portal.hasConfigChanged();
    bool newPhoto = g_portal.hasPhotoUploaded();
    g_portal.stop();
    g_state.overlay = OverlayMode::NONE;

    if (changed) {
        performSyncIfDue(true);
    }
    if (newPhoto) {
        g_state.current_view = AppView::PHOTO;
        g_cfgMgr.setLastView(g_state.current_view);
    }
    renderAndFlush(false);
    g_lastActivityMs = millis();
}

static void enterBlePhotoMode() {
    if (g_radio.isPlaying()) g_radio.stop(g_state);
    if (g_portal.isRunning()) g_portal.stop();
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);

    String devName = "M5PaperDesk-" + g_cfgMgr.getDeviceSuffix();
    if (g_blePhoto.start(devName, g_store, g_state)) {
        g_state.overlay = OverlayMode::BLE_PHOTO_RX;
        g_hw.setLeds(0, 80, 255, 45);
        renderAndFlush(false);
        g_lastActivityMs = millis();
    }
}

static void exitBlePhotoMode() {
    g_blePhoto.stop();
    g_state.overlay = OverlayMode::NONE;
    g_state.current_view = AppView::PHOTO;
    g_cfgMgr.setLastView(g_state.current_view);
    renderAndFlush(false);
    g_lastActivityMs = millis();
}

static void toggleRadioPlayback() {
    if (g_cfg.radio_count == 0) return;

    if (g_radio.isPlaying()) {
        g_radio.stop(g_state);
        g_net.disconnectWifi();
        g_state.wifi_connected = false;
        g_hw.playTick(g_cfg.sound_feedback, 1400, 40);
        renderAndFlush(false);
        return;
    }

    if (!g_cfgMgr.hasWifiCredentials()) {
        strncpy(g_state.radio_status, "Configure Wi-Fi first", sizeof(g_state.radio_status) - 1);
        renderAndFlush(false);
        return;
    }

    g_hw.setLeds(0, 220, 220, 45);
    bool wifiOk = g_net.connectWifi(g_cfgMgr.getWifiSsid(), g_cfgMgr.getWifiPassword(), 10000);
    g_state.wifi_connected = wifiOk;
    if (!wifiOk) {
        strncpy(g_state.radio_status, "Wi-Fi unreachable", sizeof(g_state.radio_status) - 1);
        g_hw.ledsOff();
        renderAndFlush(false);
        return;
    }

    const RadioStationConfig& st = g_cfg.radio_stations[g_cfg.active_radio_idx % g_cfg.radio_count];
    bool ok = g_radio.startStation(st, g_cfg.volume, g_state);
    if (!ok) {
        g_net.disconnectWifi();
        g_state.wifi_connected = false;
    }
    renderAndFlush(false);
}

static void triggerDailyArtGeneration() {
    g_state.daily_art_err[0] = '\0';
    if (!g_cfgMgr.hasWifiCredentials()) {
        snprintf(g_state.daily_art_err, sizeof(g_state.daily_art_err), "Set Wi-Fi in Setup");
        return;
    }
    g_hw.setLeds(255, 210, 0, 45); // Gold while generating
    bool artOk = false;
    if (g_net.connectWifi(g_cfgMgr.getWifiSsid(), g_cfgMgr.getWifiPassword(), 10000)) {
        g_state.wifi_connected = true;
        struct tm nowTm;
        g_hw.getLocalTime(nowTm);
        artOk = g_net.fetchDailyArtIfDue(g_cfgMgr, g_hw, g_store, g_cfg, nowTm, true,
                                         g_state.daily_art_err, sizeof(g_state.daily_art_err));
        g_net.disconnectWifi();
        g_state.wifi_connected = false;
    } else {
        snprintf(g_state.daily_art_err, sizeof(g_state.daily_art_err), "Wi-Fi connect failed");
    }
    if (artOk) {
        g_state.daily_art_offset = 0;
        g_hw.setLeds(0, 230, 60, 55); // Green = freshly generated!
        g_hw.playConfirmChime(g_cfg.sound_feedback);
        delay(450);
    } else {
        if (g_state.daily_art_err[0] == '\0') {
            snprintf(g_state.daily_art_err, sizeof(g_state.daily_art_err), "Generation failed");
        }
        g_hw.setLeds(255, 20, 20, 55); // Red = failed (showing cached)
        g_hw.playTick(g_cfg.sound_feedback, 450, 90);
        delay(600);
    }
    g_hw.ledsOff();
}

static void handleActionButtonShort() {
    g_lastActivityMs = millis();
    g_hw.playTick(g_cfg.sound_feedback, 2400, 28);

    switch (g_state.current_view) {
        case AppView::DASHBOARD:
            performSyncIfDue(true);
            renderAndFlush(false);
            break;

        case AppView::CALENDAR:
            renderAndFlush(false);
            break;

        case AppView::PANCHANG:
            g_state.panchang_day_offset = (g_state.panchang_day_offset + 1) % 2;
            g_cfgMgr.setPanchangDayOffset(g_state.panchang_day_offset);
            renderAndFlush(false);
            break;

        case AppView::WEATHER:
            // Cycle the displayed 2-city pair right from the desk!
            if (g_cfg.city_count >= 3) {
                g_cfg.active_city_1 = (g_cfg.active_city_1 + 1) % g_cfg.city_count;
                g_cfg.active_city_2 = (g_cfg.active_city_1 + 1) % g_cfg.city_count;
                g_cfgMgr.saveConfig(g_cfg);
                performSyncIfDue(true);
            } else {
                performSyncIfDue(true);
            }
            renderAndFlush(false);
            break;

        case AppView::NEWS: {
            if (g_news.count == 0) {
                performSyncIfDue(true);
                if (g_news.count > 0) {
                    g_hw.setLeds(0, 230, 60, 55);
                    g_hw.playConfirmChime(g_cfg.sound_feedback);
                } else {
                    g_hw.setLeds(255, 20, 20, 55);
                    g_hw.playTick(g_cfg.sound_feedback, 450, 90);
                }
                delay(400);
                g_hw.ledsOff();
            } else {
                uint8_t pages = max((uint8_t)1, (uint8_t)((g_news.count + 3) / 4));
                g_state.news_page = (g_state.news_page + 1) % pages;
                g_cfgMgr.setNewsPage(g_state.news_page);
            }
            renderAndFlush(false);
            break;
        }

        case AppView::DICTIONARY:
            g_state.dict_offset++;
            g_cfgMgr.setDictOffset(g_state.dict_offset);
            renderAndFlush(false);
            break;

        case AppView::GITA:
            g_state.gita_offset++;
            g_cfgMgr.setGitaOffset(g_state.gita_offset);
            renderAndFlush(false);
            break;

        case AppView::PHOTO: {
            // Double-click B enters BLE Photo Receiver; single-click cycles next photo
            g_state.photo_offset++;
            g_cfgMgr.setPhotoOffset(g_state.photo_offset);
            renderAndFlush(false);
            break;
        }

        case AppView::RADIO:
            toggleRadioPlayback();
            break;

        case AppView::TRENDS:
            g_state.trends_day_offset = (g_state.trends_day_offset + 1) % 14;
            g_cfgMgr.setTrendsDayOffset(g_state.trends_day_offset);
            renderAndFlush(false);
            break;

        case AppView::DAILY_ART: {
            struct tm nowTm;
            g_hw.getLocalTime(nowTm);
            struct tm dayTm = nowTm;
            dayTm.tm_hour = 0; dayTm.tm_min = 0; dayTm.tm_sec = 0;
            uint32_t todayStart = (uint32_t)mktime(&dayTm);
            char ymd[16];
            snprintf(ymd, sizeof(ymd), "%04d-%02d-%02d", nowTm.tm_year + 1900, nowTm.tm_mon + 1, nowTm.tm_mday);
            PhotoEntry tmp;
            uint16_t cnt = 0;
            g_store.resolveDailyArtForDay(todayStart, ymd, 0, tmp, cnt);
            if (cnt > 1) {
                g_state.daily_art_offset = (g_state.daily_art_offset + 1) % cnt;
            } else {
                triggerDailyArtGeneration();
            }
            renderAndFlush(false);
            break;
        }

        default:
            break;
    }
}

static void stepAppView(int delta) {
    int activeCount = (int)AppView::COUNT;
    int next = ((int)g_state.current_view + delta + activeCount) % activeCount;
    g_state.current_view = static_cast<AppView>(next);

    // Instant zero-refresh feedback via per-app RGB LED color + subtle audio tick.
    // Higher pitch on Home (Dashboard) makes it easy to recognize while blind-scrolling.
    g_hw.setAppPreviewLed(g_state.current_view);
    uint16_t pitch = (g_state.current_view == AppView::DASHBOARD)
                         ? 2800
                         : (delta > 0 ? 2200 : 1700);
    g_hw.playTick(g_cfg.sound_feedback, pitch, 22);
    g_navPending       = true;
    g_lastNavMs        = millis();
    g_lastHoldRepeatMs = g_lastNavMs;
    g_lastActivityMs   = g_lastNavMs;
}

static void commitPendingNavigation() {
    g_navPending = false;
    if (g_state.current_view == g_renderedView) {
        // User scrolled back onto the screen already displayed on e-ink — skip redundant refresh!
        g_hw.ledsOff();
        return;
    }
    if (g_state.current_view == AppView::TRENDS) {
        g_state.trends_day_offset = 0;
        g_cfgMgr.setTrendsDayOffset(0);
    } else if (g_state.current_view == AppView::DAILY_ART) {
        g_state.daily_art_offset = 0;
        if (g_cfg.daily_art_auto_gen) {
            triggerDailyArtGeneration();
        }
    }
    g_cfgMgr.setLastView(g_state.current_view);
    renderAndFlush(false);
}

static void maybeGoToBatteryDeepSleep() {
    if (!g_cfg.deep_sleep_on_battery) return;
    if (g_state.usb_powered) return;        // Stay awake & responsive while USB-C plugged in
    if (g_portal.isRunning()) return;       // Never sleep while Config Portal is active
    if (g_blePhoto.isRunning()) return;     // Never sleep while receiving BLE photos
    if (g_radio.isPlaying()) return;        // Never sleep while streaming radio
    if (g_navPending) return;               // Wait for user's pending navigation settle

    if (millis() - g_lastActivityMs < BATTERY_IDLE_SLEEP_MS) return;

    struct tm nowTm;
    g_hw.getLocalTime(nowTm);
    uint32_t sleepSec = g_display.secondsUntilNextRefresh(g_cfg, nowTm);
    g_hw.enterDeepSleepUntilNextRefresh(sleepSec);
}

// ============================================================================
// Setup & Main Loop
// ============================================================================
void setup() {
    Serial.begin(115200);
    delay(200);

    g_hw.begin();
    g_cfgMgr.begin();
    g_cfgMgr.loadConfig(g_cfg);
    g_hw.applyTimezone(g_cfg.tz_posix);

    const bool wokeByRtc  = g_hw.wasWokenByRtc();
    const bool wokeByBtn  = g_hw.wasWokenByButton();
    const bool isColdBoot = (!wokeByRtc && !wokeByBtn);

    g_state.boot_count      = g_cfgMgr.incrementBootCount();
    g_state.wifi_configured = g_cfgMgr.hasWifiCredentials();
    g_state.last_sync_ok    = g_state.wifi_configured && (g_cfgMgr.getLastSyncEpoch() > 0);
    g_state.has_gemini_key  = g_cfgMgr.hasGeminiApiKey();
    g_state.sd_available    = g_hw.mountSdIfInserted();
    g_state.dict_offset         = g_cfgMgr.getDictOffset();
    g_state.gita_offset         = g_cfgMgr.getGitaOffset();
    g_state.photo_offset        = g_cfgMgr.getPhotoOffset();
    g_state.news_page           = g_cfgMgr.getNewsPage();
    g_state.panchang_day_offset = g_cfgMgr.getPanchangDayOffset();
    g_state.trends_day_offset   = g_cfgMgr.getTrendsDayOffset();
    g_cfg.volume                = g_cfgMgr.getSavedVolume(g_cfg.volume);
    if (g_cfg.radio_count > 0) {
        g_cfg.active_radio_idx = g_cfgMgr.getSavedRadioIdx(g_cfg.active_radio_idx) % g_cfg.radio_count;
    }

    // Cold boot ALWAYS starts on Home Screen (Dashboard).
    // Hourly auto-refresh & deep-sleep wakes ALWAYS preserve whichever page the user switched to.
    if (isColdBoot) {
        g_state.current_view = AppView::DASHBOARD;
        g_cfgMgr.setLastView(AppView::DASHBOARD);
    } else {
        g_state.current_view = g_cfgMgr.getLastView();
        if ((int)g_state.current_view >= (int)AppView::COUNT) {
            g_state.current_view = AppView::DASHBOARD;
        }
    }
    g_renderedView = g_state.current_view;

    g_store.begin(g_state.sd_available);
    g_store.loadWeatherCache(g_weather);
    g_store.loadNewsCache(g_news);
    g_display.begin();

    refreshSensorsAndPower();

    struct tm nowTm;
    g_hw.getLocalTime(nowTm);

    // If woken by scheduled timer during Quiet Hours, or at the :30 half-hour when display refresh is 60m,
    // log trend sample silently and go straight back to sleep without flashing e-ink.
    if (wokeByRtc && (g_display.isQuietHours(g_cfg, nowTm.tm_hour) ||
                      (g_cfg.refresh_interval_min > 30 && nowTm.tm_min >= 20 && nowTm.tm_min <= 40))) {
        g_store.appendTrendSample(g_hw.getEpoch(), g_state.sht, (int8_t)g_state.battery_pct, g_state.usb_powered);
        uint32_t sleepSec = g_display.secondsUntilNextRefresh(g_cfg, nowTm);
        g_hw.enterDeepSleepUntilNextRefresh(sleepSec);
        return;
    }

    // If woken from battery deep sleep by a physical button, do NOT waste 15s redrawing the old screen!
    // Immediately apply the wake-button scroll step (or action) so rapid tapping works instantly.
    if (wokeByBtn) {
        g_lastRenderedHr = nowTm.tm_hour;
        uint64_t wakeMask = g_hw.getWakeButtonMask();
        if (wakeMask & (1ULL << PIN_BTN_A)) {
            stepAppView(+1);
        } else if (wakeMask & (1ULL << PIN_BTN_B)) {
            stepAppView(-1);
        } else if (wakeMask & (1ULL << PIN_BTN_C)) {
            // If BtnC was already released during boot, run its short action; if still held, loop() handles 2s hold
            if (digitalRead(PIN_BTN_C) == HIGH) {
                handleActionButtonShort();
            }
        }
        g_lastActivityMs = millis();
        return;
    }

    // Optional hourly auto-rotation (OFF by default so auto-refresh stays on user's chosen page)
    if (wokeByRtc && g_cfg.auto_rotate_apps) {
        int next = ((int)g_state.current_view + 1) % (int)AppView::RADIO; // skip radio in carousel
        g_state.current_view = static_cast<AppView>(next);
        g_cfgMgr.setLastView(g_state.current_view);
    }

    // Burst-sync Wi-Fi if configured & interval elapsed (fails gracefully if Wi-Fi is off!)
    performSyncIfDue(false);

    // Render and flush current screen (with daily anti-ghosting sweep when due)
    renderAndFlush(true);

    g_lastActivityMs = millis();

    // If woken purely by scheduled hourly timer on battery (no button held), sleep right away!
    if (wokeByRtc && !g_state.usb_powered && g_cfg.deep_sleep_on_battery) {
        g_hw.getLocalTime(nowTm);
        uint32_t sleepSec = g_display.secondsUntilNextRefresh(g_cfg, nowTm);
        g_hw.enterDeepSleepUntilNextRefresh(sleepSec);
    }
}

void loop() {
    M5.update();

    // 1. Handle active Configuration Portal overlay
    if (g_state.overlay == OverlayMode::CONFIG_PORTAL) {
        g_portal.loop();
        if (g_portal.consumeExitRequest() ||
            g_portal.idleSeconds() >= PORTAL_IDLE_EXIT_S ||
            M5.BtnA.wasClicked() || M5.BtnB.wasClicked() || M5.BtnC.wasClicked()) {
            exitConfigPortal();
        }
        delay(10);
        return;
    }

    // 2. Handle active BLE Photo Receiver overlay
    if (g_state.overlay == OverlayMode::BLE_PHOTO_RX) {
        g_blePhoto.loop();
        String savedName;
        if (g_blePhoto.consumePhotoReceived(savedName)) {
            g_hw.playConfirmChime(g_cfg.sound_feedback);
            strncpy(g_cfg.pinned_photo, savedName.c_str(), sizeof(g_cfg.pinned_photo) - 1);
            g_cfgMgr.saveConfig(g_cfg);
            exitBlePhotoMode();
            return;
        }
        if (M5.BtnA.wasClicked() || M5.BtnB.wasClicked() || M5.BtnC.wasClicked()) {
            exitBlePhotoMode();
            return;
        }
        delay(10);
        return;
    }

    // 3. Keep Internet Radio streaming smoothly when active
    if (g_radio.isPlaying()) {
        g_radio.loop(g_state);
    }

    // 4. Physical button layout at setRotation(3) (600x400 landscape):
    //    - Top-right inner:  Button B (G9,  M5.BtnB) -> Prev App (tap or hold to fast-scroll) / Vol- during Radio
    //    - Top-right outer:  Button A (G10, M5.BtnA) -> Next App (tap or hold to fast-scroll) / Vol+ during Radio
    //    - Right edge mid:   Button C (G1,  M5.BtnC) -> Action / Commit scroll / Dbl-click / Hold 2s Setup
    const bool radioVolMode = (g_state.current_view == AppView::RADIO && g_radio.isPlaying() && !g_navPending);

    if (M5.BtnB.wasPressed()) {
        if (radioVolMode) {
            g_cfg.volume = (uint8_t)max(20, (int)g_cfg.volume - 25);
            g_radio.setVolume(g_cfg.volume);
            g_cfgMgr.setSavedVolume(g_cfg.volume);
            g_hw.setLeds(0, 120, 255, 35);
            delay(80);
            g_hw.ledsOff();
            g_lastActivityMs = millis();
        } else {
            stepAppView(-1);
        }
    } else if (!radioVolMode && M5.BtnB.isHolding() && (millis() - g_lastHoldRepeatMs >= NAV_HOLD_REPEAT_MS)) {
        stepAppView(-1);
    }

    if (M5.BtnA.wasPressed()) {
        if (radioVolMode) {
            g_cfg.volume = (uint8_t)min(255, (int)g_cfg.volume + 25);
            g_radio.setVolume(g_cfg.volume);
            g_cfgMgr.setSavedVolume(g_cfg.volume);
            g_hw.setLeds(0, 220, 80, 35);
            delay(80);
            g_hw.ledsOff();
            g_lastActivityMs = millis();
        } else {
            stepAppView(+1);
        }
    } else if (!radioVolMode && M5.BtnA.isHolding() && (millis() - g_lastHoldRepeatMs >= NAV_HOLD_REPEAT_MS)) {
        stepAppView(+1);
    }

    // 5. Standalone Right-Edge Button C (G1, M5.BtnC):
    //    - Hold (2.0s): Enter Secure Config Portal (WPA2 AP or LAN Web UI)
    //    - Double-click: Photo -> BLE Photo RX; Radio -> Next Station
    //    - Single-click: Immediately commit pending quick-scroll, or run app's context action
    if (M5.BtnC.wasHold()) {
        g_navPending = false;
        enterConfigPortal(false);
        return;
    }
    if (M5.BtnC.wasDoubleClicked()) {
        g_navPending = false;
        if (g_state.current_view == AppView::PHOTO) {
            enterBlePhotoMode();
            return;
        } else if (g_state.current_view == AppView::RADIO && g_cfg.radio_count > 1) {
            g_cfg.active_radio_idx = (g_cfg.active_radio_idx + 1) % g_cfg.radio_count;
            g_cfgMgr.setSavedRadioIdx(g_cfg.active_radio_idx);
            g_cfgMgr.saveConfig(g_cfg);
            if (g_radio.isPlaying()) {
                g_radio.startStation(g_cfg.radio_stations[g_cfg.active_radio_idx], g_cfg.volume, g_state);
            }
            renderAndFlush(false);
            g_lastActivityMs = millis();
        } else if (g_state.current_view == AppView::TRENDS) {
            g_state.trends_day_offset = 0;
            g_cfgMgr.setTrendsDayOffset(0);
            renderAndFlush(false);
            g_lastActivityMs = millis();
        }
    } else if (M5.BtnC.wasSingleClicked()) {
        if (g_navPending) {
            // Immediately commit pending navigation without waiting for NAV_SETTLE_MS
            commitPendingNavigation();
        } else {
            handleActionButtonShort();
        }
    }

    // 6. Commit settled app switch ONLY after no scroll input for NAV_SETTLE_MS (single e-ink refresh)
    if (g_navPending && !M5.BtnA.isPressed() && !M5.BtnB.isPressed() &&
        (millis() - g_lastNavMs >= NAV_SETTLE_MS)) {
        commitPendingNavigation();
    }

    // 7. Scheduled hourly refresh when staying awake (e.g., USB-C plugged in) — stays on current_view!
    static uint32_t lastClockPollMs = 0;
    if (millis() - lastClockPollMs >= 15000) {
        lastClockPollMs = millis();
        g_state.usb_powered = g_hw.isUsbPowered();

        static uint32_t lastTrendPollMs = 0;
        if (millis() - lastTrendPollMs >= 900000UL) { // every 15 min while awake
            lastTrendPollMs = millis();
            refreshSensorsAndPower();
            g_store.appendTrendSample(g_hw.getEpoch(), g_state.sht, (int8_t)g_state.battery_pct, g_state.usb_powered);
        }

        struct tm nowTm;
        g_hw.getLocalTime(nowTm);
        if (!g_navPending && nowTm.tm_hour != g_lastRenderedHr &&
            !g_display.isQuietHours(g_cfg, nowTm.tm_hour) && !g_radio.isPlaying()) {
            performSyncIfDue(false);
            renderAndFlush(true);
        }
    }

    // 8. Battery-first automatic deep sleep
    maybeGoToBatteryDeepSleep();

    delay(15);
}
