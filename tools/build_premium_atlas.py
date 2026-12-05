#!/usr/bin/env python3
"""Build one transparent 320x448 RGBA atlas: three icons and shaped Arabic labels."""
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
svg = r'''<svg xmlns="http://www.w3.org/2000/svg" width="320" height="512" viewBox="0 0 320 512">
<g fill="none" stroke="#EAF6FF" stroke-width="5" stroke-linecap="round" stroke-linejoin="round">
  <!-- gamepad -->
  <path d="M20 17 Q9 17 7 31 L2 53 Q0 67 13 67 Q20 67 28 56 L36 47 H60 L68 56 Q76 67 84 67 Q97 67 94 53 L89 31 Q87 17 76 17 Z"/>
  <path d="M23 28 V44 M15 36 H31 M67 32 H68 M78 42 H79"/>
  <!-- settings gear -->
  <path d="M145 17 L151 17 L155 27 L164 31 L174 27 L180 33 L176 43 L180 52 L190 56 L190 64 L180 68 L176 78 L180 88 L174 94 L164 90 L155 94 L151 104 L143 104 L139 94 L130 90 L120 94 L114 88 L118 78 L114 68 L104 64 L104 56 L114 52 L118 43 L114 33 L120 27 L130 31 L139 27 Z" transform="translate(0,-12)"/>
  <circle cx="147" cy="52" r="16"/>
  <!-- info -->
  <circle cx="288" cy="48" r="39"/>
  <path d="M288 43 V70 M288 27 V29"/>
</g>
<g fill="#F5FAFF" font-family="Noto Naskh Arabic, Noto Sans Arabic, sans-serif" font-weight="700" text-anchor="middle" direction="rtl" unicode-bidi="plaintext">
  <text x="160" y="145" font-size="27">مكتبة الألعاب</text>
  <text x="160" y="195" font-size="29">الإعدادات</text>
  <text x="160" y="245" font-size="29">حول التطبيق</text>
  <text x="160" y="295" font-size="27">واجهة PS5 Premium V</text>
  <text x="160" y="350" font-size="31">اضغط X للمتابعة</text>
  <text x="160" y="397" font-size="24">استخدم الأسهم للتنقل</text>
  <text x="160" y="435" font-size="23">X اختيار   -   O رجوع</text>
  <text x="160" y="490" font-size="30">هذه ترجمة تجريبية</text>
</g>
</svg>'''
with tempfile.TemporaryDirectory() as tmp:
    svg_path = pathlib.Path(tmp) / "atlas.svg"
    png_path = pathlib.Path(tmp) / "atlas.png"
    raw_path = pathlib.Path(tmp) / "atlas.rgba"
    svg_path.write_text(svg, encoding="utf-8")
    subprocess.run(["rsvg-convert", "-o", str(png_path), str(svg_path)], check=True)
    subprocess.run(["convert", str(png_path), "-depth", "8", "RGBA:" + str(raw_path)], check=True)
    data = raw_path.read_bytes()
    if len(data) != 320 * 512 * 4:
        raise SystemExit(f"unexpected atlas size: {len(data)}")
out = ROOT / "native-rsxkit" / "premium_atlas.h"
with out.open("w", encoding="ascii") as f:
    f.write("#ifndef P5_PREMIUM_ATLAS_H\n#define P5_PREMIUM_ATLAS_H\n#include <stdint.h>\n")
    f.write("#define PREMIUM_ATLAS_WIDTH 320u\n#define PREMIUM_ATLAS_HEIGHT 512u\n")
    f.write("static const uint8_t premium_atlas_rgba[] = {\n")
    for i in range(0, len(data), 24):
        f.write(",".join("0x%02X" % b for b in data[i:i+24]) + ",\n")
    f.write("};\n#endif\n")
print(f"Generated {out} ({len(data)} RGBA bytes)")
