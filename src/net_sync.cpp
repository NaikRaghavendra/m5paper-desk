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

bool NetSync::generateDailyArtOnDevice(ConfigManager& cfgMgr, ContentStore& store,
                                       const DeviceConfig& cfg, const char* ymd, bool force,
                                       char* errOut, size_t errSz) {
    auto setErr = [&](const char* msg) {
        if (errOut && errSz > 0) { snprintf(errOut, errSz, "%s", msg); }
    };
    String apiKey = cfgMgr.getGeminiApiKey();
    if (apiKey.length() < 10) { setErr("No Gemini key in NVS"); return false; }

    uint8_t ci = cfg.active_city_1 < cfg.city_count ? cfg.active_city_1 : 0;
    const CityConfig& city = cfg.cities[ci];

    static const char* STYLES[8] = {
        "Festive Mandala & Diya Radiance: concentric rings, starbursts, glowing flames, ornate corner borders",
        "Layered Paper-Cut Landscape: dithered sky gradient (bg->bg2), overlapping mountain polygons, rising sun/moon, birds, foreground silhouette",
        "Botanical Woodblock Print: stylized lotus/marigold blossoms (stars & arcs), flowing wave stems, leaf polygons, stippled dots",
        "Heritage Archway & Hanging Lanterns: temple/palace archways, pillars, hanging glowing lanterns, festive bunting, warm sky gradient",
        "Celestial Night Sky: deep blue-to-black dithered sky, crescent moon (overlapping circles), twinkling stars & dot constellations",
        "Folk Geometric Tapestry (Madhubani/Warli inspired): framed borders, rhythmic triangles/polys/rings, vibrant high-contrast motifs",
        "Sunrise Reflections Over Water: warm dithered sky gradient, shoreline polygon silhouette, shimmering horizontal wave ripples",
        "Bold Modernist Greeting Poster: dynamic asymmetric blocks, sweeping arcs, radiating starburst, crisp serif/sans typography"
    };
    const char* styleDesc = STYLES[esp_random() % 8];

    String prompt = "Design a rich, detailed 600x400 e-ink greeting-card illustration for Date=" + String(ymd) +
                    ", City=" + String(city.name) + ", Country=" + String(city.country) +
                    ". Celebrate today's local festival, cultural moment, or season. "
                    "Art direction: " + String(styleDesc) + ". ";
    if (force) {
        prompt += "Variation seed=" + String((unsigned long)esp_random()) + " (create a distinct, fresh composition). ";
    }
    prompt += "Return ONLY JSON: {\"bg\":\"color\",\"bg2\":\"optional bottom gradient color\","
              "\"shapes\":[{\"t\":\"rect|rrect|circle|ellipse|tri|line|arc|ring|star|poly|dots|wave\","
              "\"x\":0,\"y\":0,\"w\":0,\"h\":0,\"r\":0,\"rx\":0,\"ry\":0,"
              "\"x1\":0,\"y1\":0,\"x2\":0,\"y2\":0,\"x3\":0,\"y3\":0,"
              "\"a0\":0,\"a1\":180,\"ri\":0,\"n\":8,\"amp\":10,\"freq\":3,"
              "\"pts\":[[0,0]],\"c\":\"color\"}],"
              "\"texts\":[{\"s\":\"SHORT GREETING\",\"x\":300,\"y\":50,\"sz\":18,\"font\":\"serif|sans\",\"c\":\"white\",\"halo\":\"black\"}]}. "
              "Colors ONLY: black, white, yellow, red, blue, green. "
              "Use 35-55 layered shapes (background gradient bg->bg2, mid-ground scenery/polys, intricate focal stars/rings/waves, delicate dot accents) "
              "+ 1-2 short festive text lines placed cleanly over open sky/background with NO box behind text. Keep coordinates inside 0..600 x 0..400.";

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
    client.setInsecure();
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

    uint16_t bg1 = s6ColorFromName(artDoc["bg"] | "blue");
    if (artDoc["bg2"].is<const char*>()) {
        uint16_t bg2 = s6ColorFromName(artDoc["bg2"] | "white");
        static const uint8_t bayer4[4][4] = {
            { 0,  8,  2, 10},
            {12,  4, 14,  6},
            { 3, 11,  1,  9},
            {15,  7, 13,  5}
        };
        for (int y = 0; y < SCREEN_H; ++y) {
            int t = (y * 16) / SCREEN_H; // 0..15
            for (int x = 0; x < SCREEN_W; ++x) {
                cv.drawPixel(x, y, (t > bayer4[y & 3][x & 3]) ? bg2 : bg1);
            }
        }
    } else {
        cv.fillSprite(bg1);
    }

    JsonArray shapes = artDoc["shapes"].as<JsonArray>();
    for (JsonObject s : shapes) {
        const char* t = s["t"] | "";
        uint16_t col = s6ColorFromName(s["c"] | "black");
        if (strcmp(t, "rect") == 0) {
            cv.fillRect(s["x"] | 0, s["y"] | 0, s["w"] | 10, s["h"] | 10, col);
        } else if (strcmp(t, "rrect") == 0) {
            cv.fillRoundRect(s["x"] | 0, s["y"] | 0, s["w"] | 10, s["h"] | 10, s["r"] | 6, col);
        } else if (strcmp(t, "circle") == 0) {
            cv.fillCircle(s["x"] | 0, s["y"] | 0, s["r"] | 10, col);
        } else if (strcmp(t, "ellipse") == 0) {
            cv.fillEllipse(s["x"] | 0, s["y"] | 0, s["rx"] | 12, s["ry"] | 8, col);
        } else if (strcmp(t, "tri") == 0) {
            cv.fillTriangle(s["x1"] | 0, s["y1"] | 0, s["x2"] | 0, s["y2"] | 0, s["x3"] | 0, s["y3"] | 0, col);
        } else if (strcmp(t, "line") == 0) {
            cv.drawWideLine(s["x1"] | 0, s["y1"] | 0, s["x2"] | 0, s["y2"] | 0, (float)(s["r"] | 3), col);
        } else if (strcmp(t, "arc") == 0) {
            cv.fillArc(s["x"] | 0, s["y"] | 0, s["r"] | 20, s["ri"] | 10,
                       (float)(s["a0"] | 0), (float)(s["a1"] | 180), col);
        } else if (strcmp(t, "ring") == 0) {
            int r = s["r"] | 24;
            int w = s["w"] | 4;
            int ri = (s["ri"].is<int>()) ? (int)(s["ri"] | 0) : max(0, r - w);
            cv.fillArc(s["x"] | 0, s["y"] | 0, r, ri, 0.0f, 360.0f, col);
        } else if (strcmp(t, "star") == 0) {
            int cx = s["x"] | 300, cy = s["y"] | 200;
            int ro = s["r"] | 30;
            int ri = s["ri"] | (ro / 2);
            int n  = constrain((int)(s["n"] | 8), 3, 24);
            for (int i = 0; i < n * 2; ++i) {
                float a0 = (float)i * 3.14159265f / (float)n - 1.5707963f;
                float a1 = (float)(i + 1) * 3.14159265f / (float)n - 1.5707963f;
                int r0 = (i % 2 == 0) ? ro : ri;
                int r1 = (i % 2 == 0) ? ri : ro;
                cv.fillTriangle(cx, cy,
                                cx + (int)roundf(cosf(a0) * r0), cy + (int)roundf(sinf(a0) * r0),
                                cx + (int)roundf(cosf(a1) * r1), cy + (int)roundf(sinf(a1) * r1), col);
            }
        } else if (strcmp(t, "poly") == 0) {
            JsonArray pts = s["pts"].as<JsonArray>();
            int cnt = pts.size();
            if (cnt >= 3) {
                int x0 = pts[0][0] | 0, y0 = pts[0][1] | 0;
                for (int i = 1; i + 1 < cnt; ++i) {
                    int x1 = pts[i][0] | 0,     y1 = pts[i][1] | 0;
                    int x2 = pts[i + 1][0] | 0, y2 = pts[i + 1][1] | 0;
                    cv.fillTriangle(x0, y0, x1, y1, x2, y2, col);
                }
            }
        } else if (strcmp(t, "dots") == 0) {
            int bx = s["x"] | 0, by = s["y"] | 0;
            int bw = max(1, (int)(s["w"] | 100)), bh = max(1, (int)(s["h"] | 60));
            int dr = constrain((int)(s["r"] | 2), 1, 10);
            int dn = constrain((int)(s["n"] | 18), 1, 60);
            uint32_t rng = (uint32_t)(bx * 73856093 ^ by * 19349663 ^ dn * 83492791) | 1U;
            for (int i = 0; i < dn; ++i) {
                rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
                int dx = bx + (int)(rng % (uint32_t)bw);
                rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
                int dy = by + (int)(rng % (uint32_t)bh);
                cv.fillCircle(dx, dy, dr, col);
            }
        } else if (strcmp(t, "wave") == 0) {
            int wx = s["x"] | 0, wy = s["y"] | 200;
            int ww = max(10, (int)(s["w"] | 600));
            int amp = s["amp"] | 10;
            int freq = max(1, (int)(s["freq"] | 3));
            float th = (float)(s["r"] | 3);
            const int steps = 24;
            int px = wx, py = wy;
            for (int i = 1; i <= steps; ++i) {
                int nx = wx + (ww * i) / steps;
                int ny = wy + (int)roundf(sinf((float)i * 6.2831853f * (float)freq / (float)steps) * (float)amp);
                cv.drawWideLine(px, py, nx, ny, th, col);
                px = nx; py = ny;
            }
        }
    }

    JsonArray texts = artDoc["texts"].as<JsonArray>();
    for (JsonObject tx : texts) {
        const char* str = tx["s"] | "";
        if (!str[0]) continue;
        int x = tx["x"] | 300;
        int y = tx["y"] | 50;
        int sz = tx["sz"] | 12;
        bool useSerif = (strcmp(tx["font"] | "sans", "serif") == 0);
        uint16_t col = s6ColorFromName(tx["c"] | "white");
        const lgfx::IFont* f = useSerif ? (const lgfx::IFont*)&fonts::FreeSerifBold12pt7b
                                        : (const lgfx::IFont*)&fonts::FreeSansBold12pt7b;
        if (sz >= 22)      f = useSerif ? (const lgfx::IFont*)&fonts::FreeSerifBold24pt7b : (const lgfx::IFont*)&fonts::FreeSansBold24pt7b;
        else if (sz >= 16) f = useSerif ? (const lgfx::IFont*)&fonts::FreeSerifBold18pt7b : (const lgfx::IFont*)&fonts::FreeSansBold18pt7b;
        else if (sz <= 10) f = useSerif ? (const lgfx::IFont*)&fonts::FreeSerifBold9pt7b  : (const lgfx::IFont*)&fonts::FreeSansBold9pt7b;
        cv.setFont(f);
        cv.setTextDatum(middle_center);
        if (tx["halo"].is<const char*>()) {
            uint16_t hcol = s6ColorFromName(tx["halo"]);
            cv.setTextColor(hcol);
            for (int dx = -1; dx <= 1; ++dx)
                for (int dy = -1; dy <= 1; ++dy)
                    if (dx || dy) cv.drawString(str, x + dx, y + dy);
        }
        cv.setTextColor(col);
        cv.drawString(str, x, y);
    }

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

    if (cfgMgr.hasGeminiApiKey()) {
        return generateDailyArtOnDevice(cfgMgr, store, cfg, ymd, force, errOut, errSz);
    }
    if (strlen(cfg.daily_art_url) < 8) {
        if (errOut && errSz > 0) snprintf(errOut, errSz, "No Gemini key or Art URL");
        return false;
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
        ok = store.saveDailyArtGeneration(ymd, (uint32_t)time(nullptr), buf, expected);
        if (ok) {
            cfgMgr.setLastDailyArtDate(ymd);
            Serial.printf("[ART] Saved daily.s6 (%s)\n", ymd);
        }
    }
    free(buf);
    return ok;
}
