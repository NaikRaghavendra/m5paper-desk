#include "config_manager.h"

#include <ArduinoJson.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <mbedtls/sha256.h>

static constexpr const char* NVS_NS      = "m5desk";
static constexpr const char* CONFIG_PATH = "/config.json";

static void safeCopy(char* dst, size_t dstSize, const char* src) {
    if (!dst || dstSize == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    strncpy(dst, src, dstSize - 1);
    dst[dstSize - 1] = '\0';
}

bool ConfigManager::begin() {
    if (!LittleFS.begin(true)) {
        Serial.println("[CFG] LittleFS mount failed!");
        return false;
    }
    return true;
}

void ConfigManager::loadDefaults(DeviceConfig& cfg) {
    cfg = DeviceConfig();

    // Default configurable city library (India + Germany; user picks any 2 for display)
    // Primary City (Slot 1) also drives offline Panchangam sunrise/sunset/muhurta math
    const CityConfig defaultCities[] = {
        {"Bengaluru", "IN", 12.9716f, 77.5946f, 330},
        {"Berlin",    "DE", 52.5200f, 13.4050f,  60},
        {"Pune",      "IN", 18.5204f, 73.8567f, 330},
        {"Mumbai",    "IN", 19.0760f, 72.8777f, 330},
        {"New Delhi", "IN", 28.6139f, 77.2090f, 330},
        {"Munich",    "DE", 48.1351f, 11.5820f,  60},
        {"Frankfurt", "DE", 50.1109f,  8.6821f,  60},
    };
    cfg.city_count = sizeof(defaultCities) / sizeof(defaultCities[0]);
    for (size_t i = 0; i < cfg.city_count; ++i) {
        cfg.cities[i] = defaultCities[i];
    }
    cfg.active_city_1 = 0; // Bengaluru (user can pick any city as Primary)
    cfg.active_city_2 = 1; // Berlin

    // Default RSS News sources (India + Germany)
    const NewsSourceConfig defaultNews[] = {
        {"The Hindu",    "IN", "https://www.thehindu.com/news/national/feeder/default.rss", true},
        {"TOI India",    "IN", "https://timesofindia.indiatimes.com/rssfeedstopstories.cms", true},
        {"Tagesschau",   "DE", "https://www.tagesschau.de/infoservices/alle-meldungen-100~rss2.xml", true},
        {"DW Germany",   "DE", "https://rss.dw.com/rdf/rss-en-ger", true},
    };
    cfg.news_source_count = sizeof(defaultNews) / sizeof(defaultNews[0]);
    for (size_t i = 0; i < cfg.news_source_count; ++i) {
        cfg.news_sources[i] = defaultNews[i];
    }

    // Default Internet Radio MP3 streams (configurable & reorderable in Web Portal)
    const RadioStationConfig defaultRadio[] = {
        {"104.6 RTL Berlin",    "DE",    "http://stream.104.6rtl.com/rtl-live/mp3-128"},
        {"Energy Basel (NRJ)",  "CH",    "http://energybasel.ice.infomaniak.ch/energybasel-high.mp3"},
        {"Deutschlandfunk",     "DE",    "http://st01.sslstream.dlf.de/dlf/01/128/mp3/stream.mp3"},
        {"Indian Classical",    "IN",    "http://stream.zeno.fm/0r0xa792kwzuv"},
        {"SomaFM Groove Salad", "FOCUS", "http://ice1.somafm.com/groovesalad-128-mp3"},
    };
    cfg.radio_count = sizeof(defaultRadio) / sizeof(defaultRadio[0]);
    for (size_t i = 0; i < cfg.radio_count; ++i) {
        cfg.radio_stations[i] = defaultRadio[i];
    }
    cfg.active_radio_idx = 0;
}

void ConfigManager::clampActiveCities(DeviceConfig& cfg) {
    if (cfg.city_count == 0) {
        loadDefaults(cfg);
        return;
    }
    if (cfg.active_city_1 >= cfg.city_count) cfg.active_city_1 = 0;
    if (cfg.active_city_2 >= cfg.city_count) {
        cfg.active_city_2 = (cfg.city_count > 1) ? 1 : 0;
    }
    if (cfg.radio_count > 0 && cfg.active_radio_idx >= cfg.radio_count) {
        cfg.active_radio_idx = 0;
    }
}

bool ConfigManager::loadConfig(DeviceConfig& cfg) {
    loadDefaults(cfg);
    if (!LittleFS.exists(CONFIG_PATH)) {
        saveConfig(cfg);
        return true;
    }
    File f = LittleFS.open(CONFIG_PATH, "r");
    if (!f) return false;
    String json = f.readString();
    f.close();
    return importConfigJson(json, cfg);
}

bool ConfigManager::saveConfig(const DeviceConfig& cfg) {
    setSavedVolume(cfg.volume);
    setSavedRadioIdx(cfg.active_radio_idx);
    String json = exportConfigJson(cfg);
    File f = LittleFS.open(CONFIG_PATH, "w");
    if (!f) return false;
    size_t written = f.print(json);
    f.close();
    return written == json.length();
}

String ConfigManager::exportConfigJson(const DeviceConfig& cfg) const {
    JsonDocument doc;
    doc["clock_style"] = (uint8_t)cfg.clock_style;
    doc["dash_footer"] = (uint8_t)cfg.dash_footer;
    doc["auto_rotate_apps"] = cfg.auto_rotate_apps;
    doc["use_24h"] = cfg.use_24h;
    doc["sound_feedback"] = cfg.sound_feedback;
    doc["volume"] = cfg.volume;

    doc["refresh_interval_min"] = cfg.refresh_interval_min;
    doc["sync_interval_hours"] = cfg.sync_interval_hours;
    doc["quiet_start_hour"] = cfg.quiet_start_hour;
    doc["quiet_end_hour"] = cfg.quiet_end_hour;
    doc["quiet_hours_enabled"] = cfg.quiet_hours_enabled;
    doc["deep_sleep_on_battery"] = cfg.deep_sleep_on_battery;
    doc["sht_temp_offset_c"] = cfg.sht_temp_offset_c;

    doc["tz_posix"] = cfg.tz_posix;
    doc["tz_label"] = cfg.tz_label;
    doc["active_city_1"] = cfg.active_city_1;
    doc["active_city_2"] = cfg.active_city_2;
    doc["active_radio_idx"] = cfg.active_radio_idx;
    doc["pinned_photo"] = cfg.pinned_photo;

    JsonArray cities = doc["cities"].to<JsonArray>();
    for (uint8_t i = 0; i < cfg.city_count && i < MAX_CITIES; ++i) {
        JsonObject c = cities.add<JsonObject>();
        c["name"] = cfg.cities[i].name;
        c["country"] = cfg.cities[i].country;
        c["lat"] = cfg.cities[i].lat;
        c["lon"] = cfg.cities[i].lon;
        c["utc_offset_min"] = cfg.cities[i].utc_offset_min;
    }

    JsonArray news = doc["news_sources"].to<JsonArray>();
    for (uint8_t i = 0; i < cfg.news_source_count && i < MAX_NEWS_SOURCES; ++i) {
        JsonObject n = news.add<JsonObject>();
        n["name"] = cfg.news_sources[i].name;
        n["region"] = cfg.news_sources[i].region;
        n["url"] = cfg.news_sources[i].url;
        n["enabled"] = cfg.news_sources[i].enabled;
    }

    JsonArray radios = doc["radio_stations"].to<JsonArray>();
    for (uint8_t i = 0; i < cfg.radio_count && i < MAX_RADIO_STATIONS; ++i) {
        JsonObject r = radios.add<JsonObject>();
        r["name"] = cfg.radio_stations[i].name;
        r["region"] = cfg.radio_stations[i].region;
        r["url"] = cfg.radio_stations[i].url;
    }

    String out;
    serializeJson(doc, out);
    return out;
}

bool ConfigManager::importConfigJson(const String& jsonStr, DeviceConfig& cfg) {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, jsonStr);
    if (err) {
        Serial.printf("[CFG] JSON parse error: %s\n", err.c_str());
        return false;
    }

    if (doc["clock_style"].is<int>()) {
        cfg.clock_style = doc["clock_style"].as<int>() == 1 ? ClockStyle::ANALOG_FACE : ClockStyle::DIGITAL_FACE;
    }
    if (doc["dash_footer"].is<int>()) {
        int v = constrain(doc["dash_footer"].as<int>(), 0, 2);
        cfg.dash_footer = static_cast<DashboardFooterMode>(v);
    }
    cfg.auto_rotate_apps = doc["auto_rotate_apps"] | cfg.auto_rotate_apps;
    cfg.use_24h = doc["use_24h"] | cfg.use_24h;
    cfg.sound_feedback = doc["sound_feedback"] | cfg.sound_feedback;
    cfg.volume = constrain((int)(doc["volume"] | cfg.volume), 10, 255);

    // Protect Spectra 6 panel: enforce minimum 30 min automatic refresh interval
    cfg.refresh_interval_min = constrain((int)(doc["refresh_interval_min"] | cfg.refresh_interval_min), 30, 180);
    cfg.sync_interval_hours = constrain((int)(doc["sync_interval_hours"] | cfg.sync_interval_hours), 1, 24);
    cfg.quiet_start_hour = constrain((int)(doc["quiet_start_hour"] | cfg.quiet_start_hour), 0, 23);
    cfg.quiet_end_hour = constrain((int)(doc["quiet_end_hour"] | cfg.quiet_end_hour), 0, 23);
    cfg.quiet_hours_enabled = doc["quiet_hours_enabled"] | cfg.quiet_hours_enabled;
    cfg.deep_sleep_on_battery = doc["deep_sleep_on_battery"] | cfg.deep_sleep_on_battery;
    cfg.sht_temp_offset_c = constrain((float)(doc["sht_temp_offset_c"] | cfg.sht_temp_offset_c), -10.0f, 10.0f);

    if (doc["tz_posix"].is<const char*>()) {
        safeCopy(cfg.tz_posix, sizeof(cfg.tz_posix), doc["tz_posix"].as<const char*>());
    }
    if (doc["tz_label"].is<const char*>()) {
        safeCopy(cfg.tz_label, sizeof(cfg.tz_label), doc["tz_label"].as<const char*>());
    }
    if (doc["pinned_photo"].is<const char*>()) {
        safeCopy(cfg.pinned_photo, sizeof(cfg.pinned_photo), doc["pinned_photo"].as<const char*>());
    }

    if (doc["cities"].is<JsonArray>()) {
        JsonArray arr = doc["cities"].as<JsonArray>();
        uint8_t idx = 0;
        for (JsonObject c : arr) {
            if (idx >= MAX_CITIES) break;
            const char* name = c["name"] | "";
            if (strlen(name) == 0) continue;
            safeCopy(cfg.cities[idx].name, sizeof(cfg.cities[idx].name), name);
            safeCopy(cfg.cities[idx].country, sizeof(cfg.cities[idx].country), c["country"] | "");
            cfg.cities[idx].lat = c["lat"] | 0.0f;
            cfg.cities[idx].lon = c["lon"] | 0.0f;
            cfg.cities[idx].utc_offset_min = c["utc_offset_min"] | 0;
            idx++;
        }
        if (idx > 0) cfg.city_count = idx;
    }
    cfg.active_city_1 = doc["active_city_1"] | cfg.active_city_1;
    cfg.active_city_2 = doc["active_city_2"] | cfg.active_city_2;

    if (doc["news_sources"].is<JsonArray>()) {
        JsonArray arr = doc["news_sources"].as<JsonArray>();
        uint8_t idx = 0;
        for (JsonObject n : arr) {
            if (idx >= MAX_NEWS_SOURCES) break;
            const char* url = n["url"] | "";
            if (strlen(url) < 8) continue;
            safeCopy(cfg.news_sources[idx].name, sizeof(cfg.news_sources[idx].name), n["name"] | "Feed");
            safeCopy(cfg.news_sources[idx].region, sizeof(cfg.news_sources[idx].region), n["region"] | "WORLD");
            safeCopy(cfg.news_sources[idx].url, sizeof(cfg.news_sources[idx].url), url);
            cfg.news_sources[idx].enabled = n["enabled"] | true;
            idx++;
        }
        if (idx > 0) cfg.news_source_count = idx;
    }

    if (doc["radio_stations"].is<JsonArray>()) {
        JsonArray arr = doc["radio_stations"].as<JsonArray>();
        uint8_t idx = 0;
        for (JsonObject r : arr) {
            if (idx >= MAX_RADIO_STATIONS) break;
            const char* url = r["url"] | "";
            if (strlen(url) < 8) continue;
            safeCopy(cfg.radio_stations[idx].name, sizeof(cfg.radio_stations[idx].name), r["name"] | "Radio");
            safeCopy(cfg.radio_stations[idx].region, sizeof(cfg.radio_stations[idx].region), r["region"] | "NET");
            safeCopy(cfg.radio_stations[idx].url, sizeof(cfg.radio_stations[idx].url), url);
            idx++;
        }
        if (idx > 0) cfg.radio_count = idx;
    }
    cfg.active_radio_idx = doc["active_radio_idx"] | cfg.active_radio_idx;

    clampActiveCities(cfg);
    return true;
}

// ============================================================================
// Secure NVS Credentials & Salted SHA-256 PIN
// ============================================================================
bool ConfigManager::hasWifiCredentials() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return false;
    String ssid = p.getString("wifi_ssid", "");
    p.end();
    return ssid.length() > 0;
}

String ConfigManager::getWifiSsid() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return "";
    String s = p.getString("wifi_ssid", "");
    p.end();
    return s;
}

String ConfigManager::getWifiPassword() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return "";
    String s = p.getString("wifi_pass", "");
    p.end();
    return s;
}

bool ConfigManager::setWifiCredentials(const String& ssid, const String& password) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return false;
    p.putString("wifi_ssid", ssid);
    p.putString("wifi_pass", password);
    p.end();
    return true;
}

void ConfigManager::clearWifiCredentials() {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.remove("wifi_ssid");
    p.remove("wifi_pass");
    p.end();
}

String ConfigManager::hashPin(const String& pin, const String& salt) const {
    String input = salt + ":" + pin + ":m5paperdesk";
    uint8_t digest[32];
    mbedtls_sha256(reinterpret_cast<const unsigned char*>(input.c_str()),
                   input.length(), digest, 0);
    char hex[65];
    for (int i = 0; i < 32; ++i) {
        snprintf(hex + i * 2, 3, "%02x", digest[i]);
    }
    hex[64] = '\0';
    return String(hex);
}

bool ConfigManager::hasAdminPin() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return false;
    String h = p.getString("pin_hash", "");
    p.end();
    return h.length() == 64;
}

bool ConfigManager::setAdminPin(const String& pin) {
    if (pin.length() < 4 || pin.length() > 16) return false;
    char saltBuf[17];
    snprintf(saltBuf, sizeof(saltBuf), "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
    String salt(saltBuf);
    String h = hashPin(pin, salt);

    Preferences p;
    if (!p.begin(NVS_NS, false)) return false;
    p.putString("pin_salt", salt);
    p.putString("pin_hash", h);
    p.end();
    return true;
}

bool ConfigManager::verifyAdminPin(const String& pin) const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return false;
    String salt = p.getString("pin_salt", "");
    String stored = p.getString("pin_hash", "");
    p.end();
    if (stored.length() != 64) return true; // No PIN configured yet (first-boot setup)

    String candidate = hashPin(pin, salt);
    if (candidate.length() != stored.length()) return false;
    uint8_t diff = 0;
    for (size_t i = 0; i < stored.length(); ++i) {
        diff |= (uint8_t)(candidate[i] ^ stored[i]);
    }
    return diff == 0;
}

// ============================================================================
// Telemetry & Persistent UI State
// ============================================================================
uint32_t ConfigManager::getBootCount() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return 0;
    uint32_t v = p.getUInt("boots", 0);
    p.end();
    return v;
}

uint32_t ConfigManager::incrementBootCount() {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return 0;
    uint32_t v = p.getUInt("boots", 0) + 1;
    p.putUInt("boots", v);
    p.end();
    return v;
}

uint32_t ConfigManager::getTotalRefreshes() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return 0;
    uint32_t v = p.getUInt("ref_tot", 0);
    p.end();
    return v;
}

uint16_t ConfigManager::getDailyRefreshes(int yday) const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return 0;
    int storedDay = p.getInt("ref_day", -1);
    uint16_t cnt = (storedDay == yday) ? p.getUShort("ref_dcnt", 0) : 0;
    p.end();
    return cnt;
}

void ConfigManager::recordDisplayRefresh(int yday, uint32_t epoch) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    uint32_t tot = p.getUInt("ref_tot", 0) + 1;
    int storedDay = p.getInt("ref_day", -1);
    uint16_t dcnt = (storedDay == yday) ? (p.getUShort("ref_dcnt", 0) + 1) : 1;
    p.putUInt("ref_tot", tot);
    p.putInt("ref_day", yday);
    p.putUShort("ref_dcnt", dcnt);
    p.putUInt("ref_ep", epoch);
    p.end();
}

uint32_t ConfigManager::getLastRefreshEpoch() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return 0;
    uint32_t v = p.getUInt("ref_ep", 0);
    p.end();
    return v;
}

uint32_t ConfigManager::getLastSyncEpoch() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return 0;
    uint32_t v = p.getUInt("sync_ep", 0);
    p.end();
    return v;
}

void ConfigManager::setLastSyncEpoch(uint32_t epoch) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putUInt("sync_ep", epoch);
    p.end();
}

int ConfigManager::getLastCleanYday() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return -1;
    int v = p.getInt("cln_day", -1);
    p.end();
    return v;
}

void ConfigManager::setLastCleanYday(int yday) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putInt("cln_day", yday);
    p.end();
}

String ConfigManager::getLastDailyArtDate() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return "";
    String v = p.getString("art_dt", "");
    p.end();
    return v;
}

void ConfigManager::setLastDailyArtDate(const char* ymd) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putString("art_dt", ymd ? ymd : "");
    p.end();
}

uint8_t ConfigManager::getNewsPage() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return 0;
    uint8_t v = p.getUChar("news_pg", 0);
    p.end();
    return v;
}
void ConfigManager::setNewsPage(uint8_t page) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putUChar("news_pg", page);
    p.end();
}

int8_t ConfigManager::getPanchangDayOffset() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return 0;
    int8_t v = p.getChar("panch_off", 0);
    p.end();
    return v;
}
void ConfigManager::setPanchangDayOffset(int8_t off) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putChar("panch_off", off);
    p.end();
}

uint8_t ConfigManager::getTrendsDayOffset() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return 0;
    uint8_t v = p.getUChar("trend_off", 0);
    p.end();
    return v;
}
void ConfigManager::setTrendsDayOffset(uint8_t off) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putUChar("trend_off", off);
    p.end();
}

uint8_t ConfigManager::getSavedVolume(uint8_t fallback) const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return fallback;
    uint8_t v = p.getUChar("vol", fallback);
    p.end();
    return v;
}
void ConfigManager::setSavedVolume(uint8_t vol) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putUChar("vol", vol);
    p.end();
}

uint8_t ConfigManager::getSavedRadioIdx(uint8_t fallback) const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return fallback;
    uint8_t v = p.getUChar("rad_idx", fallback);
    p.end();
    return v;
}
void ConfigManager::setSavedRadioIdx(uint8_t idx) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putUChar("rad_idx", idx);
    p.end();
}

bool ConfigManager::isValidGeminiApiKeyFormat(const String& key) {
    if (!key.startsWith("AIza") || key.length() < 30 || key.length() > 64) return false;
    for (size_t i = 0; i < key.length(); ++i) {
        char c = key[i];
        if (!isalnum((unsigned char)c) && c != '_' && c != '-') return false;
    }
    return true;
}

bool ConfigManager::hasGeminiApiKey() const {
    return isValidGeminiApiKeyFormat(getGeminiApiKey());
}

String ConfigManager::getGeminiApiKey() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return "";
    String v = p.getString("gem_key", "");
    p.end();
    return v;
}

bool ConfigManager::setGeminiApiKey(const String& key) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return false;
    String trimmed = key;
    trimmed.trim();
    if (trimmed.length() == 0) p.remove("gem_key");
    else p.putString("gem_key", trimmed);
    p.end();
    return true;
}

AppView ConfigManager::getLastView() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return AppView::DASHBOARD;
    uint8_t v = p.getUChar("view", 0);
    p.end();
    if (v >= (uint8_t)AppView::COUNT) v = 0;
    return static_cast<AppView>(v);
}

void ConfigManager::setLastView(AppView view) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putUChar("view", (uint8_t)view);
    p.end();
}

int16_t ConfigManager::getDictOffset() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return 0;
    int16_t v = p.getShort("dict_off", 0);
    p.end();
    return v;
}

void ConfigManager::setDictOffset(int16_t off) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putShort("dict_off", off);
    p.end();
}

int16_t ConfigManager::getGitaOffset() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return 0;
    int16_t v = p.getShort("gita_off", 0);
    p.end();
    return v;
}

void ConfigManager::setGitaOffset(int16_t off) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putShort("gita_off", off);
    p.end();
}

int16_t ConfigManager::getPhotoOffset() const {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return 0;
    int16_t v = p.getShort("pho_off", 0);
    p.end();
    return v;
}

void ConfigManager::setPhotoOffset(int16_t off) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putShort("pho_off", off);
    p.end();
}

String ConfigManager::getDeviceSuffix() const {
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char buf[8];
    snprintf(buf, sizeof(buf), "%02X%02X", mac[4], mac[5]);
    return String(buf);
}

String ConfigManager::generateRandomApPassword() const {
    // Unambiguous uppercase + digits (no O/0/I/1) for easy typing if QR isn't scanned
    static const char charset[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    char pass[9];
    for (int i = 0; i < 8; ++i) {
        pass[i] = charset[esp_random() % (sizeof(charset) - 1)];
    }
    pass[8] = '\0';
    return String(pass);
}
