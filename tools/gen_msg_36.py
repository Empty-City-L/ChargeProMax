# -*- coding: utf-8 -*-
"""gen_msg_36.py — 生成样式2 那两行（日期 + 留言）用的 36px 全量字库

为什么要拆两份：LVGL 不开 LV_FONT_FMT_TXT_LARGE 时，一份字库的 bitmap 上限是 1MB
（lv_font_fmt_txt.h 里 bitmap_index 只有 20 bit）。36px + GB2312 一级字库实测 1.18MB，
lv_font_conv 会直接埋一个 #error。开那个全局开关会把**所有**字库的字形描述表从 8 字节
撑到 16 字节（本工程 CONFIG_SPIRAM_RODATA=y，渲染期读 rodata 的流量也跟着涨，
而这台机器的撕裂/偏移就是靠抠 PSRAM 带宽压下去的）—— 为了几号字不值得。
所以按字集中点切两半，前半那份把 .fallback 指向后半，LVGL 查不到字就自动去后半找，
一个 label 仍然只填一个 font 指针。

字集 = tools/fonts/gb2312_l1.txt（和 font_msg_22/26/28/30 同一份，别自己改），
字体/bpp 也和它们一致，同一页里不同字号的字重才像一套。

重新生成：python tools/gen_msg_36.py
"""
import io
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUTDIR = os.path.join(ROOT, "idf", "main", "fonts")
FONT = os.path.join(HERE, "fonts", "msyh.ttf")
SYMS = os.path.join(HERE, "fonts", "gb2312_l1.txt")
LVC = "lv_font_conv.cmd" if os.name == "nt" else "lv_font_conv"
SIZE = 36
A_NAME = "font_msg_36"      # 常用一半 + ASCII
B_NAME = "font_msg_36b"     # 剩下那一半，靠 A 的 .fallback 找到

EXTRA_RANGE = "0x20-0x7E,0x00B0,0x2103,0xFF05,0x2022"  # ASCII + °℃％•（数字日期行要用 ASCII）


def gen(symbols, name):
    out = os.path.join(OUTDIR, name + ".c")
    cmd = [LVC, "--font", FONT, "--size", str(SIZE), "--bpp", "2", "--format", "lvgl",
           "--no-compress", "--range", EXTRA_RANGE, "--symbols", symbols, "--lv-font-name", name,
           "-o", out]
    r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, encoding="utf-8",
                       errors="replace")
    if r.returncode != 0:
        sys.stdout.write(r.stdout or "")
        sys.stderr.write(r.stderr or "")
        raise SystemExit(r.returncode)
    txt = io.open(out, encoding="utf-8").read()
    # lv_font_conv 默认写 #include "lvgl/lvgl.h"，本工程其它字库都改成了组件内头文件名
    txt = txt.replace('#include "lvgl/lvgl.h"', '#include "lvgl.h"')
    if b"Too large font" in txt.encode("utf-8", "ignore"):
        raise SystemExit("%s 还是超过 1MB，得再切小一点" % name)
    return out, txt


symbols = io.open(SYMS, encoding="utf-8").read().strip()
mid = len(symbols) // 2
print("全量符号 %d 个，拆成 %d + %d" % (len(symbols), mid, len(symbols) - mid))

out_b, txt_b = gen(symbols[mid:], B_NAME)
io.open(out_b, "w", encoding="utf-8", newline="\n").write(txt_b)

out_a, txt_a = gen(symbols[:mid], A_NAME)
# 把 A 的 fallback 接到 B 上（生成的结构体是 const，只能在源码里接好，运行时不碰它）。
# extern 必须放在那截 #ifdef LV_LVGL_H_INCLUDE_SIMPLE ... #else ... #endif **之后** ——
# 放进去会跟着分支一起被预处理掉（本工程没定义那个宏，走的是 #else 那一支）。
if ".fallback = NULL," not in txt_a:
    raise SystemExit("没找到 .fallback 字段，lvgl 版本变了？")
txt_a = txt_a.replace(".fallback = NULL,", ".fallback = &%s," % B_NAME, 1)
anchor = "#ifndef %s" % A_NAME.upper()
if txt_a.count(anchor) < 1:
    raise SystemExit("没找到字库自带的 include guard，插不进 extern 声明")
txt_a = txt_a.replace(anchor, "extern const lv_font_t %s;  // 36px 全量字库的后一半，靠 .fallback 找到\n\n%s"
                      % (B_NAME, anchor), 1)
io.open(out_a, "w", encoding="utf-8", newline="\n").write(txt_a)

for p in (out_a, out_b):
    print("%s  %.1f MB 源码" % (os.path.basename(p), os.path.getsize(p) / 1048576.0))
