#!/usr/bin/env python3
"""Rasterize each SVG to its own RSXKit image slot (no shared atlas slicing)."""
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
NAMES = ("users", "games", "library", "settings")
SIZE = 64
with tempfile.TemporaryDirectory() as tmp:
    rendered = {}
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
        rendered[name] = data

out = ROOT / "native-rsxkit" / "icons.h"
with out.open("w", encoding="ascii") as f:
    f.write("/* Generated independent RGBA icon textures from bundled SVGs. */\n")
    f.write("#ifndef P5_LAUNCHER_ICONS_H\n#define P5_LAUNCHER_ICONS_H\n")
    f.write("#include <stdint.h>\n")
    for name, data in rendered.items():
        f.write(f"static const uint8_t p5_icon_{name}[64 * 64 * 4] = {{\n")
        for i in range(0, len(data), 16):
            f.write("    " + ",".join(f"0x{v:02x}" for v in data[i:i+16]) + ",\n")
        f.write("};\n")
    f.write("#endif\n")
print("wrote four independent 64x64 RGBA icon textures")
