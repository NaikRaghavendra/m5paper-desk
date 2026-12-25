"""Daily Regional AI Art Service for M5PaperColor (600x400 Spectra 6 E-Ink).

Generates one region- and festival-aware artwork + caption per (date, city, country),
dithers it to the 6-color Spectra 6 palette, and serves:
  - GET /daily.json?date=YYYY-MM-DD&city=...&country=...&tithi=...&weather=...
  - GET /daily.s6?date=YYYY-MM-DD&city=...&country=...&tithi=...&weather=...
"""

import io
import json
import os
import re
import struct
from datetime import date as dt_date
from pathlib import Path
from typing import Optional

from fastapi import FastAPI, HTTPException, Query
from fastapi.responses import JSONResponse, Response
from google import genai
from google.genai import types
from PIL import Image, ImageDraw, ImageFont
import resvg_py

SCREEN_W = 600
SCREEN_H = 400

# Spectra 6 native palette order matching S6_PALETTE_565 in include/app_types.h:
# 0=Black, 1=White, 2=Yellow, 3=Red, 4=Blue, 5=Green
S6_PALETTE_RGB = [
    (0, 0, 0),
    (255, 255, 255),
    (255, 230, 0),
    (220, 20, 20),
    (20, 60, 220),
    (20, 170, 50),
]

CACHE_DIR = Path(os.environ.get("CACHE_DIR", "/tmp/daily_art_cache"))
CACHE_DIR.mkdir(parents=True, exist_ok=True)

app = FastAPI(title="M5PaperColor Daily AI Art Service")


def _slug(val: str) -> str:
    return re.sub(r"[^a-zA-Z0-9_-]+", "_", val.strip())[:40] or "unknown"


def _cache_key(date_str: str, city: str, country: str) -> str:
    return f"{_slug(date_str)}_{_slug(city)}_{_slug(country)}"


def _build_palette_image() -> Image.Image:
    pal_img = Image.new("P", (1, 1))
    flat = []
    for r, g, b in S6_PALETTE_RGB:
        flat.extend([r, g, b])
    flat.extend([0, 0, 0] * (256 - len(S6_PALETTE_RGB)))
    pal_img.putpalette(flat)
    return pal_img


def image_to_s6(img: Image.Image) -> bytes:
    """Resize/crop to 600x400, Floyd-Steinberg dither to 6 colors, pack as .s6."""
    src = img.convert("RGB")
    sw, sh = src.size
    target_ratio = SCREEN_W / SCREEN_H
    src_ratio = sw / sh
    if src_ratio > target_ratio:
        nw = int(sh * target_ratio)
        left = (sw - nw) // 2
        src = src.crop((left, 0, left + nw, sh))
    elif src_ratio < target_ratio:
        nh = int(sw / target_ratio)
        top = (sh - nh) // 2
        src = src.crop((0, top, sw, top + nh))
    resized = src.resize((SCREEN_W, SCREEN_H), Image.Resampling.LANCZOS)

    quantized = resized.quantize(
        palette=_build_palette_image(),
        dither=Image.Dither.FLOYDSTEINBERG,
    )
    px = list(quantized.getdata())

    header = struct.pack("<4sHHI", b"S6IM", SCREEN_W, SCREEN_H, 0)
    out = bytearray(header)
    for y in range(SCREEN_H):
        row_off = y * SCREEN_W
        for x in range(0, SCREEN_W, 2):
            p0 = min(5, px[row_off + x])
            p1 = min(5, px[row_off + x + 1])
            out.append(((p0 & 0x0F) << 4) | (p1 & 0x0F))
    return bytes(out)


def _generate_for_day(
    date_str: str,
    city: str,
    country: str,
    tithi: Optional[str],
    weather: Optional[str],
    refresh: bool = False,
) -> tuple[dict, bytes]:
    api_key = os.environ.get("GEMINI_API_KEY", "").strip()
    if not api_key:
        raise HTTPException(status_code=500, detail="GEMINI_API_KEY is not configured")

    client = genai.Client(api_key=api_key)

    context_bits = [f"Date: {date_str}", f"Location: {city}, {country}"]
    if tithi:
        context_bits.append(f"Hindu/Panchang context: {tithi}")
    if weather:
        context_bits.append(f"Local weather: {weather}")

    if refresh:
        context_bits.append(f"Variation seed: {os.urandom(3).hex()} (create a fresh, distinct artistic composition)")

    theme_prompt = (
        "You are curating a daily desk e-ink greeting-card artwork.\n"
        + "\n".join(context_bits)
        + "\nIdentify if today has a notable local/regional festival, cultural observance, "
        "seasonal moment, or historical/civic significance in that city/country (if none, "
        "celebrate the local season/atmosphere).\n"
        "Respond ONLY as valid JSON with keys:\n"
        '  "title": short 2-5 word greeting title,\n'
        '  "caption": 1 concise poetic/warm line (max 70 chars) about today,\n'
        '  "image_prompt": a vivid 600x400 landscape greeting-card illustration prompt in bold flat '
        "woodblock / Bauhaus style using strong contrast (black, white, red, yellow, blue, green), "
        "leaving clean open sky/negative space where the greeting text is hand-lettered directly on "
        "the scene background with NO box, plaque, or ribbon behind the text."
    )

    try:
        text_resp = client.models.generate_content(
            model=os.environ.get("GEMINI_TEXT_MODEL", "gemini-3.5-flash-lite"),
            contents=theme_prompt,
            config=types.GenerateContentConfig(response_mime_type="application/json"),
        )
        meta = json.loads(text_resp.text)
    except Exception as e:
        raise HTTPException(status_code=502, detail=f"Text model error ({type(e).__name__}): {e}")
    title = str(meta.get("title", f"{city} Daily"))[:48]
    caption = str(meta.get("caption", ""))[:140]
    img_prompt = str(meta.get("image_prompt", f"Bold flat poster art of {city} on {date_str}, no text"))

    img_model = os.environ.get("GEMINI_IMAGE_MODEL", "imagen-3.0-generate-002")
    img_bytes: Optional[bytes] = None
    if img_model != "svg":
        try:
            if img_model.startswith("imagen"):
                try:
                    img_resp = client.models.generate_images(
                        model=img_model,
                        prompt=img_prompt,
                        config=types.GenerateImagesConfig(
                            number_of_images=1,
                            aspect_ratio="3:2",
                        ),
                    )
                    img_bytes = img_resp.generated_images[0].image.image_bytes
                except Exception as img_err:
                    print(f"[WARN] {img_model} failed ({img_err}), falling back to gemini-2.5-flash-image")
                    img_model = "gemini-2.5-flash-image"

            if not img_bytes:
                img_resp = client.models.generate_content(
                    model=img_model,
                    contents=img_prompt,
                    config=types.GenerateContentConfig(response_modalities=["IMAGE"]),
                )
                for part in img_resp.candidates[0].content.parts:
                    if part.inline_data:
                        img_bytes = part.inline_data.data
                        break
        except Exception as img_err:
            print(f"[WARN] Raster image model failed ({img_err}), falling back to Free-Tier SVG art")

    if not img_bytes:
        svg_prompt = (
            f"Create a rich, artistic 600x400 SVG greeting-card illustration (viewBox=\"0 0 600 400\") "
            f"depicting: {title} — {caption}. Visual theme: {img_prompt}.\n"
            "Rules:\n"
            "- Output ONLY raw <svg ...>...</svg> markup, no markdown fences, no commentary.\n"
            "- Use ONLY these 6 flat colors: #000000 (black), #FFFFFF (white), #FFE600 (yellow), "
            "#DC1414 (red), #143CDC (blue), #14AA32 (green).\n"
            f'- Blend the greeting title "{title}" and short line "{caption}" directly onto the '
            "open sky or clean background of the illustration itself using styled <text> elements "
            "(font-family=\"Caladea, Georgia, serif\" for title, \"Liberation Sans, sans-serif\" for "
            "caption, bold, high-contrast, optional thin outline via paint-order=\"stroke\" stroke-width=\"3\"). "
            "DO NOT draw any rectangle, box, pill, or ribbon behind the text—the scene itself must be "
            "the background like a real printed greeting card. Keep text inside x=24..576, y=28..376."
        )
        try:
            svg_resp = client.models.generate_content(
                model=os.environ.get("GEMINI_TEXT_MODEL", "gemini-3.5-flash-lite"),
                contents=svg_prompt,
            )
            raw_svg = svg_resp.text.strip()
            m = re.search(r"<svg[\s\S]*?</svg>", raw_svg, re.IGNORECASE)
            if not m:
                raise ValueError("Model did not return valid <svg> markup")
            img_bytes = resvg_py.svg_to_bytes(
                svg_string=m.group(0),
                width=SCREEN_W,
                height=SCREEN_H,
                background="white",
            )
        except Exception as e:
            raise HTTPException(status_code=502, detail=f"SVG fallback error ({type(e).__name__}): {e}")

    if not img_bytes:
        raise HTTPException(status_code=502, detail="Image generation returned no image")

    pil_img = Image.open(io.BytesIO(img_bytes))
    s6_data = image_to_s6(pil_img)

    info = {
        "date": date_str,
        "city": city,
        "country": country,
        "title": title,
        "caption": caption,
    }
    return info, s6_data


def _get_or_create(
    date_str: str,
    city: str,
    country: str,
    tithi: Optional[str],
    weather: Optional[str],
    refresh: bool = False,
) -> tuple[dict, bytes]:
    key = _cache_key(date_str, city, country)
    json_path = CACHE_DIR / f"{key}.json"
    s6_path = CACHE_DIR / f"{key}.s6"

    if not refresh and json_path.exists() and s6_path.exists():
        return json.loads(json_path.read_text(encoding="utf-8")), s6_path.read_bytes()

    info, s6_data = _generate_for_day(date_str, city, country, tithi, weather, refresh=refresh)
    json_path.write_text(json.dumps(info), encoding="utf-8")
    s6_path.write_bytes(s6_data)
    return info, s6_data


@app.get("/health")
def health():
    return {"ok": True}


@app.get("/daily.json")
def daily_json(
    date: Optional[str] = Query(default=None),
    city: str = Query(default="Bengaluru"),
    country: str = Query(default="IN"),
    tithi: Optional[str] = Query(default=None),
    weather: Optional[str] = Query(default=None),
    refresh: bool = Query(default=False),
):
    date_str = date or dt_date.today().isoformat()
    info, _ = _get_or_create(date_str, city, country, tithi, weather, refresh=refresh)
    return JSONResponse(info)


@app.get("/daily.s6")
def daily_s6(
    date: Optional[str] = Query(default=None),
    city: str = Query(default="Bengaluru"),
    country: str = Query(default="IN"),
    tithi: Optional[str] = Query(default=None),
    weather: Optional[str] = Query(default=None),
    refresh: bool = Query(default=False),
):
    date_str = date or dt_date.today().isoformat()
    _, s6_data = _get_or_create(date_str, city, country, tithi, weather, refresh=refresh)
    return Response(content=s6_data, media_type="application/octet-stream")
