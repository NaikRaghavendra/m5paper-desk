# M5Stack PaperColor Desk Display

Firmware for the **M5Stack PaperColor (ESP32-S3, 600×400 Spectra 6 color e-ink)** desk companion.

> **Built with AI:** This project was **vibe-coded with [Google Antigravity](https://antigravity.google/)**.

---

## Features
- **Dashboard**: Clock, year/month/day progress rings, 2-city weather, onboard SHT40 indoor temperature & humidity, hourly German word, and configurable footer (Bhagavad Gita / Panchangam / News).
- **Calendar**: Monthly calendar with highlighted current day.
- **Panchangam**: Maharashtra Amanta Panchangam computed offline for your Primary City (with pre-rendered Devanagari names and Today/Tomorrow toggle).
- **Weather**: Multi-city forecast with hourly breakdown (Open-Meteo).
- **News**: Configurable RSS feeds (India/Germany/World defaults).
- **German–English Dictionary**: ~3,000 common words rotating hourly (works offline).
- **Bhagavad Gita**: 701 verses with pre-shaped Devanagari bitmaps + English translation (works offline).
- **Photo Frame**: Upload `.s6` / `.png` images over Wi-Fi Setup Portal or Web Bluetooth (`web/ble_photo_uploader.html`), stored on **microSD** when inserted (with internal LittleFS fallback).
- **Internet Radio**: MP3 stream player with saved station & volume persistence.
- **Device Trends**: 4-quadrant area charts for onboard temperature, humidity, and battery level with 14-day navigation (persisted to SD/LittleFS).
- **Daily AI Art**: On-device contextual greeting-card artwork generated via **Pollinations.ai** (no API key required; adapts to local time-of-day, season, festivals/events, and city, with optional **Gemini API** key for enhanced prompt generation and fallback), Floyd-Steinberg dithered to Spectra 6, archived on SD/LittleFS with automatic 60% keep-latest pruning, and browsable across today's generations.

---

## Build & Flash
Requires [PlatformIO](https://platformio.org/):

```bash
pio run -t upload       # Build and flash firmware
pio run -t uploadfs     # Upload offline dictionary, Gita pack, and sample photos (LittleFS)
```

To regenerate offline assets:
```bash
python3 tools/build_assets.py
```

---

## First Boot & Controls
On first boot, the device starts a WPA2 SoftAP (`M5PaperDesk-XXXX`) with a random per-session password and QR code on screen. Connect, open the portal, and configure Wi-Fi, cities (with Indian city presets & live search), Admin PIN, and optionally your Gemini API key (stored in NVS).

### Buttons (`setRotation(3)`, flat bottom edge)
- **Top-left edge (`PWR`)**: hardware power / reset / boot.
- **Top-right inner (`Btn B`, GPIO9)**: previous app (or volume down during radio).
- **Top-right outer (`Btn A`, GPIO10)**: next app (or volume up during radio).
- **Right-edge center (`Btn C`, GPIO1)**: context action (Sync / Tomorrow / Next / Play-Stop / Refresh Daily Art).
  - **Hold (2.5s)**: open Wi-Fi Configuration Portal.
  - **Double-click**: Photo = BLE receive, Radio = next station.
- **Right-edge RGB LEDs (GPIO21)**: per-app color preview while scrolling + status feedback (Gold = generating, Green = success, Red = error).

---

## Photos over Bluetooth
Open `web/ble_photo_uploader.html` in Chrome (Web Bluetooth), connect to the device, and pick any image (dithered client-side to the Spectra 6 palette).

---

## Panel Protection
- Hourly refresh (30 min minimum), quiet hours (`23:00–07:00` configurable), e-ink sleep after every refresh, and daily anti-ghosting sweep.

---

## License & Attributions
- **Firmware Source Code**: Licensed under the [MIT License](LICENSE).
- **Vibe-Coding Tooling**: Created using **Google Antigravity**.
- **Offline Datasets & Content**:
  - **German–English Dictionary (`data/data/de_en.tsv`, `tools/german_big.tsv`)**: Derived from [FreeDict `deu-eng`](https://freedict.org/) (CC BY-SA 3.0 / GPL) filtered by word frequency from [hermitdave/FrequencyWords](https://github.com/hermitdave/FrequencyWords). Redistribution of the dictionary data files remains subject to FreeDict's CC BY-SA 3.0 / GPL terms.
  - **Bhagavad Gita (`data/data/gita_pack.bin`, `tools/gita_full.json`)**: Sourced from [vedicscriptures.github.io](https://vedicscriptures.github.io/) with English translations by Swami Sivananda.
  - **Latin-1 German Bitmap Fonts (`include/fonts_de.h`, `tools/build_german_fonts.py`)**: Rasterized from [GNU FreeFont (`FreeSansBold.ttf`)](https://www.gnu.org/software/freefont/) (GPLv3+ with font embedding exception).
- **Open-Source Libraries (`platformio.ini`)**: `M5Unified`, `M5GFX`, `M5PM1` (MIT), `ArduinoJson` (MIT), `QRCode` (MIT), `NimBLE-Arduino` (Apache-2.0), `Adafruit NeoPixel` (LGPL-3.0), `ESP8266Audio` (GPL-3.0).
