# M5Stack PaperColor Desk Display

Firmware for the M5PaperColor (ESP32-S3, 600x400 Spectra 6 e-ink).

## Features
Dashboard (clock, year/month/day rings, 2 city weather, SHT40 indoor, German word, Gita/Panchang/News footer),
Calendar, Panchangam (Maharashtra Amanta, computed offline for your Primary City), Weather, News (India/Germany RSS),
German-English dictionary (hourly), Bhagavad Gita (Devanagari + English), Photo frame (BLE/Wi-Fi/SD), MP3 Internet radio.

## Flash
    pio run -t upload       # firmware
    pio run -t uploadfs     # dictionary, Gita pack, sample photos (LittleFS)
Regenerate assets: `python3 tools/build_assets.py` (`--gita-json` for the full 700 verses).

## First boot
Device starts a WPA2 access point; its random password and a QR code are shown on screen.
Join it, open the portal, enter Wi-Fi and settings. Later: hold the standalone right-edge button for the portal.
Without Wi-Fi the clock, rings, Panchang, moon, SHT40, dictionary and Gita still work.

## Buttons (`setRotation(3)`, smooth flat bottom edge)
- **Top-left edge**: recessed **PWR** button (hardware power/reset/boot — not mapped to UI).
- **Top-right inner (Btn B, GPIO9)**: previous app / volume down during radio.
- **Top-right outer (Btn A, GPIO10)**: next app / volume up during radio.
- **Right edge center (Btn C, GPIO1)**: context action (sync; Tomorrow/Today on Panchang; Play/Stop on Radio).
  - **Hold (2.5s)**: config setup portal.
  - **Double-click**: Photo = BLE receive, Radio = next station.
- **Left edge**: USB-C and Grove PORT.A. **Right corners**: 2x RGB LEDs (GPIO21).

On-screen icon tabs sit directly under the top-right buttons and beside the right-edge button (no A/B/C letters).

## Photos over Bluetooth
Open `web/ble_photo_uploader.html` in Chrome (Web Bluetooth), connect, pick an image (dithered to Spectra 6).

## Panel protection
Hourly refresh (30 min minimum), quiet hours 23:00-07:00, panel sleep after every refresh, daily anti-ghosting sweep.

## Offline content
- Gita: all 701 verses (Devanagari pre-shaped on the PC, English translation by Swami Sivananda) -> `tools/fetch_gita.py` then `tools/build_assets.py`.
- German: ~3000 common words from FreeDict deu-eng filtered by frequency and reverse-dictionary support -> `tools/build_german_big.py`.
- Panchangam names are pre-rendered Devanagari bitmaps -> `tools/build_panchang_dev.py` (outputs `include/panchang_dev_*.h`).
Upload data with `pio run -t uploadfs` after regenerating.
