#!/usr/bin/env python3
"""Build an ESP-SR model pack from the pinned, checksum-verified vendor files."""

from hashlib import sha256
from pathlib import Path
from struct import pack
import sys
from urllib.request import urlopen

SOURCE = (
    "https://raw.githubusercontent.com/espressif/esp-sr/"
    "1c0503e7e2dc5e1ecb2fd3da0a5d7e51e3574842/model/multinet_model/mn5q8_cn"
)
FILES = (
    ("_MODEL_INFO_", 160, "b0092f625bf2489b8243916d36647e12aa6349a6b9dd22972c580ab5fa8bdb9f"),
    ("mn5q8_index", 1536, "252740046c9383f69c2a7d2da04dd1b1fa8069ba06a20cd4f91fe495bfb26eaa"),
    ("mn5q8_data", 2201963, "ad8b051c4e995c46b6bbc4c9727d53678aabed1f452afbf2a82bd093317ae8bb"),
)


def build(destination: Path):
    header = bytearray(pack("<I32sI", 1, b"mn5q8_cn", len(FILES)))
    payload = bytearray()
    offset = len(header) + 40 * len(FILES)
    for name, length, checksum in FILES:
        with urlopen(f"{SOURCE}/{name}", timeout=45) as response:
            model = response.read(length + 1)
        if len(model) != length or sha256(model).hexdigest() != checksum:
            raise RuntimeError(f"Model source did not match {name}")
        header += pack("<32sII", name.encode(), offset + len(payload), length)
        payload += model
    destination.write_bytes(header + payload)
    print(f"Packed {len(header) + len(payload):,} verified model bytes")


if __name__ == "__main__":
    build(Path(sys.argv[1]))
