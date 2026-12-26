#pragma once

#include <Arduino.h>
#include <FS.h>
#include <M5Unified.h>
#include <vector>
#include "app_types.h"

struct PhotoEntry {
    String path;      // e.g., "/photos/sunrise.s6"
    String name;      // e.g., "sunrise.s6"
    bool onSd;        // true if stored on microSD card
};

class ContentStore {
public:
    bool begin(bool sdAvailable);
    void setSdAvailable(bool sdAvailable) { _sdAvailable = sdAvailable; }
    bool isSdAvailable() const { return _sdAvailable; }

    // Offline German -> English dictionary (hourly rotation + manual offset)
    uint16_t getGermanWordCount();
    bool loadGermanWord(uint32_t hourSeed, int16_t manualOffset, GermanWord& outWord);

    // Offline Bhagavad Gita (pre-shaped Devanagari 1-bit RLE bitmaps + English meaning)
    uint16_t getGitaVerseCount();
    bool loadGitaVerse(uint32_t hourSeed, int16_t manualOffset, GitaVerse& outVerse);

    // Photo Frame (internal LittleFS `/photos/` + optional microSD `/photos/`)
    std::vector<PhotoEntry> listPhotos();
    bool resolveDailyArt(PhotoEntry& outEntry);
    bool resolveDailyArtForDay(uint32_t dayStartEpoch, const char* ymd, uint16_t index,
                               PhotoEntry& outEntry, uint16_t& outCount);
    bool renderPhotoToCanvas(M5Canvas& canvas, const PhotoEntry& entry);
    bool saveS6Photo(const String& filename, const uint8_t* data, size_t len, bool preferSd = true);
    bool saveDailyArtGeneration(const String& ymd, uint32_t epoch, const uint8_t* data, size_t len);
    bool deletePhoto(const String& filename);

    // Persistent offline cache for Weather & News
    bool saveWeatherCache(const WeatherCache& wc);
    bool loadWeatherCache(WeatherCache& wc);
    bool saveNewsCache(const NewsCache& nc);
    bool loadNewsCache(NewsCache& nc);

    // Device telemetry trend logger (Temp, Humidity, Battery %)
    void appendTrendSample(uint32_t epoch, const ShtReading& sht, int8_t battPct, bool usbPowered);
    size_t loadTrendsForDay(uint32_t dayStartEpoch, TrendSample* outBuf, size_t maxCount);

    // Daily AI Art metadata (/cache/daily_art.json)
    bool saveDailyArtMeta(const char* date, const char* title, const char* caption);
    bool loadDailyArtMeta(String& outDate, String& outTitle, String& outCaption);

private:
    bool _sdAvailable = false;
    uint16_t _wordCount = 0;
    uint16_t _gitaCount = 0;

    fs::FS& openBestDataFs(const char* path);
    static bool decodePackBits(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t dstLen);
};
