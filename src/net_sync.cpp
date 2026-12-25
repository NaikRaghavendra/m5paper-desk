#include "net_sync.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_sntp.h>

static void safeCopyStr(char* dst, size_t sz, const char* src) {
    if (!dst || sz == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    strncpy(dst, src, sz - 1);
    dst[sz - 1] = '\0';
}

bool NetSync::connectWifi(const String& ssid, const String& pass, uint32_t timeoutMs) {
    if (ssid.length() == 0) return false;
    if (WiFi.status() == WL_CONNECTED) return true;

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    WiFi.begin(ssid.c_str(), pass.c_str());

    const uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - start >= timeoutMs) {
            Serial.println("[NET] Wi-Fi connect timeout (offline fallback)");
            return false;
        }
        delay(150);
    }
    Serial.printf("[NET] Wi-Fi connected: %s\n", WiFi.localIP().toString().c_str());
    return true;
}

void NetSync::disconnectWifi() {
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
    Serial.println("[NET] Wi-Fi powered down");
}

bool NetSync::syncTimeToRtc(HwManager& hw, const DeviceConfig& cfg) {
    configTzTime(cfg.tz_posix, "0.pool.ntp.org", "1.pool.ntp.org", "time.google.com");
    const uint32_t start = millis();
    while (sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED) {
        if (millis() - start >= 8000) {
            Serial.println("[NET] SNTP sync timeout");
            return false;
        }
        delay(200);
    }
    time_t now = time(nullptr);
    if (now < 1700000000) return false;
    hw.setRtcFromEpoch(now, cfg.tz_posix);
    Serial.printf("[NET] RX8130CE RTC synced (epoch=%ld)\n", (long)now);
    return true;
}

bool NetSync::fetchSingleCityWeather(const CityConfig& city, CityWeather& out) {
    out = CityWeather();
    safeCopyStr(out.city_name, sizeof(out.city_name), city.name);
    safeCopyStr(out.country,   sizeof(out.country),   city.country);

    char url[280];
    snprintf(url, sizeof(url),
             "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m"
             "&hourly=temperature_2m,weather_code"
             "&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max"
             "&forecast_days=1&timezone=auto",
             city.lat, city.lon);

    HTTPClient http;
    http.setTimeout(7000);
    if (!http.begin(url)) return false;

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        Serial.printf("[NET] Open-Meteo %s HTTP %d\n", city.name, code);
        http.end();
        return false;
    }

    String payload = http.getString();
    http.end();

    JsonDocument doc;
    if (deserializeJson(doc, payload)) {
        Serial.printf("[NET] Weather JSON parse error for %s\n", city.name);
        return false;
    }

    out.temp_c      = doc["current"]["temperature_2m"]       | NAN;
    out.humidity    = doc["current"]["relative_humidity_2m"] | 0;
    out.wmo_code    = doc["current"]["weather_code"]         | 0;
    out.wind_kmh    = doc["current"]["wind_speed_10m"]       | 0.0f;
    out.temp_max    = doc["daily"]["temperature_2m_max"][0]  | out.temp_c;
    out.temp_min    = doc["daily"]["temperature_2m_min"][0]  | out.temp_c;
    out.precip_prob = doc["daily"]["precipitation_probability_max"][0] | 0;

    // Sample 06:00, 12:00, 18:00, 22:00 from 24-hour forecast array
    static const int sampleHours[4] = {6, 12, 18, 22};
    JsonArray hTemps = doc["hourly"]["temperature_2m"].as<JsonArray>();
    JsonArray hCodes = doc["hourly"]["weather_code"].as<JsonArray>();
    for (int i = 0; i < 4; ++i) {
        int h = sampleHours[i];
        if (h < (int)hTemps.size()) out.hour_temps[i] = hTemps[h].as<float>();
        if (h < (int)hCodes.size()) out.hour_codes[i] = hCodes[h].as<uint8_t>();
    }

    out.valid = !isnan(out.temp_c);
    Serial.printf("[NET] Weather %s: %.1fC (H:%.0f L:%.0f) WMO=%u\n",
                  out.city_name, out.temp_c, out.temp_max, out.temp_min, out.wmo_code);
    return out.valid;
}

bool NetSync::fetchWeatherForActiveCities(const DeviceConfig& cfg, WeatherCache& outCache,
                                          const struct tm& nowTm) {
    bool anyOk = false;
    if (cfg.city_count == 0) return false;

    uint8_t i1 = min((uint8_t)(cfg.city_count - 1), cfg.active_city_1);
    uint8_t i2 = min((uint8_t)(cfg.city_count - 1), cfg.active_city_2);

    CityWeather w1, w2;
    if (fetchSingleCityWeather(cfg.cities[i1], w1)) {
        outCache.slot[0] = w1;
        anyOk = true;
    }
    if (i2 != i1) {
        if (fetchSingleCityWeather(cfg.cities[i2], w2)) {
            outCache.slot[1] = w2;
            anyOk = true;
        }
    } else {
        outCache.slot[1].valid = false;
    }

    if (anyOk) {
        struct tm copy = nowTm;
        outCache.updated_epoch = (uint32_t)mktime(&copy);
        snprintf(outCache.updated_str, sizeof(outCache.updated_str),
                 "%02d:%02d", nowTm.tm_hour, nowTm.tm_min);
    }
    return anyOk;
}

// ============================================================================
// Lightweight Streaming RSS / Atom Feed Headline Extractor
// ============================================================================
String NetSync::cleanXmlText(String s) {
    s.replace("<![CDATA[", "");
    s.replace("]]>", "");
    s.replace("&amp;", "&");
    s.replace("&quot;", "\"");
    s.replace("&apos;", "'");
    s.replace("&#39;", "'");
    s.replace("&#039;", "'");
    s.replace("&lt;", "<");
    s.replace("&gt;", ">");
    s.replace("&#8217;", "'");
    s.replace("&#8216;", "'");
    s.replace("&#8220;", "\"");
    s.replace("&#8221;", "\"");
    s.replace("&#8211;", "-");
    s.replace("&#8212;", "-");
    // Strip any leftover HTML tags
    int lt;
    while ((lt = s.indexOf('<')) >= 0) {
        int gt = s.indexOf('>', lt);
        if (gt < 0) break;
        s.remove(lt, gt - lt + 1);
    }
    s.replace('\n', ' ');
    s.replace('\r', ' ');
    while (s.indexOf("  ") >= 0) s.replace("  ", " ");
    s.trim();
    return s;
}

bool NetSync::fetchSingleRssFeed(const NewsSourceConfig& src, NewsCache& outCache, size_t maxItems) {
    if (!src.enabled || strlen(src.url) < 8) return false;

    WiFiClientSecure tlsClient;
    tlsClient.setInsecure(); // RSS feeds rotate CDN certs frequently; read-only public headlines
    WiFiClient plainClient;
    HTTPClient http;
    http.setTimeout(7000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("M5PaperDesk/1.0");

    bool began = String(src.url).startsWith("https://")
                     ? http.begin(tlsClient, src.url)
                     : http.begin(plainClient, src.url);
    if (!began) return false;

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        Serial.printf("[NET] RSS %s HTTP %d\n", src.name, code);
        http.end();
        return false;
    }

    // Read at most 28 KB into a bounded buffer to stay heap-safe on huge RSS XML feeds
    WiFiClient* stream = http.getStreamPtr();
    String xml;
    xml.reserve(16384);
    const size_t kMaxBytes = 28672;
    uint8_t chunk[512];
    uint32_t t0 = millis();
    while (http.connected() && xml.length() < kMaxBytes && (millis() - t0 < 5000)) {
        size_t avail = stream->available();
        if (avail > 0) {
            size_t toRead = min(avail, sizeof(chunk));
            if (xml.length() + toRead > kMaxBytes) toRead = kMaxBytes - xml.length();
            int r = stream->readBytes(chunk, toRead);
            if (r > 0) xml.concat((const char*)chunk, r);
        } else {
            delay(10);
            if (!stream->available() && !http.connected()) break;
        }
    }
    http.end();

    size_t added = 0;
    int pos = 0;
    while (added < maxItems && outCache.count < MAX_NEWS_ITEMS) {
        int itemStart = xml.indexOf("<item", pos);
        if (itemStart < 0) itemStart = xml.indexOf("<entry", pos);
        if (itemStart < 0) break;

        int tStart = xml.indexOf("<title", itemStart);
        if (tStart < 0) break;
        int tCloseTag = xml.indexOf('>', tStart);
        int tEnd = xml.indexOf("</title>", tCloseTag);
        if (tCloseTag < 0 || tEnd < 0) break;

        String rawTitle = xml.substring(tCloseTag + 1, tEnd);
        String cleanTitle = cleanXmlText(rawTitle);
        pos = tEnd + 8;

        if (cleanTitle.length() < 8) continue;

        NewsItem& ni = outCache.items[outCache.count++];
        safeCopyStr(ni.source, sizeof(ni.source), src.name);
        safeCopyStr(ni.region, sizeof(ni.region), src.region);
        safeCopyStr(ni.title,  sizeof(ni.title),  cleanTitle.c_str());
        ni.pub_time[0] = '\0';
        added++;
    }

    Serial.printf("[NET] RSS %s: +%u headlines\n", src.name, (unsigned)added);
    return added > 0;
}

bool NetSync::fetchNewsFeeds(const DeviceConfig& cfg, NewsCache& outCache,
                             const struct tm& nowTm) {
    NewsCache fresh;
    uint8_t enabledCount = 0;
    for (uint8_t i = 0; i < cfg.news_source_count; ++i) {
        if (cfg.news_sources[i].enabled) enabledCount++;
    }
    if (enabledCount == 0) return false;

    size_t perFeed = max((size_t)2, (size_t)(MAX_NEWS_ITEMS / enabledCount));
    for (uint8_t i = 0; i < cfg.news_source_count && fresh.count < MAX_NEWS_ITEMS; ++i) {
        if (!cfg.news_sources[i].enabled) continue;
        fetchSingleRssFeed(cfg.news_sources[i], fresh, perFeed);
    }

    if (fresh.count > 0) {
        struct tm copy = nowTm;
        fresh.updated_epoch = (uint32_t)mktime(&copy);
        snprintf(fresh.updated_str, sizeof(fresh.updated_str),
                 "%02d:%02d", nowTm.tm_hour, nowTm.tm_min);
        outCache = fresh;
        return true;
    }
    return false;
}

bool NetSync::performBurstSync(ConfigManager& cfgMgr, HwManager& hw, ContentStore& store,
                               const DeviceConfig& cfg, WeatherCache& wCache,
                               NewsCache& nCache, bool keepWifiOn) {
    if (!cfgMgr.hasWifiCredentials()) return false;

    String ssid = cfgMgr.getWifiSsid();
    String pass = cfgMgr.getWifiPassword();
    if (!connectWifi(ssid, pass, 10000)) {
        disconnectWifi();
        return false;
    }

    syncTimeToRtc(hw, cfg);

    struct tm nowTm;
    hw.getLocalTime(nowTm);

    if (fetchWeatherForActiveCities(cfg, wCache, nowTm)) {
        store.saveWeatherCache(wCache);
    }
    if (fetchNewsFeeds(cfg, nCache, nowTm)) {
        store.saveNewsCache(nCache);
    }
    fetchDailyArtIfDue(cfgMgr, hw, store, cfg, nowTm, false);

    cfgMgr.setLastSyncEpoch(hw.getEpoch());

    if (!keepWifiOn) {
        disconnectWifi();
    }
    return true;
}

static String urlEncodeParam(const char* s) {
    String out;
    if (!s) return out;
    for (size_t i = 0; s[i]; ++i) {
        char c = s[i];
        if (isalnum((unsigned char)c) || c == '-' || c == '_') out += c;
        else if (c == ' ') out += "%20";
        else { char buf[4]; snprintf(buf, sizeof(buf), "%%%02X", (unsigned char)c); out += buf; }
    }
    return out;
}

bool NetSync::fetchDailyArtIfDue(ConfigManager& cfgMgr, HwManager& hw, ContentStore& store,
                                 const DeviceConfig& cfg, const struct tm& nowTm, bool force) {
    (void)hw;
    if (strlen(cfg.daily_art_url) < 8) return false;

    char ymd[16];
    snprintf(ymd, sizeof(ymd), "%04d-%02d-%02d", nowTm.tm_year + 1900, nowTm.tm_mon + 1, nowTm.tm_mday);
    if (!force && cfgMgr.getLastDailyArtDate() == ymd) {
        return true;
    }

    String base = String(cfg.daily_art_url);
    base.trim();
    if (!base.startsWith("http://") && !base.startsWith("https://")) {
        base = "http://" + base;
    }
    while (base.endsWith("/")) base.remove(base.length() - 1);

    uint8_t ci = cfg.active_city_1 < cfg.city_count ? cfg.active_city_1 : 0;
    const CityConfig& city = cfg.cities[ci];
    String qs = "?date=" + String(ymd) +
                "&city=" + urlEncodeParam(city.name) +
                "&country=" + urlEncodeParam(city.country) +
                (force ? "&refresh=1" : "");

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setTimeout(35000);

    String s6Url = base + "/daily.s6" + qs;
    Serial.printf("[ART] Fetching %s\n", s6Url.c_str());
    bool began = s6Url.startsWith("https://") ? http.begin(client, s6Url) : http.begin(s6Url);
    if (!began) {
        Serial.println("[ART] http.begin failed");
        return false;
    }
    int code = http.GET();
    Serial.printf("[ART] HTTP %d\n", code);
    if (code != 200) { http.end(); return false; }

    int len = http.getSize();
    const size_t expected = 12 + (SCREEN_W / 2) * SCREEN_H; // 120012 bytes
    if (len != (int)expected) { http.end(); return false; }

    uint8_t* buf = (uint8_t*)ps_malloc(expected);
    if (!buf) { http.end(); return false; }

    WiFiClient* stream = http.getStreamPtr();
    size_t got = 0;
    uint32_t t0 = millis();
    while (got < expected && (millis() - t0) < 20000) {
        size_t avail = stream->available();
        if (avail) {
            int r = stream->readBytes(buf + got, min(avail, expected - got));
            if (r > 0) got += r;
        } else {
            delay(5);
        }
    }
    http.end();

    bool ok = false;
    if (got == expected && memcmp(buf, "S6IM", 4) == 0) {
        ok = store.saveS6Photo("daily.s6", buf, expected, false);
        if (ok) {
            cfgMgr.setLastDailyArtDate(ymd);
            Serial.printf("[ART] Saved daily.s6 (%s)\n", ymd);
        }
    }
    free(buf);
    return ok;
}
