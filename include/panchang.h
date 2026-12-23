#pragma once

#include <Arduino.h>
#include <time.h>
#include "app_types.h"

/**
 * Offline Astronomical Indian Panchangam Engine (Maharashtra / Date Panchang
 * Drik Ganita with Chitrapaksha / Lahiri Ayanamsha & Amanta Masa system).
 * Dynamically computes Sunrise, Sunset, Udaya Tithi, Nakshatra, Yoga, Karana,
 * Chandra/Surya Rashi, Abhijit Muhurta, Rahu Kaal, Moon Phase, and Vratas
 * for ANY user-selected Primary City (lat, lon, utc_offset_min) with zero Wi-Fi.
 */
struct PanchangInfo {
    char city_name[28]  = "";
    char city_cc[8]     = "";
    int  shaka_year     = 1948;
    const char* samvatsara = "";
    const char* masa_en    = "";
    const char* paksha     = ""; // "Shuddha" or "Vadya"
    uint8_t tithi_idx      = 0;  // 0..29 (0..14 Shuddha, 15..29 Vadya)
    uint8_t tithi_num15    = 1;  // 1..15
    const char* tithi_name = "";
    char tithi_end[12]     = "";
    const char* vara       = "";
    const char* nakshatra  = "";
    const char* nak_next   = "";
    char nak_end[12]       = "";
    const char* yoga       = "";
    char yoga_end[12]      = "";
    const char* karana     = "";
    const char* moon_rashi = "";
    const char* sun_rashi  = "";
    const char* ritu       = "";
    const char* vrata      = ""; // e.g., "Ekadashi Vrat", "Sankashti Chaturthi", "Pradosh Vrat"

    float sunrise_hr       = 6.5f;
    float sunset_hr        = 18.0f;
    float abhijit_start    = 12.0f;
    float abhijit_end      = 12.7f;
    float rahu_start       = 15.0f;
    float rahu_end         = 16.5f;
    char sunrise_str[8]    = "";
    char sunset_str[8]     = "";
    char abhijit_str[16]   = "";
    char rahu_str[16]      = "";

    // Indices for Devanagari rendering
    uint8_t nak_idx = 0, yoga_idx = 0, karana_idx = 0, moon_rashi_idx = 0, sun_rashi_idx = 0;
    uint8_t masa_idx = 0, vara_idx = 0, ritu_idx = 0, samv_idx = 0;
    uint8_t vrata_idx = 0;  // 0 = none, else 1 + index into DEV_VRATA

    float moon_phase       = 0.0f; // 0.0=New, 0.5=Full, 1.0=New
    char header_short[28]  = "";   // Compact top-bar string: e.g. "Margashirsha Sh. 13"
};

namespace Panchang {

// Compute full Maharashtra Date/Drik Amanta Panchangam for `localDate` (plus optional `dayOffset`)
// referenced to the user's chosen Primary City (`primaryCity`).
PanchangInfo compute(const struct tm& localDate, const CityConfig& primaryCity, int dayOffset = 0);

} // namespace Panchang
