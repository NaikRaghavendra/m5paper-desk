#include "panchang_dev.h"
#include "panchang_dev_data.h"

namespace PanchangDev {

static const DevGlyph* tbl(bool large) { return large ? DEV_LG_TABLE : DEV_SM_TABLE; }
static const uint8_t* dat(bool large) { return large ? DEV_LG_DATA : DEV_SM_DATA; }

int widthOf(int id, bool large) {
    if (id < 0 || id >= DEV_COUNT) return 0;
    return tbl(large)[id].w;
}
int heightOf(bool large) { return tbl(large)[0].h; }

int drawId(M5Canvas& cv, int x, int y, int id, bool large, uint16_t color, int align) {
    if (id < 0 || id >= DEV_COUNT) return 0;
    const DevGlyph& g = tbl(large)[id];
    const uint8_t* bits = dat(large) + g.off;
    int x0 = x;
    if (align == 1) x0 = x - g.w / 2;
    else if (align == 2) x0 = x - g.w;
    const int stride = (g.w + 7) / 8;
    for (int row = 0; row < g.h; row++) {
        const uint8_t* r = bits + row * stride;
        int runStart = -1;
        for (int col = 0; col <= g.w; col++) {
            bool on = col < g.w && (r[col >> 3] & (0x80 >> (col & 7)));
            if (on && runStart < 0) runStart = col;
            if (!on && runStart >= 0) {
                cv.drawFastHLine(x0 + runStart, y + row, col - runStart, color);
                runStart = -1;
            }
        }
    }
    return g.w;
}

int drawNumber(M5Canvas& cv, int x, int y, int n, bool large, uint16_t color) {
    int w = 0;
    if (n >= 10) w += drawId(cv, x + w, y, DEV_DIGIT + (n / 10) % 10, large, color);
    w += drawId(cv, x + w, y, DEV_DIGIT + n % 10, large, color);
    return w;
}

int idTithi(const PanchangInfo& p) { return DEV_TITHI + p.tithi_idx; }
int idVrata(const PanchangInfo& p) { return p.vrata_idx ? DEV_VRATA + p.vrata_idx - 1 : -1; }

int headerWidth(const PanchangInfo& p, bool large) {
    const int gap = large ? 8 : 6;
    int w = widthOf(DEV_MASA + p.masa_idx, large) + gap;
    if (p.tithi_idx == 14 || p.tithi_idx == 29) return w + widthOf(idTithi(p), large);
    w += widthOf(DEV_PAKSHA + (p.tithi_idx >= 15), large) + gap;
    w += widthOf(DEV_DIGIT + p.tithi_num15 % 10, large);
    if (p.tithi_num15 >= 10) w += widthOf(DEV_DIGIT + p.tithi_num15 / 10, large);
    return w;
}

int drawHeader(M5Canvas& cv, int x, int y, const PanchangInfo& p, bool large, uint16_t color) {
    const int gap = large ? 8 : 6;
    int cx = x;
    cx += drawId(cv, cx, y, DEV_MASA + p.masa_idx, large, color) + gap;
    if (p.tithi_idx == 14 || p.tithi_idx == 29) {
        cx += drawId(cv, cx, y, idTithi(p), large, color);
    } else {
        cx += drawId(cv, cx, y, DEV_PAKSHA + (p.tithi_idx >= 15), large, color) + gap;
        cx += drawNumber(cv, cx, y, p.tithi_num15, large, color);
    }
    return cx - x;
}

static void inkBounds(int id, bool large, int& minR, int& maxR) {
    if (id < 0 || id >= DEV_COUNT) return;
    const DevGlyph& g = tbl(large)[id];
    const uint8_t* bits = dat(large) + g.off;
    const int stride = (g.w + 7) / 8;
    for (int row = 0; row < g.h; ++row) {
        const uint8_t* r = bits + row * stride;
        for (int b = 0; b < stride; ++b) {
            if (r[b]) {
                if (row < minR) minR = row;
                if (row > maxR) maxR = row;
                break;
            }
        }
    }
}

int drawIdFitted(M5Canvas& cv, int x, int yCenter, int maxW, int maxH, int id, uint16_t color, int align) {
    bool useLg = (widthOf(id, true) <= maxW) && (heightOf(true) <= maxH + 4);
    int minR = 999, maxR = -1;
    inkBounds(id, useLg, minR, maxR);
    int inkMid = (maxR >= minR) ? (minR + maxR + 1) / 2 : heightOf(useLg) / 2;
    return drawId(cv, x, yCenter - inkMid, id, useLg, color, align);
}

int drawHeaderFitted(M5Canvas& cv, int x, int yCenter, int maxW, int maxH, const PanchangInfo& p, uint16_t color) {
    bool useLg = (headerWidth(p, true) <= maxW) && (heightOf(true) <= maxH + 4);
    int minR = 999, maxR = -1;
    inkBounds(DEV_MASA + p.masa_idx, useLg, minR, maxR);
    if (p.tithi_idx == 14 || p.tithi_idx == 29) {
        inkBounds(idTithi(p), useLg, minR, maxR);
    } else {
        inkBounds(DEV_PAKSHA + (p.tithi_idx >= 15), useLg, minR, maxR);
        inkBounds(DEV_DIGIT + p.tithi_num15 % 10, useLg, minR, maxR);
        if (p.tithi_num15 >= 10) inkBounds(DEV_DIGIT + p.tithi_num15 / 10, useLg, minR, maxR);
    }
    int inkMid = (maxR >= minR) ? (minR + maxR + 1) / 2 : heightOf(useLg) / 2;
    int w = headerWidth(p, useLg);
    int startX = x + (maxW > w ? (maxW - w) / 2 : 0);
    return drawHeader(cv, startX, yCenter - inkMid, p, useLg, color);
}

}  // namespace PanchangDev
