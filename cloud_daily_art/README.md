# Daily AI Art Service (`600x400` Spectra 6 `.s6`)

Generates a daily `600x400` Spectra 6 `.s6` greeting-card artwork tailored to your device's city, country, date, Panchangam, and weather, with the greeting title and caption blended directly into the illustration.

## Endpoints
- `GET /health` → `{"ok": true}`
- `GET /daily.json?date=YYYY-MM-DD&city=...&country=...&refresh=0`
- `GET /daily.s6?date=YYYY-MM-DD&city=...&country=...&refresh=0` (`120,012`-byte `S6IM` binary)

Pass `refresh=1` (triggered by pressing **`Btn C`** on the device's **Daily Art** screen) to bypass the cache and generate a fresh variation.

---

## Option 1: Run Locally on Your PC / Raspberry Pi ($0)

```bash
cd cloud_daily_art
python3 -m venv .venv
.venv/bin/pip install -r requirements.txt

export GEMINI_API_KEY="your_gemini_api_key_here"
# Use Free-Tier SVG greeting-card mode (no Gemini image-gen billing required):
export GEMINI_IMAGE_MODEL=svg

.venv/bin/uvicorn app:app --host 0.0.0.0 --port 8080 --reload
```

Find your PC's LAN IP (`hostname -I`) and test:
```bash
curl "http://localhost:8080/daily.json?city=Bengaluru&country=IN"
```

---

## Option 2: Host on Hugging Face Spaces ($0, No Credit Card)

1. Create a new **Space** on Hugging Face → select **Docker** (Blank) and **Free CPU basic**.
2. Push or upload the contents of `cloud_daily_art/` (`app.py`, `Dockerfile`, `requirements.txt`) to the Space repo.
   *(Note: Hugging Face Docker Spaces expose port `7860` by default—set `PORT=7860` or update `EXPOSE`/`CMD` to `7860` if needed, or set `app_port: 8080` in the Space `README.md` YAML frontmatter.)*
3. In **Space Settings → Variables and secrets**, add:
   - Secret: `GEMINI_API_KEY` = your key
   - Variable: `GEMINI_IMAGE_MODEL` = `svg` (or omit if using a billed Gemini key for Imagen)
4. Copy your Space's direct URL (`https://<user>-<space>.hf.space`) into the device.

---

## Option 3: Deploy to Google Cloud Run (Serverless Container)

```bash
cd cloud_daily_art
gcloud run deploy m5paper-daily-art \
  --source . \
  --region us-central1 \
  --allow-unauthenticated \
  --memory 512Mi \
  --set-env-vars GEMINI_API_KEY="your_gemini_api_key_here",GEMINI_IMAGE_MODEL=svg
```

---

## Configure the Device
1. Hold **`Btn C` for 2 seconds** on the device to open the **Setup Portal**.
2. Under **Display & Cities → Daily AI Art Service URL**, enter your server URL (e.g. `http://192.168.1.X:8080` or `https://...`).
3. Click **Save Display & Cities** → **Exit & Display**.
4. Navigate to the **Daily Art** screen (last icon in the bottom dock) and press **`Btn C`** to generate/refresh.
