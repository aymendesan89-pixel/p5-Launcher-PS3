#!/usr/bin/env python3
"""Generate PS3 XMB icon and preview background for P5 Launcher."""
from PIL import Image, ImageDraw, ImageFont
import math, os

HERE = os.path.dirname(os.path.abspath(__file__))

def font(size, bold=False):
    candidates = [
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf" if bold else "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation2/LiberationSans-Bold.ttf" if bold else "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf",
    ]
    for path in candidates:
        if os.path.exists(path):
            return ImageFont.truetype(path, size)
    return ImageFont.load_default()

def background(size, top=(5, 13, 39), bottom=(10, 65, 132)):
    w, h = size
    im = Image.new("RGB", size)
    px = im.load()
    for y in range(h):
        t = y / max(1, h - 1)
        for x in range(w):
            glow = max(0.0, 1.0 - math.sqrt(((x-w*.72)/(w*.8))**2 + ((y-h*.2)/(h*.9))**2))
            px[x, y] = tuple(int(top[i]*(1-t) + bottom[i]*t + (12, 30, 55)[i]*glow*.42) for i in range(3))
    return im

# XMB icon: PS3's standard 320x176 icon canvas.
icon = background((320, 176))
d = ImageDraw.Draw(icon, "RGBA")
d.rounded_rectangle((7, 7, 313, 169), radius=22, outline=(75, 178, 255, 190), width=3)
d.ellipse((105, 14, 215, 124), fill=(15, 82, 160, 100), outline=(91, 190, 255, 220), width=3)
d.text((160, 68), "P5", font=font(58, True), anchor="mm", fill=(255,255,255,255), stroke_width=1, stroke_fill=(60,150,255,255))
d.text((160, 139), "LAUNCHER", font=font(19, True), anchor="mm", fill=(220,240,255,255))
icon.save(os.path.join(HERE, "ICON0.PNG"), optimize=True)

# XMB preview background: 1920x1080.
pic = background((1920, 1080), (3, 8, 27), (7, 42, 92))
d = ImageDraw.Draw(pic, "RGBA")
d.ellipse((1190, 120, 1940, 870), fill=(20, 105, 210, 32), outline=(80, 170, 255, 65), width=5)
d.ellipse((1320, 250, 1810, 740), outline=(100, 190, 255, 55), width=3)
d.text((120, 150), "P5 LAUNCHER", font=font(82, True), fill=(245,250,255,245))
d.text((126, 260), "A PS5-inspired dashboard for PlayStation 3", font=font(30), fill=(170,210,245,230))
d.line((125, 335, 780, 335), fill=(70,160,255,180), width=4)
pic.save(os.path.join(HERE, "PIC1.PNG"), optimize=True)
print("Generated ICON0.PNG (320x176) and PIC1.PNG (1920x1080)")
