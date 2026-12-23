#include "panchang.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace Panchang {

static const char* const TITHIS[30] = {
    "Pratipada", "Dwitiya", "Tritiya", "Chaturthi", "Panchami",
    "Shashthi", "Saptami", "Ashtami", "Navami", "Dashami",
    "Ekadashi", "Dwadashi", "Trayodashi", "Chaturdashi", "Purnima",
    "Pratipada", "Dwitiya", "Tritiya", "Chaturthi", "Panchami",
    "Shashthi", "Saptami", "Ashtami", "Navami", "Dashami",
    "Ekadashi", "Dwadashi", "Trayodashi", "Chaturdashi", "Amavasya"
};

static const char* const NAKSHATRAS[27] = {
    "Ashwini", "Bharani", "Krittika", "Rohini", "Mrigashirsha",
    "Ardra", "Punarvasu", "Pushya", "Ashlesha", "Magha",
    "P. Phalguni", "U. Phalguni", "Hasta", "Chitra", "Swati",
    "Vishakha", "Anuradha", "Jyeshtha", "Mula", "P. Ashadha",
    "U. Ashadha", "Shravana", "Dhanishta", "Shatabhisha",
    "P. Bhadrapada", "U. Bhadrapada", "Revati"
};

static const char* const YOGAS[27] = {
    "Vishkumbha", "Priti", "Ayushman", "Saubhagya", "Shobhana",
    "Atiganda", "Sukarma", "Dhriti", "Shula", "Ganda",
    "Vriddhi", "Dhruva", "Vyaghata", "Harshana", "Vajra",
    "Siddhi", "Vyatipata", "Variyana", "Parigha", "Shiva",
    "Siddha", "Sadhya", "Shubha", "Shukla", "Brahma",
    "Indra", "Vaidhriti"
};

static const char* const KARANAS_MOV[7] = {
    "Bava", "Balava", "Kaulava", "Taitila", "Gara", "Vanija", "Vishti"
};

static const char* const RASHIS[12] = {
    "Mesha", "Vrishabha", "Mithuna", "Karka", "Simha", "Kanya",
    "Tula", "Vrishchika", "Dhanu", "Makara", "Kumbha", "Meena"
};

static const char* const MASAS[12] = {
    "Chaitra", "Vaishakha", "Jyeshtha", "Ashadha", "Shravana", "Bhadrapada",
    "Ashwin", "Kartik", "Margashirsha", "Pausha", "Magha", "Phalguna"
};

static const char* const VARAS[7] = {
    "Ravivara", "Somavara", "Mangalvara", "Budhavara",
    "Guruvara", "Shukravara", "Shanivara"
};

static const char* const RITUS[6] = {
    "Vasanta", "Grishma", "Varsha", "Sharad", "Hemanta", "Shishira"
};

static const char* const SAMVATSARAS[60] = {
    "Prabhava", "Vibhava", "Shukla", "Pramoda", "Prajapati", "Angira",
    "Shrimukha", "Bhava", "Yuva", "Dhatri", "Ishvara", "Bahudhanya",
    "Pramathi", "Vikrama", "Vrisha", "Chitrabhanu", "Subhanu", "Tarana",
    "Parthiva", "Vyaya", "Sarvajit", "Sarvadhari", "Virodhi", "Vikriti",
    "Khara", "Nandana", "Vijaya", "Jaya", "Manmatha", "Durmukha",
    "Hevilambi", "Vilambi", "Vikari", "Sharvari", "Plava", "Shubhakrit",
    "Shobhakrit", "Krodhi", "Vishvavasu", "Parabhava", "Plavanga", "Kilaka",
    "Saumya", "Sadharana", "Virodhikrit", "Paridhavi", "Pramadi", "Ananda",
    "Rakshasa", "Nala", "Pingala", "Kalayukta", "Siddharthi", "Raudra",
    "Durmati", "Dundubhi", "Rudhirodgari", "Raktakshi", "Krodhana", "Akshaya"
};

static double norm360(double x) {
    double r = fmod(x, 360.0);
    return (r < 0.0) ? (r + 360.0) : r;
}

static double deg2rad(double d) { return d * (M_PI / 180.0); }

static double julianDay(int y, int m, int d, double utHours) {
    if (m <= 2) { y -= 1; m += 12; }
    int A = y / 100;
    int B = 2 - A + (A / 4);
    return floor(365.25 * (y + 4716)) + floor(30.6001 * (m + 1)) + d + utHours / 24.0 + B - 1524.5;
}

static double lahiriAyanamsha(double jd) {
    double T = (jd - 2451545.0) / 36525.0;
    return 23.853056 + 1.396971 * T + 0.000308 * T * T;
}

static double sunLonTropical(double jd) {
    double T = (jd - 2451545.0) / 36525.0;
    double L0 = norm360(280.46646 + 36000.76983 * T);
    double M  = norm360(357.52911 + 35999.05029 * T);
    double Mr = deg2rad(M);
    double C  = (1.914602 - 0.004817 * T) * sin(Mr)
              + 0.019993 * sin(2.0 * Mr)
              + 0.000289 * sin(3.0 * Mr);
    return norm360(L0 + C - 0.00569);
}

static double moonLonTropical(double jd) {
    double T  = (jd - 2451545.0) / 36525.0;
    double Lp = norm360(218.3164477 + 481267.88123421 * T);
    double D  = deg2rad(norm360(297.8501921 + 445267.1114034 * T));
    double M  = deg2rad(norm360(357.5291092 + 35999.0502909 * T));
    double Mp = deg2rad(norm360(134.9633964 + 477198.8675055 * T));
    double F  = deg2rad(norm360(93.2720950  + 483202.0175233 * T));

    double dL =
        6.288774 * sin(Mp) +
        1.274027 * sin(2.0 * D - Mp) +
        0.658314 * sin(2.0 * D) +
        0.213618 * sin(2.0 * Mp) -
        0.185116 * sin(M) -
        0.114332 * sin(2.0 * F) +
        0.058793 * sin(2.0 * D - 2.0 * Mp) +
        0.057066 * sin(2.0 * D - M - Mp) +
        0.053322 * sin(2.0 * D + Mp) +
        0.045758 * sin(2.0 * D - M) -
        0.040923 * sin(M - Mp) -
        0.034720 * sin(D) -
        0.030383 * sin(M + Mp);
    return norm360(Lp + dL);
}

static void fmtHM(double decHours, char* buf, size_t sz) {
    double h = fmod(decHours, 24.0);
    if (h < 0.0) h += 24.0;
    int hh = (int)floor(h);
    int mm = (int)round((h - hh) * 60.0);
    if (mm >= 60) { mm = 0; hh = (hh + 1) % 24; }
    snprintf(buf, sz, "%02d:%02d", hh, mm);
}

static void calcSunriseSunset(int y, int m, int d, double lat, double lon, double tzHours,
                              double& sunrise, double& sunset, double& noon) {
    double jd0 = julianDay(y, m, d, 12.0 - tzHours);
    double n   = jd0 - 2451545.0;
    double L   = norm360(280.460 + 0.9856474 * n);
    double g   = deg2rad(norm360(357.528 + 0.9856003 * n));
    double lam = deg2rad(L + 1.915 * sin(g) + 0.020 * sin(2.0 * g));
    double eps = deg2rad(23.439 - 0.0000004 * n);
    double dec = asin(sin(eps) * sin(lam));

    double ra = atan2(cos(eps) * sin(lam), cos(lam)) * (180.0 / M_PI);
    double eotMin = 4.0 * (L - norm360(ra));
    if (eotMin > 720.0) eotMin -= 1440.0;
    if (eotMin < -720.0) eotMin += 1440.0;

    double cosH = (cos(deg2rad(90.833)) - sin(deg2rad(lat)) * sin(dec))
                / (cos(deg2rad(lat)) * cos(dec));
    cosH = fmax(-0.999, fmin(0.999, cosH));
    double H = acos(cosH) * (180.0 / M_PI) / 15.0;

    noon = 12.0 + tzHours - (lon / 15.0) - (eotMin / 60.0);
    sunrise = noon - H;
    sunset  = noon + H;
}

static int tithiAt(double jd) {
    return (int)floor(norm360(moonLonTropical(jd) - sunLonTropical(jd)) / 12.0);
}

static int nakAt(double jd) {
    return (int)floor(norm360(moonLonTropical(jd) - lahiriAyanamsha(jd)) / (360.0 / 27.0));
}

static int yogaAt(double jd) {
    double ay = lahiriAyanamsha(jd);
    return (int)floor(norm360(sunLonTropical(jd) + moonLonTropical(jd) - 2.0 * ay) / (360.0 / 27.0));
}

static double findTransitionHours(double jdStart, int (*fn)(double), int maxHours = 30) {
    int v0 = fn(jdStart);
    double lo = 0.0, hi = (double)maxHours;
    bool found = false;
    for (int h = 1; h <= maxHours; ++h) {
        if (fn(jdStart + h / 24.0) != v0) {
            lo = h - 1;
            hi = h;
            found = true;
            break;
        }
    }
    if (!found) return -1.0;
    for (int it = 0; it < 12; ++it) {
        double mid = 0.5 * (lo + hi);
        if (fn(jdStart + mid / 24.0) == v0) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}

PanchangInfo compute(const struct tm& localDate, const CityConfig& primaryCity, int dayOffset) {
    PanchangInfo out;
    strncpy(out.city_name, primaryCity.name, sizeof(out.city_name) - 1);
    strncpy(out.city_cc,   primaryCity.country, sizeof(out.city_cc) - 1);

    struct tm t = localDate;
    t.tm_mday += dayOffset;
    t.tm_hour = 12;
    t.tm_min = 0;
    t.tm_sec = 0;
    mktime(&t);

    int y = t.tm_year + 1900;
    int m = t.tm_mon + 1;
    int d = t.tm_mday;
    int wday = constrain(t.tm_wday, 0, 6);

    double tzHours = (double)primaryCity.utc_offset_min / 60.0;
    double sunrise = 6.5, sunset = 18.0, noon = 12.25;
    calcSunriseSunset(y, m, d, primaryCity.lat, primaryCity.lon, tzHours, sunrise, sunset, noon);

    double jdRise = julianDay(y, m, d, sunrise - tzHours);
    double ayan   = lahiriAyanamsha(jdRise);
    double sunSid  = norm360(sunLonTropical(jdRise) - ayan);
    double moonSid = norm360(moonLonTropical(jdRise) - ayan);
    double diff    = norm360(moonSid - sunSid);

    int tithiIdx = constrain((int)floor(diff / 12.0), 0, 29);
    int nakIdx   = constrain((int)floor(moonSid / (360.0 / 27.0)), 0, 26);
    int yogaIdx  = constrain((int)floor(norm360(sunSid + moonSid) / (360.0 / 27.0)), 0, 26);
    int karNum   = constrain((int)floor(diff / 6.0), 0, 59);

    int karIdx = (karNum == 0) ? 7 : (karNum == 57) ? 8 : (karNum == 58) ? 9 : (karNum == 59) ? 10 : (karNum - 1) % 7;
    const char* karName = "";
    if (karNum == 0)       karName = "Kimstughna";
    else if (karNum == 57) karName = "Shakuni";
    else if (karNum == 58) karName = "Chatushpada";
    else if (karNum == 59) karName = "Naga";
    else                   karName = KARANAS_MOV[(karNum - 1) % 7];

    // End times in primary city's local clock
    double tEnd = findTransitionHours(jdRise, tithiAt);
    double nEnd = findTransitionHours(jdRise, nakAt);
    double yEnd = findTransitionHours(jdRise, yogaAt);

    if (tEnd >= 0) fmtHM(sunrise + tEnd, out.tithi_end, sizeof(out.tithi_end));
    else strncpy(out.tithi_end, "Full day", sizeof(out.tithi_end) - 1);

    if (nEnd >= 0) fmtHM(sunrise + nEnd, out.nak_end, sizeof(out.nak_end));
    else strncpy(out.nak_end, "Full day", sizeof(out.nak_end) - 1);

    if (yEnd >= 0) fmtHM(sunrise + yEnd, out.yoga_end, sizeof(out.yoga_end));
    else strncpy(out.yoga_end, "Full day", sizeof(out.yoga_end) - 1);

    // Amanta Masa (Maharashtra Date Panchang system): solar Rashi at previous New Moon
    double daysSinceNM = diff / 12.19075;
    double jdPrevNM    = jdRise - daysSinceNM;
    double sunAtNM     = norm360(sunLonTropical(jdPrevNM) - lahiriAyanamsha(jdPrevNM));
    int masaIdx        = ((int)floor(sunAtNM / 30.0) + 1) % 12;

    // Shalivahana Shaka year & 60-year Samvatsara (South/Maharashtra cycle: 1948 = Parabhava)
    int shaka = (m < 3 || (m == 3 && d < 20)) ? (y - 79) : (y - 78);
    int samvIdx = ((shaka + 11) % 60 + 60) % 60;

    int sunRashiIdx  = constrain((int)floor(sunSid / 30.0), 0, 11);
    int moonRashiIdx = constrain((int)floor(moonSid / 30.0), 0, 11);
    int rituIdx      = (sunRashiIdx / 2) % 6;

    // Rahu Kaal (1/8th of daylight by weekday: Sun=8, Mon=2, Tue=7, Wed=5, Thu=6, Fri=4, Sat=3)
    static const int RAHU_SLOT[7] = {7, 1, 6, 4, 5, 3, 2};
    double dayLen = sunset - sunrise;
    double seg    = dayLen / 8.0;
    double rStart = sunrise + RAHU_SLOT[wday] * seg;
    double rEnd   = rStart + seg;

    // Abhijit Muhurta (center 1/15th of daylight)
    double aHalf  = dayLen / 30.0;
    double aStart = noon - aHalf;
    double aEnd   = noon + aHalf;

    out.nak_idx = nakIdx; out.yoga_idx = yogaIdx; out.karana_idx = karIdx;
    out.moon_rashi_idx = moonRashiIdx; out.sun_rashi_idx = sunRashiIdx;
    out.masa_idx = masaIdx; out.vara_idx = wday; out.ritu_idx = rituIdx; out.samv_idx = samvIdx;
    out.shaka_year  = shaka;
    out.samvatsara  = SAMVATSARAS[samvIdx];
    out.masa_en     = MASAS[masaIdx];
    out.paksha      = (tithiIdx < 15) ? "Shuddha" : "Vadya";
    out.tithi_idx   = (uint8_t)tithiIdx;
    out.tithi_num15 = (uint8_t)((tithiIdx % 15) + 1);
    out.tithi_name  = TITHIS[tithiIdx];
    out.vara        = VARAS[wday];
    out.nakshatra   = NAKSHATRAS[nakIdx];
    out.nak_next    = NAKSHATRAS[(nakIdx + 1) % 27];
    out.yoga        = YOGAS[yogaIdx];
    out.karana      = karName;
    out.moon_rashi  = RASHIS[moonRashiIdx];
    out.sun_rashi   = RASHIS[sunRashiIdx];
    out.ritu        = RITUS[rituIdx];

    if (tithiIdx == 10 || tithiIdx == 25)      out.vrata = "Ekadashi Vrat";
    else if (tithiIdx == 18)                   out.vrata = "Sankashti Chaturthi";
    else if (tithiIdx == 3)                    out.vrata = "Vinayaki Chaturthi";
    else if (tithiIdx == 12 || tithiIdx == 27) out.vrata = "Pradosh Vrat";
    else if (tithiIdx == 14)                   out.vrata = (masaIdx == 3) ? "Guru Purnima" : "Purnima";
    else if (tithiIdx == 29)                   out.vrata = "Amavasya";
    else if (tithiIdx == 28)                   out.vrata = "Masik Shivaratri";
    else if (masaIdx == 0 && tithiIdx == 0)    out.vrata = "Gudi Padwa";
    else if (masaIdx == 5 && tithiIdx == 3)    out.vrata = "Ganesh Chaturthi";
    else                                       out.vrata = "";

    {
        static const char* const VN[10] = {"Ekadashi Vrat","Sankashti Chaturthi","Vinayaki Chaturthi","Pradosh Vrat","Guru Purnima","Purnima","Amavasya","Masik Shivaratri","Gudi Padwa","Ganesh Chaturthi"};
        out.vrata_idx = 0;
        for (int i = 0; i < 10; i++) if (strcmp(out.vrata, VN[i]) == 0) out.vrata_idx = i + 1;
    }
    out.sunrise_hr    = (float)sunrise;
    out.sunset_hr     = (float)sunset;
    out.abhijit_start = (float)aStart;
    out.abhijit_end   = (float)aEnd;
    out.rahu_start    = (float)rStart;
    out.rahu_end      = (float)rEnd;
    out.moon_phase    = (float)(diff / 360.0);

    fmtHM(sunrise, out.sunrise_str, sizeof(out.sunrise_str));
    fmtHM(sunset,  out.sunset_str,  sizeof(out.sunset_str));

    char t1[8], t2[8];
    fmtHM(aStart, t1, sizeof(t1));
    fmtHM(aEnd,   t2, sizeof(t2));
    snprintf(out.abhijit_str, sizeof(out.abhijit_str), "%s-%s", t1, t2);

    fmtHM(rStart, t1, sizeof(t1));
    fmtHM(rEnd,   t2, sizeof(t2));
    snprintf(out.rahu_str, sizeof(out.rahu_str), "%s-%s", t1, t2);

    // Compact header label paired right next to English Date on Top Bar
    if (tithiIdx == 14) {
        snprintf(out.header_short, sizeof(out.header_short), "%s Purnima", out.masa_en);
    } else if (tithiIdx == 29) {
        snprintf(out.header_short, sizeof(out.header_short), "%s Amavasya", out.masa_en);
    } else {
        snprintf(out.header_short, sizeof(out.header_short), "%s %s %u",
                 out.masa_en, (tithiIdx < 15) ? "Sh." : "Va.", out.tithi_num15);
    }

    return out;
}

} // namespace Panchang
