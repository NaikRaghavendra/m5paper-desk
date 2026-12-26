#include "content_store.h"

#include <ArduinoJson.h>
#include <LittleFS.h>
#include <SD.h>

static constexpr const char* DE_EN_PATH        = "/data/de_en.tsv";
static constexpr const char* GITA_PACK_PATH    = "/data/gita_pack.bin";
static constexpr const char* WEATHER_CACHE_PATH = "/cache/weather.json";
static constexpr const char* NEWS_CACHE_PATH   = "/cache/news.json";

fs::FS& ContentStore::openBestDataFs(const char* path) {
    if (_sdAvailable && SD.exists(path)) {
        return SD;
    }
    return LittleFS;
}

bool ContentStore::begin(bool sdAvailable) {
    _sdAvailable = sdAvailable;
    if (!LittleFS.exists("/cache"))     LittleFS.mkdir("/cache");
    if (!LittleFS.exists("/photos"))    LittleFS.mkdir("/photos");
    if (!LittleFS.exists("/daily_art")) LittleFS.mkdir("/daily_art");
    if (!LittleFS.exists("/data"))      LittleFS.mkdir("/data");
    if (_sdAvailable) {
        if (!SD.exists("/cache"))     SD.mkdir("/cache");
        if (!SD.exists("/photos"))    SD.mkdir("/photos");
        if (!SD.exists("/daily_art")) SD.mkdir("/daily_art");
    }

    _wordCount = getGermanWordCount();
    _gitaCount = getGitaVerseCount();
    Serial.printf("[STORE] Words=%u, Gita=%u, SD=%s\n",
                  _wordCount, _gitaCount, _sdAvailable ? "yes" : "no");
    return true;
}

// ============================================================================
// Offline German -> English Dictionary
// ============================================================================
uint16_t ContentStore::getGermanWordCount() {
    fs::FS& fs = openBestDataFs(DE_EN_PATH);
    File f = fs.open(DE_EN_PATH, "r");
    if (!f) return 0;
    uint16_t count = 0;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        while (line.length() > 0 && (line[line.length() - 1] == '\r' || line[line.length() - 1] == '\n')) {
            line.remove(line.length() - 1);
        }
        if (line.length() <= 3) continue;
        count++;
    }
    f.close();
    _wordCount = count;
    return count;
}

static void copyField(char* dst, size_t sz, const String& s) {
    strncpy(dst, s.c_str(), sz - 1);
    dst[sz - 1] = '\0';
}

bool ContentStore::loadGermanWord(uint32_t hourSeed, int16_t manualOffset, GermanWord& outWord) {
    outWord = GermanWord();
    if (_wordCount == 0) _wordCount = getGermanWordCount();
    if (_wordCount == 0) return false;

    int32_t rawIdx = ((int32_t)(hourSeed % _wordCount) + manualOffset) % (int32_t)_wordCount;
    if (rawIdx < 0) rawIdx += _wordCount;
    uint16_t target = (uint16_t)rawIdx;

    fs::FS& fs = openBestDataFs(DE_EN_PATH);
    File f = fs.open(DE_EN_PATH, "r");
    if (!f) return false;

    uint16_t cur = 0;
    String foundLine;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        while (line.length() > 0 && (line[line.length() - 1] == '\r' || line[line.length() - 1] == '\n')) {
            line.remove(line.length() - 1);
        }
        if (line.length() <= 3) continue;
        if (cur == target) {
            foundLine = line;
            break;
        }
        cur++;
    }
    f.close();
    if (foundLine.length() == 0) return false;

    // Parse 6 tab-separated fields: article \t word \t pos \t english \t ex_de \t ex_en
    String parts[6];
    int p = 0;
    int start = 0;
    for (int i = 0; i <= (int)foundLine.length() && p < 6; ++i) {
        if (i == (int)foundLine.length() || foundLine[i] == '\t') {
            parts[p++] = foundLine.substring(start, i);
            start = i + 1;
        }
    }

    copyField(outWord.article,    sizeof(outWord.article),    parts[0]);
    copyField(outWord.word,       sizeof(outWord.word),       parts[1]);
    copyField(outWord.pos,        sizeof(outWord.pos),        parts[2]);
    copyField(outWord.english,    sizeof(outWord.english),    parts[3]);
    copyField(outWord.example_de, sizeof(outWord.example_de), parts[4]);
    copyField(outWord.example_en, sizeof(outWord.example_en), parts[5]);
    outWord.index = target;
    outWord.total = _wordCount;
    outWord.valid = true;
    return true;
}

// ============================================================================
// Offline Bhagavad Gita Binary Pack (O(1) Seek + PackBits RLE Devanagari)
// ============================================================================
bool ContentStore::decodePackBits(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t dstLen) {
    size_t si = 0, di = 0;
    while (si < srcLen && di < dstLen) {
        int8_t hdr = (int8_t)src[si++];
        if (hdr >= 0) {
            size_t count = (size_t)hdr + 1;
            if (si + count > srcLen || di + count > dstLen) return false;
            memcpy(dst + di, src + si, count);
            si += count;
            di += count;
        } else if (hdr != -128) {
            size_t count = (size_t)(1 - hdr);
            if (si >= srcLen || di + count > dstLen) return false;
            uint8_t val = src[si++];
            memset(dst + di, val, count);
            di += count;
        }
    }
    return di == dstLen;
}

uint16_t ContentStore::getGitaVerseCount() {
    fs::FS& fs = openBestDataFs(GITA_PACK_PATH);
    File f = fs.open(GITA_PACK_PATH, "r");
    if (!f) return 0;

    uint8_t hdr[12];
    if (f.read(hdr, sizeof(hdr)) != sizeof(hdr) || memcmp(hdr, "GITA", 4) != 0) {
        f.close();
        return 0;
    }
    uint16_t count = (uint16_t)(hdr[6] | (hdr[7] << 8));
    f.close();
    _gitaCount = count;
    return count;
}

static uint16_t rdU16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rdU32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

bool ContentStore::loadGitaVerse(uint32_t hourSeed, int16_t manualOffset, GitaVerse& outVerse) {
    outVerse.clear();
    if (_gitaCount == 0) _gitaCount = getGitaVerseCount();
    if (_gitaCount == 0) return false;

    int32_t rawIdx = ((int32_t)(hourSeed % _gitaCount) + manualOffset) % (int32_t)_gitaCount;
    if (rawIdx < 0) rawIdx += _gitaCount;
    uint16_t target = (uint16_t)rawIdx;

    fs::FS& fs = openBestDataFs(GITA_PACK_PATH);
    File f = fs.open(GITA_PACK_PATH, "r");
    if (!f) return false;

    uint8_t hdr[12];
    if (f.read(hdr, sizeof(hdr)) != sizeof(hdr) || memcmp(hdr, "GITA", 4) != 0) {
        f.close();
        return false;
    }
    uint32_t indexOff = rdU32(hdr + 8);
    f.seek(indexOff + (uint32_t)target * 8UL);

    uint8_t idxEntry[8];
    if (f.read(idxEntry, sizeof(idxEntry)) != sizeof(idxEntry)) {
        f.close();
        return false;
    }
    outVerse.chapter = idxEntry[0];
    outVerse.verse   = idxEntry[1];
    uint32_t recOff  = rdU32(idxEntry + 4);

    f.seek(recOff);
    uint8_t recHdr[20];
    if (f.read(recHdr, sizeof(recHdr)) != sizeof(recHdr)) {
        f.close();
        return false;
    }

    uint16_t fw      = rdU16(recHdr + 0);
    uint16_t fh      = rdU16(recHdr + 2);
    uint32_t fRleLen = rdU32(recHdr + 4);
    uint16_t mw      = rdU16(recHdr + 8);
    uint16_t mh      = rdU16(recHdr + 10);
    uint32_t mRleLen = rdU32(recHdr + 12);
    uint16_t iastLen = rdU16(recHdr + 16);
    uint16_t meanLen = rdU16(recHdr + 18);

    size_t fRawLen = ((size_t)(fw + 7) / 8) * fh;
    size_t mRawLen = ((size_t)(mw + 7) / 8) * mh;

    uint8_t* fRle = (uint8_t*)ps_malloc(fRleLen);
    uint8_t* mRle = (uint8_t*)ps_malloc(mRleLen);
    outVerse.full_bitmap = (uint8_t*)ps_malloc(fRawLen);
    outVerse.mini_bitmap = (uint8_t*)ps_malloc(mRawLen);

    bool ok = (fRle && mRle && outVerse.full_bitmap && outVerse.mini_bitmap);
    if (ok) {
        ok = (f.read(fRle, fRleLen) == fRleLen) &&
             (f.read(mRle, mRleLen) == mRleLen) &&
             decodePackBits(fRle, fRleLen, outVerse.full_bitmap, fRawLen) &&
             decodePackBits(mRle, mRleLen, outVerse.mini_bitmap, mRawLen);
    }
    if (fRle) free(fRle);
    if (mRle) free(mRle);

    if (ok) {
        if (iastLen > 0) {
            char* buf = (char*)malloc(iastLen + 1);
            if (buf) {
                f.read((uint8_t*)buf, iastLen);
                buf[iastLen] = '\0';
                outVerse.iast = String(buf);
                free(buf);
            }
        }
        if (meanLen > 0) {
            char* buf = (char*)malloc(meanLen + 1);
            if (buf) {
                f.read((uint8_t*)buf, meanLen);
                buf[meanLen] = '\0';
                outVerse.meaning = String(buf);
                free(buf);
            }
        }
        outVerse.full_w = fw;
        outVerse.full_h = fh;
        outVerse.mini_w = mw;
        outVerse.mini_h = mh;
        outVerse.index = target;
        outVerse.total = _gitaCount;
        outVerse.valid = true;
    } else {
        outVerse.clear();
    }
    f.close();
    return ok;
}

// ============================================================================
// Photo Frame Storage (LittleFS `/photos/` + optional microSD `/photos/`)
// ============================================================================
static void scanPhotoDir(fs::FS& fs, bool isSd, std::vector<PhotoEntry>& list) {
    File dir = fs.open("/photos");
    if (!dir || !dir.isDirectory()) return;
    File entry = dir.openNextFile();
    while (entry) {
        if (!entry.isDirectory()) {
            String fullPath = entry.path();
            if (!fullPath.startsWith("/")) fullPath = "/photos/" + fullPath;
            String name = entry.name();
            int slash = name.lastIndexOf('/');
            if (slash >= 0) name = name.substring(slash + 1);
            String low = name;
            low.toLowerCase();
            if ((low.endsWith(".s6") && low != "daily.s6") || (isSd && low.endsWith(".png"))) {
                list.push_back({fullPath, name, isSd});
            }
        }
        entry = dir.openNextFile();
    }
    dir.close();
}

std::vector<PhotoEntry> ContentStore::listPhotos() {
    std::vector<PhotoEntry> list;
    scanPhotoDir(LittleFS, false, list);
    if (_sdAvailable) {
        scanPhotoDir(SD, true, list);
    }
    return list;
}

bool ContentStore::resolveDailyArt(PhotoEntry& outEntry) {
    if (_sdAvailable && SD.exists("/photos/daily.s6")) {
        outEntry = {"/photos/daily.s6", "daily.s6", true};
        return true;
    }
    if (LittleFS.exists("/photos/daily.s6")) {
        outEntry = {"/photos/daily.s6", "daily.s6", false};
        return true;
    }
    return false;
}

bool ContentStore::resolveDailyArtForDay(uint32_t dayStartEpoch, const char* ymd, uint16_t index,
                                         PhotoEntry& outEntry, uint16_t& outCount) {
    outCount = 0;
    bool useSd = _sdAvailable;
    fs::FS& fs = useSd ? (fs::FS&)SD : (fs::FS&)LittleFS;
    String ymdPrefix = ymd ? String(ymd) : String("");
    ymdPrefix.replace("-", "");

    std::vector<String> names;
    if (fs.exists("/daily_art")) {
        File dir = fs.open("/daily_art");
        if (dir && dir.isDirectory()) {
            while (true) {
                File f = dir.openNextFile();
                if (!f) break;
                if (!f.isDirectory()) {
                    String name = String(f.name());
                    int sl = name.lastIndexOf('/');
                    if (sl >= 0) name = name.substring(sl + 1);
                    if (name.endsWith(".s6")) {
                        bool match = false;
                        if (ymdPrefix.length() == 8 && name.startsWith(ymdPrefix + "_")) {
                            match = true;
                        } else if (dayStartEpoch > 1700000000UL && name.length() >= 13 && isdigit((unsigned char)name[0])) {
                            uint32_t ep = (uint32_t)strtoul(name.c_str(), nullptr, 10);
                            if (ep >= dayStartEpoch && ep < dayStartEpoch + 86400UL) match = true;
                        }
                        if (match) names.push_back(name);
                    }
                }
                f.close();
            }
            dir.close();
        }
    }

    if (names.empty()) {
        if (resolveDailyArt(outEntry)) {
            outCount = 1;
            return true;
        }
        return false;
    }

    std::sort(names.begin(), names.end(), [](const String& a, const String& b) { return a > b; });
    outCount = (uint16_t)names.size();
    if (index == 0 && resolveDailyArt(outEntry)) {
        return true;
    }
    String chosen = names[index % names.size()];
    outEntry = {"/daily_art/" + chosen, chosen, useSd};
    return true;
}

bool ContentStore::renderPhotoToCanvas(M5Canvas& canvas, const PhotoEntry& entry) {
    fs::FS& fs = entry.onSd ? (fs::FS&)SD : (fs::FS&)LittleFS;
    String low = entry.name;
    low.toLowerCase();

    if (low.endsWith(".png")) {
        canvas.fillSprite(S6_WHITE);
        return canvas.drawPngFile(fs, entry.path.c_str(), 0, 0);
    }

    File f = fs.open(entry.path.c_str(), "r");
    if (!f) return false;

    uint8_t hdr[12];
    if (f.read(hdr, sizeof(hdr)) != sizeof(hdr) || memcmp(hdr, "S6IM", 4) != 0) {
        f.close();
        return false;
    }
    uint16_t w = rdU16(hdr + 4);
    uint16_t h = rdU16(hdr + 6);
    if (w == 0 || h == 0 || w > SCREEN_W || h > SCREEN_H) {
        f.close();
        return false;
    }

    canvas.fillSprite(S6_WHITE);
    const int ox = (SCREEN_W - w) / 2;
    const int oy = (SCREEN_H - h) / 2;
    const size_t rowBytes = (w + 1) / 2;
    uint8_t rowBuf[SCREEN_W / 2 + 2];

    for (uint16_t y = 0; y < h; ++y) {
        if (f.read(rowBuf, rowBytes) != rowBytes) break;
        for (uint16_t x = 0; x < w; x += 2) {
            uint8_t byteVal = rowBuf[x >> 1];
            uint8_t p0 = (byteVal >> 4) & 0x0F;
            uint8_t p1 = byteVal & 0x0F;
            canvas.drawPixel(ox + x, oy + y, S6_PALETTE_565[p0 < 6 ? p0 : 1]);
            if (x + 1 < w) {
                canvas.drawPixel(ox + x + 1, oy + y, S6_PALETTE_565[p1 < 6 ? p1 : 1]);
            }
        }
    }
    f.close();
    return true;
}

bool ContentStore::saveS6Photo(const String& filename, const uint8_t* data, size_t len, bool preferSd) {
    if (!data || len < 12 + 100 || memcmp(data, "S6IM", 4) != 0) return false;

    // Sanitize filename
    String clean;
    for (size_t i = 0; i < filename.length() && clean.length() < 32; ++i) {
        char c = filename[i];
        if (isalnum(c) || c == '_' || c == '-' || c == '.') clean += c;
    }
    if (clean.length() == 0) clean = "photo.s6";
    if (!clean.endsWith(".s6")) clean += ".s6";

    fs::FS& fs = (preferSd && _sdAvailable) ? (fs::FS&)SD : (fs::FS&)LittleFS;
    if (!fs.exists("/photos")) fs.mkdir("/photos");
    String path = "/photos/" + clean;

    File f = fs.open(path.c_str(), "w");
    if (!f) return false;
    size_t written = f.write(data, len);
    f.close();
    Serial.printf("[STORE] Saved photo %s (%u bytes)\n", path.c_str(), (unsigned)written);
    return written == len;
}

static void enforceDailyArtQuota(fs::FS& fs, bool isSd, const String& keepName) {
    auto getUsage = [&](uint64_t& used, uint64_t& total) {
        if (isSd) {
            used  = SD.usedBytes();
            total = SD.totalBytes();
        } else {
            used  = LittleFS.usedBytes();
            total = LittleFS.totalBytes();
        }
    };

    uint64_t used = 0, total = 0;
    getUsage(used, total);
    while (total > 0 && (used * 100ULL > total * 60ULL)) {
        File dir = fs.open("/daily_art");
        if (!dir || !dir.isDirectory()) break;
        String oldestName;
        String oldestPath;
        File entry = dir.openNextFile();
        while (entry) {
            if (!entry.isDirectory()) {
                String name = entry.name();
                int slash = name.lastIndexOf('/');
                if (slash >= 0) name = name.substring(slash + 1);
                if (name.endsWith(".s6") && name != keepName) {
                    if (oldestName.length() == 0 || name < oldestName) {
                        oldestName = name;
                        oldestPath = "/daily_art/" + name;
                    }
                }
            }
            entry = dir.openNextFile();
        }
        dir.close();
        if (oldestPath.length() == 0) break;
        Serial.printf("[STORE] Usage %llu/%llu (>60%%), pruning oldest %s\n",
                      (unsigned long long)used, (unsigned long long)total, oldestPath.c_str());
        if (!fs.remove(oldestPath.c_str())) break;
        getUsage(used, total);
    }
}

bool ContentStore::saveDailyArtGeneration(const String& ymd, uint32_t epoch, const uint8_t* data, size_t len) {
    if (!data || len < 12 + 100 || memcmp(data, "S6IM", 4) != 0) return false;

    bool useSd = _sdAvailable;
    fs::FS& fs = useSd ? (fs::FS&)SD : (fs::FS&)LittleFS;
    if (!fs.exists("/photos"))    fs.mkdir("/photos");
    if (!fs.exists("/daily_art")) fs.mkdir("/daily_art");

    // Chronological filename (lexicographical order == oldest-first)
    char arcName[40];
    if (epoch > 1700000000UL) {
        snprintf(arcName, sizeof(arcName), "%010lu.s6", (unsigned long)epoch);
    } else {
        String cleanYmd = ymd;
        cleanYmd.replace("-", "");
        snprintf(arcName, sizeof(arcName), "%s_%08lu.s6", cleanYmd.c_str(), (unsigned long)(millis() & 0xFFFFFFFFUL));
    }

    // Prune before writing if already above 60% so we have room for the new generation
    enforceDailyArtQuota(fs, useSd, String(arcName));

    // Save latest active daily.s6
    bool activeOk = saveS6Photo("daily.s6", data, len, useSd);

    // Save archived generation
    String arcPath = String("/daily_art/") + arcName;
    File f = fs.open(arcPath.c_str(), "w");
    if (f) {
        size_t written = f.write(data, len);
        f.close();
        Serial.printf("[STORE] Archived daily art %s (%u bytes on %s)\n",
                      arcPath.c_str(), (unsigned)written, useSd ? "SD" : "LittleFS");
    }

    enforceDailyArtQuota(fs, useSd, String(arcName));
    return activeOk;
}

bool ContentStore::deletePhoto(const String& filename) {
    if (filename.indexOf("..") >= 0 || filename.indexOf('/') >= 0) return false;
    String path = "/photos/" + filename;
    bool ok = false;
    if (LittleFS.exists(path)) ok |= LittleFS.remove(path);
    if (_sdAvailable && SD.exists(path)) ok |= SD.remove(path);
    return ok;
}

// ============================================================================
// Offline Weather & News Caches (LittleFS JSON)
// ============================================================================
bool ContentStore::saveWeatherCache(const WeatherCache& wc) {
    JsonDocument doc;
    doc["updated_epoch"] = wc.updated_epoch;
    doc["updated_str"]   = wc.updated_str;
    JsonArray slots = doc["slots"].to<JsonArray>();
    for (int i = 0; i < 2; ++i) {
        JsonObject o = slots.add<JsonObject>();
        o["valid"] = wc.slot[i].valid;
        o["city"]  = wc.slot[i].city_name;
        o["cc"]    = wc.slot[i].country;
        o["t"]     = wc.slot[i].temp_c;
        o["tmin"]  = wc.slot[i].temp_min;
        o["tmax"]  = wc.slot[i].temp_max;
        o["wind"]  = wc.slot[i].wind_kmh;
        o["hum"]   = wc.slot[i].humidity;
        o["rain"]  = wc.slot[i].precip_prob;
        o["wmo"]   = wc.slot[i].wmo_code;
        JsonArray ht = o["ht"].to<JsonArray>();
        JsonArray hc = o["hc"].to<JsonArray>();
        for (int k = 0; k < 4; ++k) {
            ht.add(wc.slot[i].hour_temps[k]);
            hc.add(wc.slot[i].hour_codes[k]);
        }
    }
    File f = LittleFS.open(WEATHER_CACHE_PATH, "w");
    if (!f) return false;
    serializeJson(doc, f);
    f.close();
    return true;
}

bool ContentStore::loadWeatherCache(WeatherCache& wc) {
    wc = WeatherCache();
    if (!LittleFS.exists(WEATHER_CACHE_PATH)) return false;
    File f = LittleFS.open(WEATHER_CACHE_PATH, "r");
    if (!f) return false;
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) return false;

    wc.updated_epoch = doc["updated_epoch"] | 0;
    copyField(wc.updated_str, sizeof(wc.updated_str), doc["updated_str"] | "");
    JsonArray slots = doc["slots"].as<JsonArray>();
    int idx = 0;
    for (JsonObject o : slots) {
        if (idx >= 2) break;
        wc.slot[idx].valid = o["valid"] | false;
        copyField(wc.slot[idx].city_name, sizeof(wc.slot[idx].city_name), o["city"] | "");
        copyField(wc.slot[idx].country,   sizeof(wc.slot[idx].country),   o["cc"]   | "");
        wc.slot[idx].temp_c      = o["t"]    | NAN;
        wc.slot[idx].temp_min    = o["tmin"] | NAN;
        wc.slot[idx].temp_max    = o["tmax"] | NAN;
        wc.slot[idx].wind_kmh    = o["wind"] | 0.0f;
        wc.slot[idx].humidity    = o["hum"]  | 0;
        wc.slot[idx].precip_prob = o["rain"] | 0;
        wc.slot[idx].wmo_code    = o["wmo"]  | 0;
        JsonArray ht = o["ht"].as<JsonArray>();
        JsonArray hc = o["hc"].as<JsonArray>();
        for (int k = 0; k < 4; ++k) {
            wc.slot[idx].hour_temps[k] = (k < (int)ht.size()) ? ht[k].as<float>() : NAN;
            wc.slot[idx].hour_codes[k] = (k < (int)hc.size()) ? hc[k].as<uint8_t>() : 0;
        }
        idx++;
    }
    return true;
}

bool ContentStore::saveNewsCache(const NewsCache& nc) {
    JsonDocument doc;
    doc["updated_epoch"] = nc.updated_epoch;
    doc["updated_str"]   = nc.updated_str;
    JsonArray arr = doc["items"].to<JsonArray>();
    for (uint8_t i = 0; i < nc.count && i < MAX_NEWS_ITEMS; ++i) {
        JsonObject o = arr.add<JsonObject>();
        o["src"] = nc.items[i].source;
        o["reg"] = nc.items[i].region;
        o["ttl"] = nc.items[i].title;
        o["pub"] = nc.items[i].pub_time;
    }
    File f = LittleFS.open(NEWS_CACHE_PATH, "w");
    if (!f) return false;
    serializeJson(doc, f);
    f.close();
    return true;
}

bool ContentStore::loadNewsCache(NewsCache& nc) {
    nc = NewsCache();
    if (!LittleFS.exists(NEWS_CACHE_PATH)) return false;
    File f = LittleFS.open(NEWS_CACHE_PATH, "r");
    if (!f) return false;
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) return false;

    nc.updated_epoch = doc["updated_epoch"] | 0;
    copyField(nc.updated_str, sizeof(nc.updated_str), doc["updated_str"] | "");
    JsonArray arr = doc["items"].as<JsonArray>();
    nc.count = 0;
    for (JsonObject o : arr) {
        if (nc.count >= MAX_NEWS_ITEMS) break;
        copyField(nc.items[nc.count].source,   sizeof(nc.items[nc.count].source),   o["src"] | "");
        copyField(nc.items[nc.count].region,   sizeof(nc.items[nc.count].region),   o["reg"] | "");
        copyField(nc.items[nc.count].title,    sizeof(nc.items[nc.count].title),    o["ttl"] | "");
        copyField(nc.items[nc.count].pub_time, sizeof(nc.items[nc.count].pub_time), o["pub"] | "");
        nc.count++;
    }
    return true;
}

// ============================================================================
// Device Telemetry Trend Logger (LittleFS + microSD when inserted)
// ============================================================================
static constexpr const char* TRENDS_PATH = "/cache/trends.bin";
static constexpr size_t MAX_TREND_SAMPLES_FLASH = 1344; // ~14 days @ 15-min intervals (~16 KB)
static constexpr size_t MAX_TREND_SAMPLES_SD    = 8640; // ~90 days @ 15-min intervals (~104 KB)

static void appendSampleToFs(fs::FS& fs, const TrendSample& s, size_t maxSamples) {
    size_t count = 0;
    uint32_t lastEp = 0;
    if (fs.exists(TRENDS_PATH)) {
        File rf = fs.open(TRENDS_PATH, "r");
        if (rf) {
            count = rf.size() / sizeof(TrendSample);
            if (count > 0) {
                rf.seek((count - 1) * sizeof(TrendSample));
                TrendSample prev;
                if (rf.read((uint8_t*)&prev, sizeof(prev)) == sizeof(prev)) {
                    lastEp = prev.epoch;
                }
            }
            rf.close();
        }
    }
    if (lastEp > 0 && s.epoch >= lastEp && (s.epoch - lastEp) < 900) {
        return;
    }
    if (count >= maxSamples) {
        size_t keep = maxSamples / 2;
        TrendSample* buf = (TrendSample*)malloc(keep * sizeof(TrendSample));
        if (buf) {
            File rf = fs.open(TRENDS_PATH, "r");
            if (rf) {
                rf.seek((count - keep) * sizeof(TrendSample));
                size_t got = rf.read((uint8_t*)buf, keep * sizeof(TrendSample));
                rf.close();
                File wf = fs.open(TRENDS_PATH, "w");
                if (wf) {
                    wf.write((const uint8_t*)buf, got);
                    wf.close();
                }
            }
            free(buf);
        }
    }
    File af = fs.open(TRENDS_PATH, "a");
    if (af) {
        af.write((const uint8_t*)&s, sizeof(s));
        af.close();
    }
}

void ContentStore::appendTrendSample(uint32_t epoch, const ShtReading& sht, int8_t battPct, bool usbPowered) {
    if (epoch < 1700000000UL) return;

    TrendSample s;
    s.epoch    = epoch;
    s.temp_x10 = sht.valid ? (int16_t)roundf(sht.temp_c * 10.0f) : INT16_MIN;
    s.hum_x10  = sht.valid ? (uint16_t)roundf(constrain(sht.humidity, 0.0f, 100.0f) * 10.0f) : UINT16_MAX;
    s.batt_pct = battPct;
    s.flags    = usbPowered ? 1 : 0;
    s.reserved = 0;

    // Always persist to internal LittleFS flash (survives reboots & deep sleep)
    appendSampleToFs(LittleFS, s, MAX_TREND_SAMPLES_FLASH);

    // Also persist to microSD when inserted (longer 90-day history)
    if (_sdAvailable) {
        if (!SD.exists("/cache")) SD.mkdir("/cache");
        appendSampleToFs(SD, s, MAX_TREND_SAMPLES_SD);
    }
}

size_t ContentStore::loadTrendsForDay(uint32_t dayStartEpoch, TrendSample* outBuf, size_t maxCount) {
    if (!outBuf || maxCount == 0) return 0;
    fs::FS& fs = (_sdAvailable && SD.exists(TRENDS_PATH)) ? (fs::FS&)SD : (fs::FS&)LittleFS;
    if (!fs.exists(TRENDS_PATH)) return 0;
    File f = fs.open(TRENDS_PATH, "r");
    if (!f) return 0;

    uint32_t dayEndEpoch = dayStartEpoch + 86400UL;
    size_t outN = 0;
    TrendSample s;
    while (f.read((uint8_t*)&s, sizeof(s)) == sizeof(s)) {
        if (s.epoch >= dayStartEpoch && s.epoch < dayEndEpoch) {
            if (outN < maxCount) {
                outBuf[outN++] = s;
            }
        }
    }
    f.close();
    return outN;
}

// ============================================================================
// Daily AI Art Metadata (/cache/daily_art.json)
// ============================================================================
static constexpr const char* DAILY_ART_META_PATH = "/cache/daily_art.json";

bool ContentStore::saveDailyArtMeta(const char* date, const char* title, const char* caption) {
    JsonDocument doc;
    doc["date"] = date ? date : "";
    doc["title"] = title ? title : "";
    doc["caption"] = caption ? caption : "";
    File f = LittleFS.open(DAILY_ART_META_PATH, "w");
    if (!f) return false;
    serializeJson(doc, f);
    f.close();
    return true;
}

bool ContentStore::loadDailyArtMeta(String& outDate, String& outTitle, String& outCaption) {
    outDate = ""; outTitle = ""; outCaption = "";
    if (!LittleFS.exists(DAILY_ART_META_PATH)) return false;
    File f = LittleFS.open(DAILY_ART_META_PATH, "r");
    if (!f) return false;
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) return false;
    outDate = doc["date"] | "";
    outTitle = doc["title"] | "";
    outCaption = doc["caption"] | "";
    return outTitle.length() > 0 || outCaption.length() > 0;
}
