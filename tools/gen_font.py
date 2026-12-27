# -*- coding: utf-8 -*-
"""gen_font.py — 生成 src/font8x16.h（ASCII 0x20-0x7E 点阵，等宽 8x16）

用 Windows 自带 Consolas 渲染，阈值二值化。每字形 16 字节（每行 1 字节），
bit7 = 最左像素。重新生成：
    python tools/gen_font.py
"""
import os
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "src", "font8x16.h")

CANDIDATES = [
    r"C:\Windows\Fonts\consola.ttf",
    r"C:\Windows\Fonts\lucon.ttf",
    r"C:\Windows\Fonts\cour.ttf",
]
CELL_W, CELL_H, SIZE, TOP = 8, 16, 13, 1

font_path = next(p for p in CANDIDATES if os.path.exists(p))
font = ImageFont.truetype(font_path, SIZE)

glyphs = []
for code in range(0x20, 0x7F):
    img = Image.new("L", (CELL_W, CELL_H), 0)
    d = ImageDraw.Draw(img)
    d.text((0, TOP), chr(code), font=font, fill=255)
    rows = []
    for y in range(CELL_H):
        b = 0
        for x in range(CELL_W):
            if img.getpixel((x, y)) >= 96:
                b |= 0x80 >> x
        rows.append(b)
    glyphs.append(rows)

with open(OUT, "w", encoding="utf-8") as f:
    f.write("// font8x16.h — ASCII 0x20-0x7E 点阵（由 tools/gen_font.py 生成，勿手改）\n")
    f.write("// 字源: %s size=%d，单元 8x16，bit7=最左像素\n" % (
        os.path.basename(font_path), SIZE))
    f.write("#pragma once\n#include <stdint.h>\n\n")
    f.write("static const uint8_t kFont8x16[96][16] = {\n")
    for i, rows in enumerate(glyphs):
        code = 0x20 + i
        c = chr(code)
        shown = c if c not in ("\\", '"') else "\\" + c
        f.write("    {%s},  // 0x%02X '%s'\n" %
                (",".join("0x%02X" % b for b in rows), code, shown))
    f.write("};\n")

print("wrote", os.path.abspath(OUT), "from", font_path)
