FROM python:3.12-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
    fonts-liberation fonts-crosextra-caladea \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY app.py .

ENV PORT=8080
ENV CACHE_DIR=/tmp/daily_art_cache
EXPOSE 8080

CMD ["uvicorn", "app:app", "--host", "0.0.0.0", "--port", "8080"]
