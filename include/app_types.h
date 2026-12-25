#pragma once

#include <Arduino.h>
#include <stdint.h>

// ============================================================================
// M5Stack PaperColor (SKU C151) Hardware Constants & Display Dimensions
// ============================================================================
static constexpr int SCREEN_W = 600;
static constexpr int SCREEN_H = 400;

// Hardware PinMap (verified from official M5Stack PaperColor docs)
static constexpr uint8_t PIN_BTN_C       = 1;   // USER_KEY1
static constexpr uint8_t PIN_BTN_B       = 9;   // USER_KEY2
static constexpr uint8_t PIN_BTN_A       = 10;  // USER_KEY3
static constexpr uint8_t PIN_RTC_IRQ     = 7;   // RX8130CE INT
static constexpr uint8_t PIN_RGB_LED     = 21;  // 2x NeoPixel (LDO powered by M5PM1)
static constexpr uint8_t RGB_LED_COUNT   = 2;
static constexpr uint8_t PIN_SD_CS       = 47;
static constexpr uint8_t PIN_SD_SCK      = 15;
static constexpr uint8_t PIN_SD_MOSI     = 13;
static constexpr uint8_t PIN_SD_MISO     = 14;
static constexpr uint8_t SHT40_I2C_ADDR  = 0x44;

// ============================================================================
// E Ink Spectra 6 (E6) Native 6-Color Palette (RGB565 for M5GFX)
// Design rule: NEVER draw S6_YELLOW text directly on S6_WHITE (low contrast).
// ============================================================================
static constexpr uint16_t S6_BLACK  = 0x0000;
static constexpr uint16_t S6_WHITE  = 0xFFFF;
static constexpr uint16_t S6_RED    = 0xF800;
static constexpr uint16_t S6_YELLOW = 0xFFE0;
static constexpr uint16_t S6_BLUE   = 0x001F;
static constexpr uint16_t S6_GREEN  = 0x07E0;

// 4-bit Spectra 6 indexed palette table for .s6 photo files
static constexpr uint16_t S6_PALETTE_565[6] = {
    S6_BLACK,   // 0
    S6_WHITE,   // 1
    S6_YELLOW,  // 2
    S6_RED,     // 3
    S6_BLUE,    // 4
    S6_GREEN    // 5
};

// ============================================================================
// Application Views
// ============================================================================
enum class AppView : uint8_t {
    DASHBOARD  = 0,
    CALENDAR   = 1,
    PANCHANG   = 2,
    WEATHER    = 3,
    NEWS       = 4,
    DICTIONARY = 5,
    GITA       = 6,
    PHOTO      = 7,
    RADIO      = 8,
    TRENDS     = 9,
    DAILY_ART  = 10,
    COUNT      = 11
};

// Special non-carousel overlays
enum class OverlayMode : uint8_t {
    NONE = 0,
    CONFIG_PORTAL,
    BLE_PHOTO_RX
};

// ============================================================================
// Configurable Data Structures
// ============================================================================
static constexpr size_t MAX_CITIES         = 12;
static constexpr size_t MAX_NEWS_SOURCES   = 8;
static constexpr size_t MAX_RADIO_STATIONS = 10;

struct CityConfig {
    char name[28];
    char country[8];
    float lat;
    float lon;
    int16_t utc_offset_min; // e.g., +330 for IST, +60 for CET
};

struct NewsSourceConfig {
    char name[24];
    char region[8]; // "IN", "DE", "WORLD"
    char url[160];
    bool enabled;
};

struct RadioStationConfig {
    char name[28];
    char region[8];
    char url[180];
};

enum class ClockStyle : uint8_t {
    DIGITAL_FACE = 0,
    ANALOG_FACE = 1
};

enum class DashboardFooterMode : uint8_t {
    WORD_AND_GITA    = 0,
    PANCHANG_SUMMARY = 1,
    NEWS_HEADLINE    = 2
};

struct DeviceConfig {
    // General & Display
    ClockStyle clock_style = ClockStyle::DIGITAL_FACE;
    DashboardFooterMode dash_footer = DashboardFooterMode::WORD_AND_GITA;
    bool auto_rotate_apps = false;
    bool use_24h = true;
    bool sound_feedback = true;
    uint8_t volume = 140; // 0..255

    // Display Longevity & Power
    uint8_t refresh_interval_min = 60; // Default 60 min (hourly)
    uint8_t sync_interval_hours = 2;   // Wi-Fi burst sync every N hours
    uint8_t quiet_start_hour = 23;     // 23:00
    uint8_t quiet_end_hour = 7;        // 07:00
    bool quiet_hours_enabled = true;
    bool deep_sleep_on_battery = true;
    float sht_temp_offset_c = -2.0f;   // Compensate for PaperColor board self-heating

    // Timezone (POSIX TZ string, e.g., "IST-5:30" or "CET-1CEST,M3.5.0,M10.5.0/3")
    char tz_posix[48] = "IST-5:30";
    char tz_label[12] = "IST";

    // Cities (configurable list; user selects any 2 to display simultaneously)
    uint8_t city_count = 0;
    CityConfig cities[MAX_CITIES];
    uint8_t active_city_1 = 0;
    uint8_t active_city_2 = 1;

    // News RSS Sources
    uint8_t news_source_count = 0;
    NewsSourceConfig news_sources[MAX_NEWS_SOURCES];

    // Internet Radio Stations
    uint8_t radio_count = 0;
    RadioStationConfig radio_stations[MAX_RADIO_STATIONS];
    uint8_t active_radio_idx = 0;

    // Photo frame
    char pinned_photo[48] = ""; // empty = rotate hourly
    char daily_art_url[128] = ""; // optional Cloud Run base URL for daily AI art
};

// ============================================================================
// Runtime Sensor & Cached Network Data
// ============================================================================
struct ShtReading {
    float temp_c = NAN;
    float humidity = NAN;
    bool valid = false;
};

struct CityWeather {
    char city_name[28] = "";
    char country[8] = "";
    float temp_c = NAN;
    float temp_min = NAN;
    float temp_max = NAN;
    float wind_kmh = 0;
    uint8_t humidity = 0;
    uint8_t precip_prob = 0;
    uint8_t wmo_code = 0;      // Open-Meteo WMO weather interpretation code
    float hour_temps[4] = {NAN, NAN, NAN, NAN}; // 06h, 12h, 18h, 22h
    uint8_t hour_codes[4] = {0, 0, 0, 0};
    bool valid = false;
};

struct WeatherCache {
    CityWeather slot[2];
    uint32_t updated_epoch = 0;
    char updated_str[20] = "";
};

static constexpr size_t MAX_NEWS_ITEMS = 12;

struct NewsItem {
    char source[24];
    char region[8];
    char title[128];
    char pub_time[20];
};

struct NewsCache {
    uint8_t count = 0;
    NewsItem items[MAX_NEWS_ITEMS];
    uint32_t updated_epoch = 0;
    char updated_str[20] = "";
};

struct GermanWord {
    char article[10]; // "der", "die", "das", "v.", "adj.", "adv.", "phr."
    char word[48];
    char pos[16];
    char english[96];
    char example_de[128];
    char example_en[128];
    uint16_t index = 0;
    uint16_t total = 0;
    bool valid = false;
};

struct GitaVerse {
    uint8_t chapter = 0;
    uint8_t verse = 0;
    uint16_t index = 0;
    uint16_t total = 0;
    uint16_t full_w = 0;
    uint16_t full_h = 0;
    uint8_t* full_bitmap = nullptr; // 1-bit packed MSB-first, stride = (w+7)/8
    uint16_t mini_w = 0;
    uint16_t mini_h = 0;
    uint8_t* mini_bitmap = nullptr;
    String iast;
    String meaning;
    bool valid = false;

    void clear() {
        if (full_bitmap) { free(full_bitmap); full_bitmap = nullptr; }
        if (mini_bitmap) { free(mini_bitmap); mini_bitmap = nullptr; }
        full_w = full_h = mini_w = mini_h = 0;
        iast = "";
        meaning = "";
        valid = false;
    }
};

struct TrendSample {
    uint32_t epoch;
    int16_t  temp_x10;   // SHT40 temp * 10 (-32768 if invalid)
    uint16_t hum_x10;    // SHT40 humidity * 10 (65535 if invalid)
    int8_t   batt_pct;   // 0..100 (-1 if unknown)
    uint8_t  flags;      // bit0 = usb_powered
    uint16_t reserved;
};

struct RuntimeState {
    AppView current_view = AppView::DASHBOARD;
    OverlayMode overlay = OverlayMode::NONE;
    bool wifi_configured = false;
    bool wifi_connected = false;
    bool usb_powered = false;
    int battery_pct = -1;
    int battery_mv = 0;
    bool sd_available = false;
    ShtReading sht;
    uint32_t boot_count = 0;
    uint32_t total_refreshes = 0;
    uint16_t daily_refreshes = 0;
    uint8_t news_page = 0;
    int16_t dict_offset = 0;   // Manual offset from hourly index
    int16_t gita_offset = 0;   // Manual offset from hourly index
    int16_t photo_offset = 0;  // Manual offset from hourly index
    int8_t  panchang_day_offset = 0; // 0 = Today, 1 = Tomorrow preview
    uint8_t trends_day_offset = 0;   // 0 = Today, 1 = Yesterday, ..., 13
    bool radio_playing = false;
    char radio_status[48] = "Stopped";
    char radio_meta[96] = "";
    // Captive Portal / Config info
    char portal_ssid[32] = "";
    char portal_pass[20] = "";
    char portal_url[48] = "";
    bool portal_is_ap = false;
    // BLE Photo RX status
    char ble_device_name[32] = "";
    char ble_status[48] = "";
    uint8_t ble_progress = 0;
    char daily_art_err[64] = "";
};
