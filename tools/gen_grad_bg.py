#!/usr/bin/env python3
# 生成 idf/main/grad_bg.h —— 首屏（P1 时间页）三段横向渐变底
#
# 设计：CSS linear-gradient(90deg, #FFF7FF 0%, #FFE7EE 65%, #FFDBEE 100%)
#   · 三段停点是从原 960x1 素材反推出来的（原素材 960 px 只有 10 种颜色，
#     但 565 量化边界的位置能精确反解出连续曲线的斜率，两端与拐点都吻合）。
#   · R 全程 255，实际只有 G 247→219、B 255→238 在动 —— 色差很小，所以必须抖动。
#
# 输出 960x8（8x8 Bayer 一个周期），固件里仍用 LV_IMAGE_ALIGN_TILE 纵向平铺。
import io
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dither565 import sample, to565, emit_image  # noqa: E402

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "idf", "main", "grad_bg.h")

W, H = 960, 8
STOPS = [
    (0.00, (0xFF, 0xF7, 0xFF)),
    (0.65, (0xFF, 0xE7, 0xEE)),
    (1.00, (0xFF, 0xDB, 0xEE)),
]

colors = sample(STOPS, W)
px = to565(colors, W, H, dither=True)

txt = [
    "// grad_bg.h — %dx%d 三段横向渐变 RGB565（8x8 Bayer 抖动），TILE 平铺铺底。" % (W, H),
    "// 由 tools/gen_grad_bg.py 生成，勿手改。",
    "//",
    "// 为什么是 960x8 而不是 960x1：这块板子全程 16 位（5/6/5），这段渐变色差只有",
    "// G 247->219、B 255->238，不抖动时 960 px 只剩 10 档、单段最宽 154 px，肉眼就是",
    "// 一条条竖色带。8 行高才能让抖动在纵向也有变化，平铺时图案每 8 行重复一次，看不出来。",
    "#pragma once",
    "#include <stdint.h>",
    '#include "lvgl.h"',
    "",
    emit_image("kGradBg", px, W, H, ""),
]

with io.open(OUT, "w", encoding="utf-8", newline="\n") as f:
    f.write("\n".join(txt))
print("wrote", os.path.normpath(OUT))
print("首/中/末 = %04X %04X %04X" % (px[0], px[W // 2], px[W - 1]))
print("不同颜色数 = %d" % len(set(px)))
