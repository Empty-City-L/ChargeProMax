# -*- coding: utf-8 -*-
"""gen_clock_font.py — 生成 idf/main/clock_font.h
  1) kClockBig: "0123456789:"（Consolas Bold 110px，单元 72x122）时钟主显示
  2) kClockCjk: 数字/横杠/空格/星期一二三四五六日（微软雅黑 21px，单元 24x24）日期行
  1bit 位图，每行按 cell_w 位打包（MSB 在左）。重新生成：python tools/gen_clock_font.py
"""
import os
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "idf", "main", "clock_font.h")

def render_set(chars, font_path, size, cell_w, cell_h, top):
    font = ImageFont.truetype(font_path, size)
    glyphs = []
    for ch in chars:
        img = Image.new("L", (cell_w, cell_h), 0)
        d = ImageDraw.Draw(img)
        d.text((cell_w // 2, top), ch, font=font, fill=255, anchor="ma")
        rows = []
        for y in range(cell_h):
            b = 0
            for x in range(cell_w):
                if img.getpixel((x, y)) >= 100:
                    b |= 1 << (cell_w - 1 - x)
            rows.append(b)
        glyphs.append(rows)
    return glyphs

def emit(f, name, glyphs, cell_w, cell_h, chars):
    bpr = (cell_w + 7) // 8
    ty = "uint64_t" if bpr > 4 else "uint32_t"
    fmt = "0x%016X" if bpr > 4 else "0x%06X"
    shown = "".join(c if c != " " else "_" for c in chars)
    f.write("// %s 字符集: %s\n" % (name, shown))
    f.write("#define %s_W %d\n#define %s_H %d\n" % (name.upper(), cell_w, name.upper(), cell_h))
    f.write("static const %s %s_bits[%d][%d] = {\n" % (ty, name, len(glyphs), cell_h))
    for rows in glyphs:
        f.write("    {" + ",".join(fmt % r for r in rows) + "},\n")
    f.write("};\n\n")

def emit_index(f, chars, names):
    for ch, nm in zip(chars, names):
        f.write("#define %s %d\n" % (nm, chars.index(ch)))

big_chars = "0123456789:"
cjk_chars = "0123456789- 星期一二三四五六日"
cjk_names = ["CK_%d" % i for i in range(10)] + [
    "CK_DASH", "CK_SPACE", "CK_XING", "CK_QI", "CK_YI", "CK_ER", "CK_SAN",
    "CK_SI", "CK_WU", "CK_LIU", "CK_RI"]

big = render_set(big_chars, r"C:\Windows\Fonts\consolab.ttf", 104, 64, 116, 92)
cjk = render_set(cjk_chars, r"C:\Windows\Fonts\msyh.ttc", 21, 24, 24, 3)

with open(OUT, "w", encoding="utf-8") as f:
    f.write("// clock_font.h — 时钟字体（由 tools/gen_clock_font.py 生成，勿手改）\n")
    f.write("#pragma once\n#include <stdint.h>\n\n")
    emit(f, "kClockBig", big, 64, 116, big_chars)
    emit(f, "kClockCjk", cjk, 24, 24, cjk_chars)
    emit_index(f, cjk_chars, cjk_names)

print("wrote", os.path.abspath(OUT))
