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
Join it, open the portal, enter Wi-Fi and settings. Later: hold B for the portal.
Without Wi-Fi the clock, rings, Panchang, moon, SHT40, dictionary and Gita still work.

## Buttons
A = previous app / volume down, C = next app / volume up, B = action (sync; Tomorrow on Panchang).
Hold B = config portal. Double-click B: Photo = BLE receive, Radio = next station.

## Photos over Bluetooth
Open `web/ble_photo_uploader.html` in Chrome (Web Bluetooth), connect, pick an image (dithered to Spectra 6).

## Panel protection
Hourly refresh (30 min minimum), quiet hours 23:00-07:00, panel sleep after every refresh, daily anti-ghosting sweep.

## Offline content
- Gita: all 701 verses (Devanagari pre-shaped on the PC, English translation by Swami Sivananda) -> `tools/fetch_gita.py` then `tools/build_assets.py`.
- German: ~3000 common words from FreeDict deu-eng filtered by frequency and reverse-dictionary support -> `tools/build_german_big.py`.
- Panchangam names are pre-rendered Devanagari bitmaps -> `tools/build_panchang_dev.py` (outputs `include/panchang_dev_*.h`).
Upload data with `pio run -t uploadfs` after regenerating.
