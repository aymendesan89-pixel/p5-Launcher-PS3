#!/usr/bin/env python3
"""Rasterize the bundled Bootstrap SVG icons into one RSXKit RGBA atlas."""
import pathlib
import subprocess
import tempfile
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
NAMES = ("users", "games", "library", "settings", "power")
SIZE = 64
pixels = bytearray()
with tempfile.TemporaryDirectory() as tmp:
    for name in NAMES:
        svg = ROOT / "assets" / "icons" / (name + ".svg")
        png = pathlib.Path(tmp) / (name + ".png")
        raw = pathlib.Path(tmp) / (name + ".rgba")
        subprocess.run(["rsvg-convert", "-w", str(SIZE), "-h", str(SIZE),
                        "-o", str(png), str(svg)], check=True)
        subprocess.run(["convert", str(png), "-resize", "64x64",
                        "-gravity", "center", "-background", "none",
                        "-extent", "64x64", "-depth", "8", "RGBA:" + str(raw)],
                       check=True)
        data = raw.read_bytes()
        if len(data) != SIZE * SIZE * 4:
            raise SystemExit(f"bad raster size for {name}: {len(data)}")
        pixels.extend(data)

out = ROOT / "native-rsxkit" / "icons.h"
with out.open("w", encoding="ascii") as f:
    f.write("/* Generated from bundled Bootstrap Icons SVG assets. */\n")
    f.write("#ifndef P5_LAUNCHER_ICONS_H\n#define P5_LAUNCHER_ICONS_H\n")
    f.write("#include <stdint.h>\n")
    f.write("static const uint8_t p5_icons_rgba[320 * 64 * 4] = {\n")
    for i in range(0, len(pixels), 16):
        f.write("    " + ",".join(f"0x{v:02x}" for v in pixels[i:i+16]) + ",\n")
    f.write("};\n#endif\n")
print(f"wrote {out} ({len(pixels)} RGBA bytes)")
