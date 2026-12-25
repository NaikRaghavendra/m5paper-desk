#!/usr/bin/env python3
"""Build ESP32 Arduino WiFiClientSecure x509_crt_bundle.bin from certifi/system PEM roots."""
import struct
from pathlib import Path
from cryptography import x509
from cryptography.hazmat.primitives import serialization

def find_pem() -> Path:
    try:
        import certifi
        return Path(certifi.where())
    except ImportError:
        return Path("/etc/ssl/certs/ca-certificates.crt")

def main():
    pem_bytes = find_pem().read_bytes()
    certs = x509.load_pem_x509_certificates(pem_bytes)
    entries = []
    for c in certs:
        subj_der = c.subject.public_bytes()
        pub_der = c.public_key().public_bytes(
            serialization.Encoding.DER,
            serialization.PublicFormat.SubjectPublicKeyInfo,
        )
        entries.append((subj_der, pub_der))

    # Binary search in esp_crt_bundle.c expects certificates sorted by subject DER
    entries.sort(key=lambda e: e[0])

    out_path = Path(__file__).resolve().parent.parent / "data" / "cert" / "x509_crt_bundle.bin"
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("wb") as f:
        f.write(struct.pack(">H", len(entries)))
        for subj_der, pub_der in entries:
            f.write(struct.pack(">HH", len(subj_der), len(pub_der)))
            f.write(subj_der)
            f.write(pub_der)
    print(f"Wrote {len(entries)} root CAs ({out_path.stat().st_size} bytes) -> {out_path}")

if __name__ == "__main__":
    main()
