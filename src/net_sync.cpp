#include "net_sync.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_sntp.h>
#include <mbedtls/base64.h>

extern const uint8_t rootca_crt_bundle_start[] asm("_binary_data_cert_x509_crt_bundle_bin_start");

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
    tlsClient.setCACertBundle(rootca_crt_bundle_start);
    WiFiClient plainClient;
    HTTPClient http;
    http.setTimeout(7000);
    http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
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

    // Use HTTPClient::getString() so Transfer-Encoding: chunked from CDNs is decoded cleanly
    int contentLen = http.getSize();
    if (contentLen > 262144) {
        Serial.printf("[NET] RSS %s too large (%d bytes)\n", src.name, contentLen);
        http.end();
        return false;
    }
    String xml = http.getString();
    http.end();
    if (xml.length() > 32768) {
        xml.remove(32768);
    }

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

static uint16_t s6ColorFromName(const char* name) {
    if (!name) return S6_BLACK;
    if (strcasecmp(name, "white") == 0)  return S6_WHITE;
    if (strcasecmp(name, "yellow") == 0) return S6_YELLOW;
    if (strcasecmp(name, "red") == 0)    return S6_RED;
    if (strcasecmp(name, "blue") == 0)   return S6_BLUE;
    if (strcasecmp(name, "green") == 0)  return S6_GREEN;
    return S6_BLACK;
}

static uint8_t s6IndexFrom565(uint16_t c) {
    for (uint8_t i = 0; i < 6; ++i) {
        if (S6_PALETTE_565[i] == c) return i;
    }
    int r = ((c >> 11) & 0x1F) * 255 / 31;
    int g = ((c >> 5) & 0x3F) * 255 / 63;
    int b = (c & 0x1F) * 255 / 31;
    static const int PR[6] = {0, 255, 255, 255, 0, 0};
    static const int PG[6] = {0, 255, 255, 0, 0, 255};
    static const int PB[6] = {0, 255, 0, 0, 255, 0};
    uint8_t best = 0;
    long bestD = 100000000L;
    for (uint8_t i = 0; i < 6; ++i) {
        long dr = r - PR[i], dg = g - PG[i], db = b - PB[i];
        long d = dr * dr + dg * dg + db * db;
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

bool NetSync::verifyGeminiApiKey(const String& apiKey, String& errOut) {
    errOut = "";
    if (!ConfigManager::isValidGeminiApiKeyFormat(apiKey)) {
        errOut = "Invalid key format (expected AIza...)";
        return false;
    }

    WiFiClientSecure client;
    client.setCACertBundle(rootca_crt_bundle_start);
    HTTPClient http;
    http.setTimeout(15000);

    const char* url = "https://generativelanguage.googleapis.com/v1beta/models/gemini-3.5-flash-lite:generateContent";
    if (!http.begin(client, url)) {
        errOut = "HTTPS begin failed";
        return false;
    }
    http.addHeader("Content-Type", "application/json");
    http.addHeader("x-goog-api-key", apiKey);

    const char* body = "{\"contents\":[{\"parts\":[{\"text\":\"OK\"}]}],\"generationConfig\":{\"maxOutputTokens\":256}}";
    int code = http.POST(body);
    String resp = http.getString();
    http.end();

    if (code == 200) {
        JsonDocument doc;
        if (!deserializeJson(doc, resp) && doc["candidates"].is<JsonArray>() && doc["candidates"].size() > 0) {
            return true;
        }
        Serial.printf("[ART-VERIFY] Unexpected 200 body: %.200s\n", resp.c_str());
        errOut = "Unexpected Gemini response";
        return false;
    }

    JsonDocument errDoc;
    if (!deserializeJson(errDoc, resp) && errDoc["error"]["message"].is<const char*>()) {
        errOut = errDoc["error"]["message"].as<String>();
    } else {
        errOut = "Gemini HTTP " + String(code);
    }
    return false;
}

static void ditherCanvasToS6(M5Canvas& cv, uint8_t* out) {
    static const int16_t PAL[6][3] = {
        {  0,   0,   0}, // 0 Black
        {255, 255, 255}, // 1 White
        {245, 220,  20}, // 2 Yellow
        {210,  35,  35}, // 3 Red
        { 30,  75, 200}, // 4 Blue
        { 35, 145,  60}  // 5 Green
    };
    memset(out, 0, 12);
    memcpy(out, "S6IM", 4);
    out[4] = SCREEN_W & 0xFF; out[5] = SCREEN_W >> 8;
    out[6] = SCREEN_H & 0xFF; out[7] = SCREEN_H >> 8;
    out[8] = 4;

    int16_t* errCur = (int16_t*)ps_calloc((SCREEN_W + 2) * 3, sizeof(int16_t));
    int16_t* errNxt = (int16_t*)ps_calloc((SCREEN_W + 2) * 3, sizeof(int16_t));
    if (!errCur || !errNxt) {
        if (errCur) free(errCur);
        if (errNxt) free(errNxt);
        size_t pos = 12;
        for (int y = 0; y < SCREEN_H; ++y) {
            for (int x = 0; x < SCREEN_W; x += 2) {
                uint8_t p0 = s6IndexFrom565(cv.readPixel(x, y));
                uint8_t p1 = s6IndexFrom565(cv.readPixel(x + 1, y));
                out[pos++] = (uint8_t)((p0 << 4) | p1);
            }
        }
        return;
    }

    size_t pos = 12;
    for (int y = 0; y < SCREEN_H; ++y) {
        memset(errNxt, 0, (SCREEN_W + 2) * 3 * sizeof(int16_t));
        uint8_t pair = 0;
        for (int x = 0; x < SCREEN_W; ++x) {
            uint16_t c = cv.readPixel(x, y);
            int r = ((c >> 11) & 0x1F) * 255 / 31 + errCur[(x + 1) * 3 + 0];
            int g = ((c >>  5) & 0x3F) * 255 / 63 + errCur[(x + 1) * 3 + 1];
            int b = ( c        & 0x1F) * 255 / 31 + errCur[(x + 1) * 3 + 2];
            r = constrain(r, 0, 255); g = constrain(g, 0, 255); b = constrain(b, 0, 255);

            int best = 0;
            int bestD = 0x7FFFFFFF;
            for (int i = 0; i < 6; ++i) {
                int dr = r - PAL[i][0], dg = g - PAL[i][1], db = b - PAL[i][2];
                int d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
                if (d < bestD) { bestD = d; best = i; }
            }
            int er = r - PAL[best][0], eg = g - PAL[best][1], eb = b - PAL[best][2];
            errCur[(x + 2) * 3 + 0] += (er * 7) / 16;
            errCur[(x + 2) * 3 + 1] += (eg * 7) / 16;
            errCur[(x + 2) * 3 + 2] += (eb * 7) / 16;
            errNxt[(x + 0) * 3 + 0] += (er * 3) / 16;
            errNxt[(x + 0) * 3 + 1] += (eg * 3) / 16;
            errNxt[(x + 0) * 3 + 2] += (eb * 3) / 16;
            errNxt[(x + 1) * 3 + 0] += (er * 5) / 16;
            errNxt[(x + 1) * 3 + 1] += (eg * 5) / 16;
            errNxt[(x + 1) * 3 + 2] += (eb * 5) / 16;
            errNxt[(x + 2) * 3 + 0] += (er * 1) / 16;
            errNxt[(x + 2) * 3 + 1] += (eg * 1) / 16;
            errNxt[(x + 2) * 3 + 2] += (eb * 1) / 16;

            if ((x & 1) == 0) pair = (uint8_t)(best << 4);
            else out[pos++] = (uint8_t)(pair | best);
        }
        int16_t* tmp = errCur; errCur = errNxt; errNxt = tmp;
    }
    free(errCur);
    free(errNxt);
}

static bool decodeImageAndSaveDailyArt(ConfigManager& cfgMgr, ContentStore& store,
                                         const char* ymd, uint32_t epoch,
                                         const uint8_t* imgBuf, size_t imgLen,
                                         const char* greetingTitle);

static bool tryGenerateImageModelOnDevice(ConfigManager& cfgMgr, ContentStore& store,
                                          const String& apiKey, const char* ymd,
                                          const CityConfig& city, bool force) {
    String prompt = "Create a vivid, high-contrast 3:2 landscape greeting card illustration for Date=" + String(ymd) +
                    ", City=" + String(city.name) + ", Country=" + String(city.country) +
                    ". Depict today's specific festival, holiday, or seasonal moment (for example on Dec 25: a glowing decorated Christmas tree, ornaments, gifts, and snow). "
                    "Use bold e-ink friendly colors (red, yellow, green, blue, black, white) and blend a short warm greeting smoothly into the open sky with no box behind the text. "
                    "Do NOT include the city or country name in the greeting text.";
    if (force) prompt += " Variation seed=" + String((unsigned long)esp_random()) + ".";

    JsonDocument reqDoc;
    reqDoc["contents"][0]["parts"][0]["text"] = prompt;
    reqDoc["generationConfig"]["responseModalities"][0] = "IMAGE";
    String reqBody;
    serializeJson(reqDoc, reqBody);

    WiFiClientSecure client;
    client.setCACertBundle(rootca_crt_bundle_start);
    HTTPClient http;
    http.setTimeout(30000);
    const char* urls[3] = {
        "https://generativelanguage.googleapis.com/v1beta/models/gemini-3.1-flash-image:generateContent",
        "https://generativelanguage.googleapis.com/v1beta/models/gemini-3.1-flash-image-preview:generateContent",
        "https://generativelanguage.googleapis.com/v1beta/models/gemini-2.5-flash-image:generateContent"
    };
    int code = -1;
    String resp;
    for (int u = 0; u < 3; ++u) {
        Serial.printf("[ART-IMG] Trying %s...\n", urls[u]);
        if (!http.begin(client, urls[u])) continue;
        http.addHeader("Content-Type", "application/json");
        http.addHeader("x-goog-api-key", apiKey);
        code = http.POST(reqBody);
        Serial.printf("[ART-IMG] HTTP %d\n", code);
        if (code == 200) {
            resp = http.getString();
            http.end();
            break;
        }
        String errBody = http.getString();
        Serial.printf("[ART-IMG] Err body: %.200s\n", errBody.c_str());
        http.end();
        if (code != 404) return false;
    }
    if (code != 200) return false;

    int dPos = resp.indexOf("\"data\"");
    if (dPos < 0) return false;
    int q1 = resp.indexOf('"', resp.indexOf(':', dPos) + 1);
    int q2 = (q1 >= 0) ? resp.indexOf('"', q1 + 1) : -1;
    if (q1 < 0 || q2 <= q1 + 64) return false;

    String b64 = resp.substring(q1 + 1, q2);
    resp = String();

    size_t maxDec = (b64.length() * 3) / 4 + 8;
    uint8_t* imgBuf = (uint8_t*)ps_malloc(maxDec);
    if (!imgBuf) return false;
    size_t imgLen = 0;
    int brc = mbedtls_base64_decode(imgBuf, maxDec, &imgLen, (const unsigned char*)b64.c_str(), b64.length());
    b64 = String();
    if (brc != 0 || imgLen < 128) {
        free(imgBuf);
        return false;
    }

    bool saved = decodeImageAndSaveDailyArt(cfgMgr, store, ymd, (uint32_t)time(nullptr), imgBuf, imgLen, nullptr);
    free(imgBuf);
    return saved;
}

static void drawDitheredSky(M5Canvas& cv, uint16_t topCol, uint16_t botCol, int hLimit = SCREEN_H) {
    static const uint8_t bayer4[4][4] = {
        { 0,  8,  2, 10},
        {12,  4, 14,  6},
        { 3, 11,  1,  9},
        {15,  7, 13,  5}
    };
    for (int y = 0; y < hLimit; ++y) {
        int t = (y * 16) / max(1, hLimit);
        for (int x = 0; x < SCREEN_W; ++x) {
            cv.drawPixel(x, y, (t > bayer4[y & 3][x & 3]) ? botCol : topCol);
        }
    }
}

static void drawStarBurst(M5Canvas& cv, int cx, int cy, int ro, int ri, int n, uint16_t col) {
    for (int i = 0; i < n * 2; ++i) {
        float a0 = (float)i * 3.14159265f / (float)n - 1.5707963f;
        float a1 = (float)(i + 1) * 3.14159265f / (float)n - 1.5707963f;
        int r0 = (i % 2 == 0) ? ro : ri;
        int r1 = (i % 2 == 0) ? ri : ro;
        cv.fillTriangle(cx, cy,
                        cx + (int)roundf(cosf(a0) * r0), cy + (int)roundf(sinf(a0) * r0),
                        cx + (int)roundf(cosf(a1) * r1), cy + (int)roundf(sinf(a1) * r1), col);
    }
}

static void drawGreetingText(M5Canvas& cv, const char* title, const char* sub,
                             int cx, int ty, uint16_t col, uint16_t haloCol) {
    if (title && title[0]) {
        const lgfx::IFont* tFonts[4] = {
            &fonts::FreeSerifBold24pt7b, &fonts::FreeSerifBold18pt7b,
            &fonts::FreeSerifBold12pt7b, &fonts::FreeSerifBold9pt7b
        };
        const lgfx::IFont* tf = tFonts[3];
        for (int i = 0; i < 4; ++i) {
            cv.setFont(tFonts[i]);
            if (cv.textWidth(title) <= SCREEN_W - 40) { tf = tFonts[i]; break; }
        }
        cv.setFont(tf);
        int tw = (int)cv.textWidth(title);
        int tcx = constrain(cx, 20 + tw / 2, SCREEN_W - 20 - tw / 2);
        cv.setTextDatum(middle_center);
        cv.setTextColor(haloCol);
        for (int dx = -2; dx <= 2; ++dx)
            for (int dy = -2; dy <= 2; ++dy)
                if (dx || dy) cv.drawString(title, tcx + dx, ty + dy);
        cv.setTextColor(col);
        cv.drawString(title, tcx, ty);
    }
    if (sub && sub[0]) {
        cv.setFont(&fonts::FreeSansBold12pt7b);
        if (cv.textWidth(sub) > SCREEN_W - 40) cv.setFont(&fonts::FreeSansBold9pt7b);
        int sw = (int)cv.textWidth(sub);
        int scx = constrain(cx, 20 + sw / 2, SCREEN_W - 20 - sw / 2);
        cv.setTextDatum(middle_center);
        cv.setTextColor(haloCol);
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                if (dx || dy) cv.drawString(sub, scx + dx, ty + 34 + dy);
        cv.setTextColor(col);
        cv.drawString(sub, scx, ty + 34);
    }
}

static bool decodeImageAndSaveDailyArt(ConfigManager& cfgMgr, ContentStore& store,
                                         const char* ymd, uint32_t epoch,
                                         const uint8_t* imgBuf, size_t imgLen,
                                         const char* greetingTitle) {
    M5Canvas cv(&M5.Display);
    cv.setPsram(true);
    cv.setColorDepth(16);
    if (!cv.createSprite(SCREEN_W, SCREEN_H)) return false;
    cv.fillSprite(S6_WHITE);

    bool isPng = (imgLen > 24 && imgBuf[0] == 0x89 && imgBuf[1] == 0x50);
    bool drawn = false;
    if (isPng) {
        uint32_t pw = ((uint32_t)imgBuf[16] << 24) | ((uint32_t)imgBuf[17] << 16) | ((uint32_t)imgBuf[18] << 8) | imgBuf[19];
        uint32_t ph = ((uint32_t)imgBuf[20] << 24) | ((uint32_t)imgBuf[21] << 16) | ((uint32_t)imgBuf[22] << 8) | imgBuf[23];
        float sc = (pw > 0 && ph > 0) ? max((float)SCREEN_W / (float)pw, (float)SCREEN_H / (float)ph) : 1.0f;
        int dx = (pw > 0) ? (SCREEN_W - (int)roundf((float)pw * sc)) / 2 : 0;
        int dy = (ph > 0) ? (SCREEN_H - (int)roundf((float)ph * sc)) / 2 : 0;
        drawn = cv.drawPng(imgBuf, imgLen, dx, dy, SCREEN_W, SCREEN_H, 0, 0, sc, sc);
    } else {
        uint16_t jw = 0, jh = 0;
        for (size_t p = 2; p + 8 < imgLen; ) {
            if (imgBuf[p] != 0xFF) { ++p; continue; }
            uint8_t marker = imgBuf[p + 1];
            if (marker == 0xC0 || marker == 0xC2) {
                jh = ((uint16_t)imgBuf[p + 5] << 8) | imgBuf[p + 6];
                jw = ((uint16_t)imgBuf[p + 7] << 8) | imgBuf[p + 8];
                break;
            }
            if (marker == 0xD8 || marker == 0xD9 || marker == 0x00 || (marker >= 0xD0 && marker <= 0xD7)) { p += 2; continue; }
            uint16_t segLen = ((uint16_t)imgBuf[p + 2] << 8) | imgBuf[p + 3];
            if (segLen < 2) break;
            p += 2 + segLen;
        }
        float sc = (jw > 0 && jh > 0) ? max((float)SCREEN_W / (float)jw, (float)SCREEN_H / (float)jh) : 1.0f;
        int dx = (jw > 0) ? (SCREEN_W - (int)roundf((float)jw * sc)) / 2 : 0;
        int dy = (jh > 0) ? (SCREEN_H - (int)roundf((float)jh * sc)) / 2 : 0;
        drawn = cv.drawJpg(imgBuf, imgLen, dx, dy, SCREEN_W, SCREEN_H, 0, 0, sc, sc);
    }

    bool saved = false;
    if (drawn) {
        if (greetingTitle && greetingTitle[0]) {
            uint32_t lumSum = 0;
            uint32_t lumCnt = 0;
            for (int y = 16; y <= 52; y += 6) {
                for (int x = 100; x <= 500; x += 20) {
                    uint16_t c = cv.readPixel(x, y);
                    uint8_t r = ((c >> 11) & 0x1F) * 255 / 31;
                    uint8_t g = ((c >>  5) & 0x3F) * 255 / 63;
                    uint8_t b = ( c        & 0x1F) * 255 / 31;
                    lumSum += (r * 3 + g * 4 + b * 2) / 9;
                    lumCnt++;
                }
            }
            uint32_t avgLum = lumCnt ? (lumSum / lumCnt) : 200;
            uint16_t fg = (avgLum < 135) ? S6_WHITE : S6_BLACK;
            uint16_t bg = (avgLum < 135) ? S6_BLACK : S6_WHITE;
            drawGreetingText(cv, greetingTitle, "", SCREEN_W / 2, 34, fg, bg);
        }

        const size_t totalBytes = 12 + (SCREEN_W / 2) * SCREEN_H;
        uint8_t* out = (uint8_t*)ps_malloc(totalBytes);
        if (out) {
            ditherCanvasToS6(cv, out);
            uint32_t saveEp = (epoch > 1700000000UL) ? epoch : (uint32_t)time(nullptr);
            saved = store.saveDailyArtGeneration(ymd, saveEp, out, totalBytes);
            if (saved) cfgMgr.setLastDailyArtDate(ymd);
            free(out);
        }
    }
    cv.deleteSprite();
    return saved;
}

static bool tryGeneratePollinationsOnDevice(ConfigManager& cfgMgr, ContentStore& store,
                                            const String& apiKey, const struct tm& nowTm,
                                            const char* ymd, const CityConfig& city, bool force,
                                            char* errOut, size_t errSz) {
    int hr = nowTm.tm_hour;
    const char* tod = (hr >= 5 && hr < 12) ? "morning" :
                      (hr >= 12 && hr < 17) ? "afternoon" :
                      (hr >= 17 && hr < 20) ? "evening" : "night";
    char timeCtx[32];
    snprintf(timeCtx, sizeof(timeCtx), "%02d:%02d (%s)", nowTm.tm_hour, nowTm.tm_min, tod);

    String scene = "warm " + String(tod) + " scene reflecting local culture, season, and festivities in " +
                   String(city.name) + ", " + String(city.country) + " on " + String(ymd) + ", open sky at top";
    String greeting = "Warm Wishes!";

    String metaPrompt = "Context: Date=" + String(ymd) + ", LocalTime=" + String(timeCtx) +
                        ", City=" + String(city.name) + ", Country=" + String(city.country) +
                        ". Consider the time of day (" + String(tod) + " lighting/mood), time of year/season, "
                        "and any local or global festivals or major events today in that region. "
                        "Return ONLY JSON: {\"scene\":\"12-18 word vivid visual scene capturing " + String(tod) +
                        " lighting, local " + String(city.name) + " " + String(city.country) +
                        " culture/season/festival/events on " + String(ymd) + ", open sky at top\","
                        "\"greeting\":\"2-4 word warm contextual greeting for today, devoid of place names, dates, or time words\"}";
    if (force) {
        metaPrompt += " Pick a fresh creative angle/theme (variation #" + String((unsigned long)(esp_random() % 1000)) + ").";
    }

    String jsonTxt;
    {
        WiFiClientSecure client;
        client.setCACertBundle(rootca_crt_bundle_start);

        if (ConfigManager::isValidGeminiApiKeyFormat(apiKey)) {
            JsonDocument reqDoc;
            reqDoc["contents"][0]["parts"][0]["text"] = metaPrompt;
            reqDoc["generationConfig"]["responseMimeType"] = "application/json";
            String reqBody;
            serializeJson(reqDoc, reqBody);

            HTTPClient http;
            http.setTimeout(15000);
            if (http.begin(client, "https://generativelanguage.googleapis.com/v1beta/models/gemini-3.5-flash-lite:generateContent")) {
                http.addHeader("Content-Type", "application/json");
                http.addHeader("x-goog-api-key", apiKey);
                int code = http.POST(reqBody);
                if (code == 200) {
                    String resp = http.getString();
                    JsonDocument doc;
                    if (!deserializeJson(doc, resp)) {
                        JsonArray parts = doc["candidates"][0]["content"]["parts"];
                        for (JsonObject p : parts) {
                            if (!p["thought"].as<bool>() && p["text"].is<const char*>()) {
                                jsonTxt += p["text"].as<const char*>();
                            }
                        }
                    }
                }
                http.end();
            }
        }

        if (jsonTxt.length() == 0) {
            HTTPClient http;
            http.setTimeout(15000);
            http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
            String tUrl = "https://text.pollinations.ai/" + urlEncodeParam(metaPrompt.c_str());
            if (http.begin(client, tUrl)) {
                int code = http.GET();
                if (code == 200) jsonTxt = http.getString();
                http.end();
            }
        }
    }

    int jb = jsonTxt.indexOf('{');
    int je = jsonTxt.lastIndexOf('}');
    if (jb >= 0 && je > jb) {
        JsonDocument mj;
        if (!deserializeJson(mj, jsonTxt.substring(jb, je + 1))) {
            if (mj["scene"].is<const char*>()) scene = mj["scene"].as<String>();
            if (mj["greeting"].is<const char*>()) greeting = mj["greeting"].as<String>();
        }
    }

    scene.replace("\n", " ");
    scene.replace("\r", " ");
    scene.trim();
    if (scene.length() > 180) scene = scene.substring(0, 180);

    String imgPrompt = scene + ", full-bleed edge-to-edge 3:2 landscape illustration, no border, no frame, "
                       "no text, bold red yellow green blue black white colors";
    String pUrl = "https://image.pollinations.ai/prompt/" + urlEncodeParam(imgPrompt.c_str()) +
                  "?width=600&height=400&nologo=true";
    if (force) pUrl += "&seed=" + String((unsigned long)(esp_random() % 1000000UL));

    WiFiClientSecure imgClient;
    imgClient.setCACertBundle(rootca_crt_bundle_start);
    HTTPClient http;
    http.setTimeout(45000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    Serial.printf("[ART-POL] Fetching Pollinations (%s) URL len=%d...\n", ymd, (int)pUrl.length());
    if (!http.begin(imgClient, pUrl)) {
        if (errOut && errSz > 0) snprintf(errOut, errSz, "Pollinations HTTPS begin failed");
        return false;
    }
    http.addHeader("User-Agent", "M5PaperDesk/1.0");
    int code = http.GET();
    Serial.printf("[ART-POL] HTTP %d\n", code);
    if (code != 200) {
        String eBody = http.getString();
        Serial.printf("[ART-POL] Err: %.200s\n", eBody.c_str());
        if (errOut && errSz > 0) snprintf(errOut, errSz, "Pollinations HTTP %d", code);
        http.end();
        return false;
    }

    struct PsramStream : public Stream {
        uint8_t* buf = nullptr;
        size_t len = 0;
        size_t cap = 0;
        bool oom = false;
        int available() override { return 0; }
        int read() override { return -1; }
        int peek() override { return -1; }
        size_t write(uint8_t b) override { return write(&b, 1); }
        size_t write(const uint8_t* data, size_t size) override {
            if (oom || size == 0) return 0;
            const size_t maxBytes = 2097152;
            if (len + size > cap) {
                if (len + size > maxBytes) { oom = true; return 0; }
                size_t newCap = cap ? cap : 65536;
                while (newCap < len + size) newCap = min(maxBytes, newCap * 2);
                uint8_t* nb = (uint8_t*)ps_realloc(buf, newCap);
                if (!nb) { oom = true; return 0; }
                buf = nb;
                cap = newCap;
            }
            memcpy(buf + len, data, size);
            len += size;
            return size;
        }
    } pStream;

    int wr = http.writeToStream(&pStream);
    http.end();
    Serial.printf("[ART-POL] writeToStream=%d bytes=%u oom=%d\n", wr, (unsigned)pStream.len, (int)pStream.oom);

    if (pStream.oom || pStream.len < 128) {
        if (errOut && errSz > 0) snprintf(errOut, errSz, "Pollinations stream %d (%uB)", wr, (unsigned)pStream.len);
        if (pStream.buf) free(pStream.buf);
        return false;
    }
    struct tm cpTm = nowTm;
    uint32_t ep = (uint32_t)mktime(&cpTm);
    bool saved = decodeImageAndSaveDailyArt(cfgMgr, store, ymd, ep, pStream.buf, pStream.len, greeting.c_str());
    Serial.printf("[ART-POL] decode/save=%d\n", (int)saved);
    if (!saved && errOut && errSz > 0) snprintf(errOut, errSz, "Pollinations decode/save failed");
    free(pStream.buf);
    return saved;
}

static void renderCuratedScene(M5Canvas& cv, const JsonDocument& artDoc, uint32_t seed) {
    const char* scene = artDoc["scene"] | "sunrise";
    uint16_t sky1   = s6ColorFromName(artDoc["sky"] | "blue");
    uint16_t sky2   = s6ColorFromName(artDoc["sky2"] | "white");
    uint16_t ground = s6ColorFromName(artDoc["ground"] | "green");
    uint16_t accent = s6ColorFromName(artDoc["accent"] | "red");
    const char* title = artDoc["title"] | "Warm Wishes";
    const char* sub   = artDoc["subtitle"] | "";

    uint32_t rng = seed | 1U;
    auto rnd = [&](int mod) -> int {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (int)(rng % (uint32_t)max(1, mod));
    };

    if (strcmp(scene, "christmas") == 0) {
        drawDitheredSky(cv, S6_BLUE, S6_BLACK, 320);
        for (int i = 0; i < 65; ++i) {
            int sx = rnd(SCREEN_W), sy = rnd(295);
            cv.fillCircle(sx, sy, (i % 5 == 0) ? 2 : 1, S6_WHITE);
        }
        cv.fillEllipse(150, 395, 260, 95, S6_WHITE);
        cv.fillEllipse(470, 405, 260, 105, S6_WHITE);
        cv.drawEllipse(150, 395, 260, 95, S6_BLUE);
        cv.drawEllipse(470, 405, 260, 105, S6_BLUE);

        int tx = 415;
        cv.fillRect(tx - 16, 315, 32, 48, S6_BLACK);
        cv.fillTriangle(tx, 200, tx - 110, 325, tx + 110, 325, S6_GREEN);
        cv.fillTriangle(tx, 155, tx - 88,  265, tx + 88,  265, S6_GREEN);
        cv.fillTriangle(tx, 118, tx - 64,  210, tx + 64,  210, S6_GREEN);
        cv.fillTriangle(tx,  86, tx - 40,  156, tx + 40,  156, S6_GREEN);
        drawStarBurst(cv, tx, 78, 22, 9, 5, S6_YELLOW);
        const uint16_t ornCols[3] = {S6_RED, S6_YELLOW, S6_WHITE};
        const int ox[11] = {-12, 16, -28, 8, 30, -45, -8, 26, 48, -66, 62};
        const int oy[11] = {136, 144, 184, 178, 192, 236, 228, 242, 248, 294, 298};
        for (int i = 0; i < 11; ++i) {
            int jx = ox[i] + rnd(7) - 3;
            cv.fillCircle(tx + jx, oy[i], 6, ornCols[i % 3]);
            cv.drawCircle(tx + jx, oy[i], 6, S6_BLACK);
        }
        cv.fillRect(tx - 82, 332, 44, 34, S6_RED);
        cv.drawRect(tx - 82, 332, 44, 34, S6_BLACK);
        cv.fillRect(tx - 63, 332, 6, 34, S6_YELLOW);
        cv.fillRect(tx - 82, 346, 44, 6, S6_YELLOW);

        cv.fillRect(tx + 34, 338, 38, 28, S6_BLUE);
        cv.drawRect(tx + 34, 338, 38, 28, S6_BLACK);
        cv.fillRect(tx + 50, 338, 6, 28, S6_WHITE);
        cv.fillRect(tx + 34, 349, 38, 6, S6_WHITE);

        cv.fillCircle(135, 324, 30, S6_WHITE); cv.drawCircle(135, 324, 30, S6_BLACK);
        cv.fillCircle(135, 280, 22, S6_WHITE); cv.drawCircle(135, 280, 22, S6_BLACK);
        cv.fillCircle(135, 246, 15, S6_WHITE); cv.drawCircle(135, 246, 15, S6_BLACK);
        cv.fillRect(118, 230, 34, 4, S6_BLACK);
        cv.fillRect(123, 212, 24, 18, S6_BLACK);
        cv.fillRect(123, 226, 24, 4, S6_RED);
        cv.fillRect(116, 260, 38, 6, S6_RED);
        cv.fillTriangle(135, 245, 135, 250, 150, 247, S6_RED);

        drawGreetingText(cv, title, sub, 175, 76, S6_WHITE, S6_BLACK);
    } else if (strcmp(scene, "diwali") == 0) {
        drawDitheredSky(cv, S6_BLACK, S6_BLUE, SCREEN_H);
        for (int i = 0; i < 45; ++i) drawStarBurst(cv, rnd(SCREEN_W), rnd(180), 4, 2, 4, S6_YELLOW);
        for (int lx : {90, 510}) {
            cv.drawFastVLine(lx, 0, 55, S6_YELLOW);
            cv.fillRoundRect(lx - 18, 55, 36, 48, 8, S6_RED);
            cv.fillRect(lx - 10, 65, 20, 28, S6_YELLOW);
            cv.drawRoundRect(lx - 18, 55, 36, 48, 8, S6_BLACK);
        }
        drawStarBurst(cv, 300, 315, 95, 55, 12, S6_RED);
        drawStarBurst(cv, 300, 315, 68, 38, 12, S6_YELLOW);
        cv.fillCircle(300, 315, 32, S6_GREEN);
        cv.fillArc(300, 275, 85, 0, 0, 180, S6_RED);
        cv.fillEllipse(300, 275, 85, 14, S6_YELLOW);
        cv.fillTriangle(300, 195, 282, 265, 318, 265, S6_YELLOW);
        cv.fillTriangle(300, 220, 290, 265, 310, 265, S6_RED);
        drawGreetingText(cv, title, sub, 300, 72, S6_YELLOW, S6_BLACK);
    } else if (strcmp(scene, "eid") == 0) {
        drawDitheredSky(cv, S6_BLACK, S6_BLUE, 340);
        for (int i = 0; i < 40; ++i) cv.fillCircle(rnd(SCREEN_W), rnd(220), (i % 4 == 0) ? 2 : 1, S6_YELLOW);
        cv.fillCircle(460, 110, 38, S6_YELLOW);
        cv.fillCircle(478, 100, 34, S6_BLACK);
        drawStarBurst(cv, 515, 95, 10, 4, 5, S6_YELLOW);
        cv.fillRect(0, 320, SCREEN_W, 80, S6_BLACK);
        cv.fillCircle(300, 290, 65, S6_BLACK);
        cv.fillTriangle(300, 200, 285, 232, 315, 232, S6_BLACK);
        cv.fillRect(190, 230, 18, 90, S6_BLACK);
        cv.fillRect(392, 230, 18, 90, S6_BLACK);
        cv.fillTriangle(199, 205, 188, 230, 210, 230, S6_YELLOW);
        cv.fillTriangle(401, 205, 390, 230, 412, 230, S6_YELLOW);
        drawGreetingText(cv, title, sub, 230, 90, S6_WHITE, S6_BLACK);
    } else if (strcmp(scene, "new_year") == 0) {
        drawDitheredSky(cv, S6_BLACK, S6_BLUE, 330);
        const uint16_t fwCols[3] = {S6_YELLOW, S6_RED, S6_GREEN};
        const int fwx[3] = {120, 470, 310};
        const int fwy[3] = {140, 130, 210};
        for (int k = 0; k < 3; ++k) {
            drawStarBurst(cv, fwx[k], fwy[k], 58, 12, 12, fwCols[k]);
            for (int r = 0; r < 16; ++r) {
                float a = r * 0.3927f;
                cv.fillCircle(fwx[k] + (int)(cosf(a) * 68), fwy[k] + (int)(sinf(a) * 68), 3, S6_WHITE);
            }
        }
        cv.fillRect(0, 330, SCREEN_W, 70, S6_BLACK);
        drawGreetingText(cv, title, sub, 300, 72, S6_YELLOW, S6_BLACK);
    } else if (strcmp(scene, "holi") == 0) {
        drawDitheredSky(cv, S6_WHITE, S6_YELLOW, SCREEN_H);
        const uint16_t hCols[4] = {S6_RED, S6_BLUE, S6_GREEN, S6_YELLOW};
        for (int i = 0; i < 18; ++i) {
            uint16_t c = hCols[i % 4];
            int px = 50 + rnd(500), py = 140 + rnd(220), pr = 22 + rnd(36);
            cv.fillCircle(px, py, pr, c);
            for (int d = 0; d < 6; ++d) cv.fillCircle(px + rnd(80) - 40, py + rnd(80) - 40, 4 + rnd(6), c);
        }
        drawGreetingText(cv, title, sub, 300, 78, S6_BLACK, S6_WHITE);
    } else {
        drawDitheredSky(cv, sky1, sky2, 260);
        cv.fillCircle(300, 230, 56, S6_YELLOW);
        cv.drawCircle(300, 230, 56, S6_RED);
        cv.fillEllipse(140, 290, 220, 70, ground);
        cv.fillEllipse(460, 295, 230, 75, ground);
        cv.fillRect(0, 285, SCREEN_W, 115, S6_BLUE);
        for (int ry = 300; ry < 390; ry += 18) {
            int rw = 160 - (ry - 300);
            cv.fillRect(300 - rw / 2, ry, rw, 5, S6_YELLOW);
        }
        for (int bx : {120, 165, 440}) {
            cv.drawArc(bx, 140, 14, 12, 200, 340, S6_BLACK);
            cv.drawArc(bx + 22, 140, 14, 12, 200, 340, S6_BLACK);
        }
        (void)accent;
        drawGreetingText(cv, title, sub, 300, 76, S6_BLACK, S6_WHITE);
    }
}

bool NetSync::generateDailyArtOnDevice(ConfigManager& cfgMgr, ContentStore& store,
                                       const DeviceConfig& cfg, const struct tm& nowTm,
                                       const char* ymd, bool force,
                                       char* errOut, size_t errSz) {
    auto setErr = [&](const char* msg) {
        if (errOut && errSz > 0) { snprintf(errOut, errSz, "%s", msg); }
    };
    String apiKey = cfgMgr.getGeminiApiKey();
    bool hasGemini = ConfigManager::isValidGeminiApiKeyFormat(apiKey);

    uint8_t ci = cfg.active_city_1 < cfg.city_count ? cfg.active_city_1 : 0;
    const CityConfig& city = cfg.cities[ci];

    // 1) Default: Pollinations.ai (uses Gemini text helper if valid key is set, else text.pollinations.ai)
    if (tryGeneratePollinationsOnDevice(cfgMgr, store, apiKey, nowTm, ymd, city, force, errOut, errSz)) {
        if (errOut && errSz > 0) errOut[0] = '\0';
        Serial.printf("[ART-POL] Saved Pollinations daily.s6 (%s)\n", ymd);
        return true;
    }

    // 2) Fallback: Gemini (only if a valid API key is configured)
    if (!hasGemini) {
        if (errOut && errSz > 0 && errOut[0] == '\0') setErr("Pollinations fetch failed");
        return false;
    }

    if (tryGenerateImageModelOnDevice(cfgMgr, store, apiKey, ymd, city, force)) {
        if (errOut && errSz > 0) errOut[0] = '\0';
        Serial.printf("[ART-IMG] Saved image-model daily.s6 (%s)\n", ymd);
        return true;
    }

    // Do not overwrite an existing cached image for today with the simple geometric fallback
    PhotoEntry existing;
    if (cfgMgr.getLastDailyArtDate() == ymd && store.resolveDailyArt(existing)) {
        return false;
    }

    String prompt = "For Date=" + String(ymd) + ", City=" + String(city.name) + ", Country=" + String(city.country) +
                    " (use location ONLY as context for local festivals/season; do NOT mention the city or country name in title or subtitle), "
                    "pick the most fitting greeting-card scene. "
                    "Return ONLY JSON: {\"scene\":\"christmas|diwali|eid|new_year|holi|sunrise\","
                    "\"sky\":\"blue|black|yellow|red|white\",\"sky2\":\"white|blue|yellow|red|black\","
                    "\"ground\":\"green|white|yellow|black\",\"accent\":\"red|yellow|blue|green\","
                    "\"title\":\"Short Festive Greeting (2-4 words, no city name)\","
                    "\"subtitle\":\"Warm 3-6 word subtitle (no city name)\"}.";
    if (force) {
        prompt += " Variation seed=" + String((unsigned long)esp_random()) + ".";
    }

    JsonDocument reqDoc;
    JsonArray contents = reqDoc["contents"].to<JsonArray>();
    JsonObject c0 = contents.add<JsonObject>();
    JsonArray parts = c0["parts"].to<JsonArray>();
    parts.add<JsonObject>()["text"] = prompt;
    JsonObject gcfg = reqDoc["generationConfig"].to<JsonObject>();
    gcfg["responseMimeType"] = "application/json";

    String reqBody;
    serializeJson(reqDoc, reqBody);

    WiFiClientSecure client;
    client.setCACertBundle(rootca_crt_bundle_start);
    HTTPClient http;
    http.setTimeout(30000);

    String url = "https://generativelanguage.googleapis.com/v1beta/models/gemini-3.5-flash-lite:generateContent";
    Serial.printf("[ART-DEV] Calling Gemini 3.5 Flash Lite (key len=%d, prefix=%.4s)...\n",
                  (int)apiKey.length(), apiKey.c_str());

    int code = -1;
    String resp;
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!http.begin(client, url)) {
            Serial.println("[ART-DEV] http.begin failed");
            setErr("HTTPS begin failed");
            return false;
        }
        http.addHeader("Content-Type", "application/json");
        http.addHeader("x-goog-api-key", apiKey);
        code = http.POST(reqBody);
        Serial.printf("[ART-DEV] HTTP %d\n", code);
        if (code == 200) {
            resp = http.getString();
            http.end();
            break;
        }
        String errBody = http.getString();
        Serial.printf("[ART-DEV] Err body: %.200s\n", errBody.c_str());
        http.end();
        if (code == 503 && attempt == 0) {
            delay(1500);
            continue;
        }
        JsonDocument errDoc;
        if (!deserializeJson(errDoc, errBody) && errDoc["error"]["message"].is<const char*>()) {
            char eb[64];
            snprintf(eb, sizeof(eb), "%d: %s", code, errDoc["error"]["message"].as<const char*>());
            setErr(eb);
        } else {
            char eb[64];
            snprintf(eb, sizeof(eb), "Gemini HTTP %d", code);
            setErr(eb);
        }
        return false;
    }

    JsonDocument respDoc;
    DeserializationError rerr = deserializeJson(respDoc, resp);
    if (rerr) {
        Serial.printf("[ART-DEV] resp JSON err: %s\n", rerr.c_str());
        setErr("Resp JSON error");
        return false;
    }

    String artJsonStr;
    JsonArray respParts = respDoc["candidates"][0]["content"]["parts"].as<JsonArray>();
    for (JsonObject pt : respParts) {
        if (pt["thought"] | false) continue;
        const char* txt = pt["text"] | "";
        if (strlen(txt) >= 10) {
            artJsonStr = txt;
            break;
        }
    }
    int fb = artJsonStr.indexOf('{');
    int lb = artJsonStr.lastIndexOf('}');
    if (fb < 0 || lb <= fb) {
        Serial.printf("[ART-DEV] No JSON object in text (len=%d)\n", artJsonStr.length());
        setErr("No JSON in Gemini reply");
        return false;
    }
    artJsonStr = artJsonStr.substring(fb, lb + 1);

    JsonDocument artDoc;
    DeserializationError aerr = deserializeJson(artDoc, artJsonStr);
    if (aerr) {
        Serial.printf("[ART-DEV] art JSON err: %s\n", aerr.c_str());
        setErr("Art JSON parse failed");
        return false;
    }

    M5Canvas cv(&M5.Display);
    cv.setPsram(true);
    cv.setColorDepth(16);
    if (!cv.createSprite(SCREEN_W, SCREEN_H)) { setErr("PSRAM sprite failed"); return false; }

    renderCuratedScene(cv, artDoc, (uint32_t)esp_random());

    const size_t totalBytes = 12 + (SCREEN_W / 2) * SCREEN_H;
    uint8_t* out = (uint8_t*)ps_malloc(totalBytes);
    bool saved = false;
    if (out) {
        memset(out, 0, 12);
        memcpy(out, "S6IM", 4);
        out[4] = SCREEN_W & 0xFF; out[5] = SCREEN_W >> 8;
        out[6] = SCREEN_H & 0xFF; out[7] = SCREEN_H >> 8;
        out[8] = 4;
        size_t pos = 12;
        for (int y = 0; y < SCREEN_H; ++y) {
            for (int x = 0; x < SCREEN_W; x += 2) {
                uint8_t p0 = s6IndexFrom565(cv.readPixel(x, y));
                uint8_t p1 = s6IndexFrom565(cv.readPixel(x + 1, y));
                out[pos++] = (uint8_t)((p0 << 4) | p1);
            }
        }
        saved = store.saveDailyArtGeneration(ymd, (uint32_t)time(nullptr), out, totalBytes);
        if (saved) {
            cfgMgr.setLastDailyArtDate(ymd);
            if (errOut && errSz > 0) errOut[0] = '\0';
            Serial.printf("[ART-DEV] Saved on-device daily.s6 (%s)\n", ymd);
        } else {
            setErr("Storage save failed");
        }
        free(out);
    } else {
        setErr("PSRAM alloc failed");
    }
    cv.deleteSprite();
    return saved;
}

bool NetSync::fetchDailyArtIfDue(ConfigManager& cfgMgr, HwManager& hw, ContentStore& store,
                                 const DeviceConfig& cfg, const struct tm& nowTm, bool force,
                                 char* errOut, size_t errSz) {
    (void)hw;
    if (errOut && errSz > 0) errOut[0] = '\0';
    char ymd[16];
    snprintf(ymd, sizeof(ymd), "%04d-%02d-%02d", nowTm.tm_year + 1900, nowTm.tm_mon + 1, nowTm.tm_mday);
    if (!force && cfgMgr.getLastDailyArtDate() == ymd) {
        return true;
    }
    return generateDailyArtOnDevice(cfgMgr, store, cfg, nowTm, ymd, force, errOut, errSz);
}
