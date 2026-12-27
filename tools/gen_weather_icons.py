# -*- coding: utf-8 -*-
"""gen_weather_icons.py — 生成第 4 页天气图标（ARGB8888 C 数组）

8 类：晴 / 多云 / 阴 / 雾 / 小雨 / 大雨 / 雷阵雨 / 雪，各出 68 与 52 两档。
风格对齐 pastel 图标：圆润、浅色高光、无描边。
重新生成：python tools/gen_weather_icons.py
"""
import math
import os

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT = os.path.join(ROOT, "idf", "main", "p4_assets.h")

SS = 4  # 超采样倍数

SUN = (255, 197, 61, 255)
SUN_RAY = (255, 176, 32, 255)
SUN_HI = (255, 226, 150, 255)
CLOUD = (174, 185, 203, 255)
CLOUD_HI = (201, 212, 227, 255)
CLOUD_LO = (147, 163, 184, 255)
BLUE = (169, 200, 236, 255)
BLUE_HI = (205, 226, 249, 255)
DROP = (90, 170, 245, 255)
BOLT = (255, 197, 61, 255)
SNOW = (127, 182, 232, 255)


def rline(d, x1, y1, x2, y2, w, fill):
    d.line((x1, y1, x2, y2), fill=fill, width=int(w))
    r = w / 2.0
    for x, y in ((x1, y1), (x2, y2)):
        d.ellipse((x - r, y - r, x + r, y + r), fill=fill)


def cloud(d, x, y, w, h, fill, hi, lo):
    """x,y = 图形左上；w,h = 云的整体外框"""
    d.ellipse((x + 0.06 * w, y + 0.34 * h, x + 0.50 * w, y + 0.86 * h), fill=fill)
    d.ellipse((x + 0.24 * w, y + 0.14 * h, x + 0.76 * w, y + 0.82 * h), fill=fill)
    d.ellipse((x + 0.52 * w, y + 0.36 * h, x + 0.96 * w, y + 0.88 * h), fill=fill)
    d.rounded_rectangle((x + 0.14 * w, y + 0.60 * h, x + 0.88 * w, y + 0.90 * h),
                        radius=0.15 * h, fill=fill)
    d.ellipse((x + 0.30 * w, y + 0.18 * h, x + 0.62 * w, y + 0.46 * h), fill=hi)
    d.ellipse((x + 0.10 * w, y + 0.52 * h, x + 0.34 * w, y + 0.70 * h), fill=hi)
    d.rounded_rectangle((x + 0.16 * w, y + 0.80 * h, x + 0.86 * w, y + 0.90 * h),
                        radius=0.05 * h, fill=lo)


def sun(d, cx, cy, r, with_rays=True):
    if with_rays:
        for i in range(8):
            a = math.radians(i * 45)
            x1 = cx + math.cos(a) * r * 1.45
            y1 = cy + math.sin(a) * r * 1.45
            x2 = cx + math.cos(a) * r * 2.0
            y2 = cy + math.sin(a) * r * 2.0
            rline(d, x1, y1, x2, y2, r * 0.30, SUN_RAY)
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=SUN)
    d.ellipse((cx - r * 0.55, cy - r * 0.65, cx + r * 0.25, cy + r * 0.05), fill=SUN_HI)


def bolt(d, cx, cy, h):
    w = h * 0.62
    pts = [(cx + w * 0.10, cy - h * 0.50), (cx - w * 0.42, cy + h * 0.08),
           (cx - w * 0.02, cy + h * 0.08), (cx - w * 0.22, cy + h * 0.50),
           (cx + w * 0.44, cy - h * 0.12), (cx + w * 0.04, cy - h * 0.12)]
    d.polygon(pts, fill=BOLT)


def snowflake(d, cx, cy, r, w):
    for i in range(3):
        a = math.radians(i * 60)
        dx, dy = math.cos(a) * r, math.sin(a) * r
        rline(d, cx - dx, cy - dy, cx + dx, cy + dy, w, SNOW)


def draw(kind, size):
    S = size * SS
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    # 有效绘图区 0.10..0.90
    x0, y0, x1, y1 = 0.10 * S, 0.10 * S, 0.90 * S, 0.90 * S
    W, H = x1 - x0, y1 - y0
    cx, cy = S / 2, S / 2

    if kind == "sun":
        sun(d, cx, cy * 1.02, W * 0.21)
    elif kind == "cloudsun":
        sun(d, x0 + W * 0.28, y0 + H * 0.26, W * 0.13)
        cloud(d, x0 + W * 0.05, y0 + H * 0.30, W * 0.92, H * 0.62, BLUE, BLUE_HI, (140, 175, 215, 255))
    elif kind == "cloud":
        cloud(d, x0, y0 + H * 0.12, W, H * 0.78, CLOUD, CLOUD_HI, CLOUD_LO)
    elif kind == "fog":
        cloud(d, x0, y0 - H * 0.02, W, H * 0.66, CLOUD, CLOUD_HI, CLOUD_LO)
        rline(d, x0 + W * 0.08, y0 + H * 0.80, x1 - W * 0.08, y0 + H * 0.80, W * 0.09, CLOUD_LO)
        rline(d, x0 + W * 0.20, y0 + H * 0.98, x1 - W * 0.20, y0 + H * 0.98, W * 0.09, CLOUD_LO)
    elif kind in ("rain", "heavy"):
        cloud(d, x0, y0 - H * 0.02, W, H * 0.62, BLUE, BLUE_HI, (140, 175, 215, 255))
        n = 3 if kind == "rain" else 5
        for i in range(n):
            t = (i + 0.5) / n
            xx = x0 + W * (0.18 + 0.64 * t)
            yy = y0 + H * (0.78 if i % 2 == 0 else 0.86)
            rline(d, xx, yy, xx - W * 0.04, yy + H * 0.16, W * 0.075, DROP)
    elif kind == "thunder":
        cloud(d, x0, y0 - H * 0.02, W, H * 0.62, CLOUD, CLOUD_HI, CLOUD_LO)
        bolt(d, cx, y0 + H * 0.82, H * 0.46)
    elif kind == "snow":
        cloud(d, x0, y0 - H * 0.02, W, H * 0.62, CLOUD_HI, (220, 231, 243, 255), (160, 180, 205, 255))
        for i, fx in enumerate((0.22, 0.50, 0.78)):
            snowflake(d, x0 + W * fx, y0 + H * (0.88 if i % 2 == 0 else 0.80),
                      W * 0.075, W * 0.05)
    return img.resize((size, size), Image.LANCZOS)


def emit(img, name, comment):
    w, h = img.size
    data = bytearray()
    for y in range(h):
        for x in range(w):
            r, g, b, a = img.getpixel((x, y))
            data += bytes((b, g, r, a))
    out = [f"// {comment}  {w}x{h} ARGB8888",
           f"static const uint8_t {name}_data[{w * h * 4}] = {{"]
    for i in range(0, len(data), 16):
        out.append("    " + ",".join(f"0x{v:02X}" for v in data[i:i + 16]) + ",")
    out.append("};")
    out.append(f"static const lv_image_dsc_t {name} = {{")
    out.append("    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888, "
               f".flags = 0, .w = {w}, .h = {h}, .stride = {w * 4}, .reserved_2 = 0}},")
    out.append(f"    .data_size = sizeof({name}_data),")
    out.append(f"    .data = {name}_data,")
    out.append("    .reserved = nullptr,")
    out.append("    .reserved_2 = nullptr,")
    out.append("};")
    return "\n".join(out) + "\n"


KINDS = [("sun", "晴"), ("cloudsun", "多云"), ("cloud", "阴"), ("fog", "雾霾"),
         ("rain", "小雨"), ("heavy", "大雨"), ("thunder", "雷阵雨"), ("snow", "雪")]


def main():
    parts = ["// p4_assets.h — 第4页天气图标（tools/gen_weather_icons.py 生成，勿手改）",
             "#pragma once", '#include "lvgl.h"', "#include <stdint.h>", ""]
    for kind, cn in KINDS:
        for size in (68, 52):
            parts.append(emit(draw(kind, size), f"wx_{kind}_{size}", f"{cn} {size}px"))
    with open(OUT, "w", encoding="utf-8") as f:
        f.write("\n".join(parts))
    print("written", OUT, os.path.getsize(OUT), "bytes")


if __name__ == "__main__":
    main()
