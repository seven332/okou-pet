#!/usr/bin/env python3
"""Convert the bundled PNGs to compile-time image data."""
from pathlib import Path
import sys

source, output = map(Path, sys.argv[1:])
lines = ["#pragma once", "#include <cstdint>", "namespace icons {"]
for icon in sorted(source.glob("*.png")):
    lines.append(f"inline constexpr std::uint8_t {icon.stem}[] = {{")
    data = icon.read_bytes()
    for start in range(0, len(data), 16):
        lines.append("    " + ", ".join(f"0x{byte:02x}" for byte in data[start:start + 16]) + ",")
    lines.append("};")
lines.append("}  // namespace icons")
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text("\n".join(lines) + "\n")
