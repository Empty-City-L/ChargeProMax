# -*- coding: utf-8 -*-
"""gen_p2_assets.py — 生成第2页资产：背景图 + 图标（LVGL 9 C 数组）

背景 960×376 RGB565（渐变 115° + 两团柔光 + 底部波浪，按规格烘焙）。
图标 PNG → RGB565A8（LV_COLOR_FORMAT_RGB565A8：RGB565 面 + A8 面）。

重新生成：python tools/gen_p2_assets.py <交接包icons目录> <输出目录>
"""
import os
import sys
import struct
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ICONS = sys.argv[1] if len(sys.argv) > 1 else r"C:\Users\foam\Desktop\项目交接\ChargeProMax-桌面终端UI交接-20261025\资源\icons_alpha"
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, "..", "idf", "main")

W, H = 960, 376


def rgb565(r, g, b):
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def gen_bg():
    """115° 三段渐变 + 左上/右下柔光 + 底部波浪椭圆。"""
    img = Image.new("RGB", (W, H))
    px = img.load()
    # 115° 渐变：把 115° 方向投影做 3-stop 插值（0,0)->(W,H) 方向近似
    stops = [(0.0, (0xFF, 0xF6, 0xFA)), (0.45, (0xFF, 0xFA, 0xFD)), (1.0, (0xFF, 0xED, 0xF5))]
    diag = W + H
    for y in range(H):
        for x in range(0, W):
            t = (x * 0.42 + y * 0.9) / diag  # ~115° 方向
            for i in range(len(stops) - 1):
                a, ca = stops[i]
                b, cb = stops[i + 1]
                if t <= b or i == len(stops) - 2:
                    tt = 0 if b <= a else max(0.0, min(1.0, (t - a) / (b - a)))
                    c = tuple(round(ca[k] + (cb[k] - ca[k]) * tt) for k in range(3))
                    break
            px[x, y] = c
    # 柔光两团
    glow = Image.new("L", (W, H), 0)
    gd = ImageDraw.Draw(glow)
    gd.ellipse([-W * 0.25, -H * 0.35, W * 0.45, H * 0.42], fill=110)   # 左上 #FFD5E8
    gd.ellipse([W * 0.55, H * 0.6, W * 1.3, H * 1.45], fill=110)       # 右下 #FFC8E1
    pink = Image.new("RGB", (W, H), (0xFF, 0xD5, 0xE8))
    img = Image.composite(pink, img, glow.point(lambda v: v // 2))
    # 底部波浪椭圆 rgba(255,216,233,.6)
    wave = Image.new("L", (W, H), 0)
    wd = ImageDraw.Draw(wave)
    wd.ellipse([-140, H - 96 - 24, W + 140, H - 96 - 24 + 120 + 48], fill=153)  # .6*255≈153
    wpink = Image.new("RGB", (W, H), (0xFF, 0xD8, 0xE9))
    img = Image.composite(wpink, img, wave)
    return img


def to_argb8888_c(img, name, comment):
    """LVGL LV_COLOR_FORMAT_ARGB8888：内存字节序 B,G,R,A（0xAARRGGBB 的小端展开）"""
    img = img.convert("RGBA")
    w, h = img.size
    data = bytearray()
    for y in range(h):
        for x in range(w):
            r, g, b, a = img.getpixel((x, y))
            data += bytes((b, g, r, a))
    lines = [f"// {comment}  {w}x{h} ARGB8888"]
    lines.append(f"static const uint8_t {name}_data[{w * h * 4}] = {{")
    for i in range(0, len(data), 16):
        lines.append("    " + ",".join(f"0x{x:02X}" for x in data[i:i + 16]) + ",")
    lines.append("};")
    lines.append(f"const lv_image_dsc_t {name} = {{")
    lines.append("    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888, "
                 f".flags = 0, .w = {w}, .h = {h}, .stride = {w * 4}, .reserved_2 = 0}},")
    lines.append(f"    .data_size = sizeof({name}_data),")
    lines.append(f"    .data = {name}_data,")
    lines.append("    .reserved = nullptr,")
    lines.append("    .reserved_2 = nullptr,")
    lines.append("};")
    return "\n".join(lines) + "\n"


def icon(fname, size, name, comment):
    p = os.path.join(ICONS, fname)
    img = Image.open(p).convert("RGBA").resize((size, size), Image.LANCZOS)
    return to_argb8888_c(img, name, comment)


def main():
    # 头文件只放声明：p2_bg 是 722KB，若定义在头文件里，每个 include 的 .cpp 各存一份
    # （实测 page2/page3/page4 三份 = 2.1MB flash）。定义统一放 p2_assets.c。
    decls, defs = [], []
    defs.append('// p2_assets.c — 第2页资产定义（tools/gen_p2_assets.py 生成，勿手改）')
    defs.append('#include "p2_assets.h"')
    defs.append("")

    # 背景：单独 RGB565（不透明）
    bg = gen_bg()
    w, h = bg.size
    data = bytearray()
    for y in range(h):
        for x in range(w):
            r, g, b = bg.getpixel((x, y))
            data += struct.pack("<H", rgb565(r, g, b))
    lines = [f"static const uint8_t p2_bg[{w * h * 2}] = {{"]
    for i in range(0, len(data), 16):
        lines.append("    " + ",".join(f"0x{x:02X}" for x in data[i:i + 16]) + ",")
    lines.append("};")
    lines.append("const lv_image_dsc_t p2_bg_img = {")
    lines.append("    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, "
                 f".flags = 0, .w = {w}, .h = {h}, .stride = {w * 2}, .reserved_2 = 0}},")
    lines.append("    .data_size = sizeof(p2_bg),")
    lines.append("    .data = p2_bg,")
    lines.append("    .reserved = nullptr,")
    lines.append("    .reserved_2 = nullptr,")
    lines.append("};")
    defs.append(chr(10).join(lines))
    defs.append("")
    decls.append("extern const lv_image_dsc_t p2_bg_img;")

    icons = [
        ("icon_channel_1a_pink.png", 30, "ic_1a", "口位图标 1A"),
        ("icon_channel_2a_purple.png", 30, "ic_2a", "口位图标 2A"),
        ("icon_channel_3a_green.png", 30, "ic_3a", "口位图标 3A"),
        ("icon_channel_4a_orange.png", 30, "ic_4a", "口位图标 4A"),
        ("icon_channel_1c_blue.png", 30, "ic_1c", "口位图标 1C"),
        ("icon_channel_disabled.png", 30, "ic_off", "口位图标 禁用"),
        ("icon_input_voltage.png", 28, "ic_vin", "输入电压"),
        ("icon_input_current.png", 28, "ic_iin", "输入电流"),
        ("icon_input_power.png", 28, "ic_pin", "输入功率"),
        ("icon_temperature.png", 28, "ic_tmp", "温度"),
        ("bunny_default.png", 28, "ic_bunny", "兔子"),
    ]
    for fname, size, name, comment in icons:
        defs.append(icon(fname, size, name, comment))
        decls.append(f"extern const lv_image_dsc_t {name};")

    header = ["// p2_assets.h — 第2页资产声明（定义在 p2_assets.c，tools/gen_p2_assets.py 生成）",
              "#pragma once", '#include "lvgl.h"', "#include <stdint.h>", ""] + decls
    out_h = os.path.join(OUT, "p2_assets.h")
    out_c = os.path.join(OUT, "p2_assets.c")
    with open(out_h, "w", encoding="utf-8") as f:
        f.write(chr(10).join(header) + chr(10))
    with open(out_c, "w", encoding="utf-8") as f:
        f.write(chr(10).join(defs) + chr(10))
    print("written", out_h, os.path.getsize(out_h), "bytes")
    print("written", out_c, os.path.getsize(out_c), "bytes")


if __name__ == "__main__":
    main()
