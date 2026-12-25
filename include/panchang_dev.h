#pragma once
#include <Arduino.h>
#include <M5Unified.h>
#include "panchang.h"
#include "panchang_dev_ids.h"

/** Pre-shaped Devanagari Panchangam names (offline, from include/panchang_dev_data.h). */
namespace PanchangDev {
// Draw glyph id (DEV_* base + index). datum: left/center/right horizontally, vertical top = y.
// Returns drawn width (0 if invalid).
int drawId(M5Canvas& cv, int x, int y, int id, bool large, uint16_t color, int align = 0);
int widthOf(int id, bool large);
int heightOf(bool large);
// Draw a Devanagari number (0..99) using Devanagari digits. Returns width.
int drawNumber(M5Canvas& cv, int x, int y, int n, bool large, uint16_t color);
// Top-bar label: "<masa> <paksha/ tithi-or-number>" e.g. "मार्गशीर्ष शुद्ध १३" / "ज्येष्ठ पौर्णिमा"
int drawHeader(M5Canvas& cv, int x, int y, const PanchangInfo& p, bool large, uint16_t color);
int headerWidth(const PanchangInfo& p, bool large);
// Fit largest Devanagari size (LG vs SM) within (maxW, maxH) centered vertically at yCenter.
int drawIdFitted(M5Canvas& cv, int x, int yCenter, int maxW, int maxH, int id, uint16_t color, int align = 0);
int drawHeaderFitted(M5Canvas& cv, int x, int yCenter, int maxW, int maxH, const PanchangInfo& p, uint16_t color);

// Convenience id builders
int idTithi(const PanchangInfo& p);
int idVrata(const PanchangInfo& p);  // -1 if none
}
