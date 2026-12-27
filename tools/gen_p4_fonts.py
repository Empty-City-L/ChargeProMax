# -*- coding: utf-8 -*-
"""gen_p4_fonts.py — 生成第 4 页（天气）字库

中文一律用 Unicode 码点 --range 传入（Git Bash 下 --symbols 传中文会被编码破坏）。
重新生成：python tools/gen_p4_fonts.py
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT = os.path.join(ROOT, "idf", "main", "fonts")
FONT = os.path.join(HERE, "fonts", "msyh.ttf")
LVC = "lv_font_conv.cmd" if os.name == "nt" else "lv_font_conv"

# 第 4 页静态中文：日期/星期/今天明天后天/今日 湿度 风 级
CN32 = "月日星期一二三四五六今天明后湿度风级"
# 心知天气可能返回的状况文案（按 text 建表；含未收录时的"未知"）
# V77：补 "小"（小雨曾显示方框）、"转"（小雨转多云）、"微/到/短"
CNWEATHER = "晴多云少间局部阴阵雨雷伴有冰雹夹雪小中大暴特雾霾浓强扬沙浮尘未知热冷转微到短"


def ranges(chars):
    return ",".join("0x%04X" % ord(c) for c in chars)


def gen(size, name, extra_ranges, cjk="", bpp=4):
    cmd = [LVC, "--font", FONT, "--size", str(size), "--bpp", str(bpp),
           "--format", "lvgl", "--no-compress",
           "--range", extra_ranges,
           "-o", os.path.join(OUT, name + ".c"),
           "--lv-font-name", name]
    if cjk:
        cmd[-2:-2] = ["--range", ranges(cjk)]
    print(" ".join(cmd))
    subprocess.run(cmd, check=True)
    # lv_font_conv 新版会生成 #include "lvgl/lvgl.h"，本工程 include 路径没有
    # lvgl/ 目录（组件目录叫 lvgl__lvgl），统一改成 "lvgl.h"。
    out = os.path.join(OUT, name + ".c")
    with open(out, encoding="utf-8") as f:
        s = f.read()
    s = s.replace('#include "lvgl/lvgl.h"', '#include "lvgl.h"')
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(s)


def main():
    os.makedirs(OUT, exist_ok=True)
    # 92px 时钟：数字/冒号/短横（未校时显示 --:--）
    gen(92, "font_p4_92", "0x2D,0x30-0x3A")
    # 32px：ASCII + ° + ℃ + 日期/星期/今天明天后天/今日湿度风级
    gen(32, "font_p4_32", "0x20-0x7E,0xB0,0x2103", CN32)
    # 34px 天气状况
    gen(34, "font_p4_34", "0x2D,0x30-0x39,0xB0", CNWEATHER)
    # 26px 预报日期 + 天气状况
    gen(26, "font_p4_26", "0x2D-0x3A,0xB0", CNWEATHER)
    # 40px 预报高温（数字 + °）
    gen(40, "font_p4_40", "0x2D,0x2E,0x30-0x39,0xB0")
    # 20px 更新时间（· HH:MM）
    gen(20, "font_p4_20", "0x20,0x2D,0x2E,0x30-0x3A,0xB7")


if __name__ == "__main__":
    sys.exit(main())
