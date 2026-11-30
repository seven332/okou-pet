#!/usr/bin/env python3
"""Write a minimal, deterministic avatar pack for testing the asset build."""
import struct
import sys
from pathlib import Path
from zlib import compress

edge = 208
count = 23
frames = 4
palette = [0xFFBE, 0x7ACD] + [0] * 62
records = []
for mood in range(count):
    track = bytearray()
    for frame in range(frames):
        center = 94 + frame * 5 + mood % 4
        pixels = bytes((x - center) ** 2 + (y - 104) ** 2 < 34 ** 2
                       for y in range(edge) for x in range(edge))
        data = compress(pixels)
        track += struct.pack("<I", len(data)) + data
    records.append(track)

offset = 12 + 4 * count + 2 * len(palette)
header = bytearray(struct.pack("<4s4H", b"OKA2", edge, 12, frames, count))
for track in records:
    header += struct.pack("<I", offset)
    offset += len(track)
header += struct.pack("<64H", *palette)
Path(sys.argv[1]).write_bytes(header + b"".join(records))
