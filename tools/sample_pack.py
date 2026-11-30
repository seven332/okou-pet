#!/usr/bin/env python3
"""Write a deterministic avatar fixture with keyframes and XOR deltas."""
import struct
import sys
from pathlib import Path
from zlib import compress

edge = 208
count = 23
frames = 12
palette = [0xFFBE, 0x7ACD] + [0] * 62
records = []
for mood in range(count):
    track = bytearray()
    previous = None
    for frame in range(frames):
        center = 94 + frame * 5 + mood % 4
        pixels = bytes((x - center) ** 2 + (y - 104) ** 2 < 34 ** 2
                       for y in range(edge) for x in range(edge))
        use_delta = frame not in (0, 4, 6, 10)
        source = bytes(a ^ b for a, b in zip(pixels, previous)) if use_delta else pixels
        data = compress(source)
        descriptor = len(data) | (0x80000000 if use_delta else 0)
        track += struct.pack("<I", descriptor) + data
        previous = pixels
    records.append(track)

offset = 12 + 4 * count + 2 * len(palette)
header = bytearray(struct.pack("<4s4H", b"OKA2", edge, 12, frames, count))
for track in records:
    header += struct.pack("<I", offset)
    offset += len(track)
header += struct.pack("<64H", *palette)
Path(sys.argv[1]).write_bytes(header + b"".join(records))
