#!/usr/bin/env python3
# 生成 idf/main/bg_blue.h —— 大屏时间「样式2」（蓝白卡片）的冷蓝三段渐变底
#
# 设计：CSS linear-gradient(90deg, #F9FBFD 0%, #F3F7FB 68%, #EAF3F7 100%)
#
# 2026.11.11：贴图从 960x1 改成 960x8，量化到 RGB565 时加 8x8 Bayer 抖动。
#   原来那张 960x1 是纵向 TILE，色差只有 B 253->247，565 量化后只剩 3~4 档，
#   色带比首屏那条粉色底还明显；而且 1 像素高的图没法在纵向抖，只能在 x 方向抖成竖纹。
#   8 行 = 一个 Bayer 周期，纵向平铺时图案每 8 行重复，肉眼无感。见 tools/dither565.py。
#
# 天气卡的"竖直两段渐变"仍然没出图：LVGL 的子对象/背景图不会被父对象圆角裁掉，
# 平铺上去会变成"圆角卡片配直角图"。卡片继续用渐变中值 #DDECF3 实铺（固件里 kB_CARD）。
import io
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dither565 import sample, to565, emit_image  # noqa: E402

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "idf", "main", "bg_blue.h")

W, H = 960, 8
STOPS = [
    (0.00, (0xF9, 0xFB, 0xFD)),
    (0.68, (0xF3, 0xF7, 0xFB)),
    (1.00, (0xEA, 0xF3, 0xF7)),
]

colors = sample(STOPS, W)
px = to565(colors, W, H, dither=True)

txt = [
    "// bg_blue.h — 大屏时间「样式2」的冷蓝三段渐变底（%dx%d RGB565，8x8 Bayer 抖动）。" % (W, H),
    "// 由 tools/gen_blue_bg.py 生成，勿手改。",
    "#pragma once",
    "#include <stdint.h>",
    '#include "lvgl.h"',
    "",
    emit_image("kGradBlue", px, W, H, ""),
]

with io.open(OUT, "w", encoding="utf-8", newline="\n") as f:
    f.write("\n".join(txt))
print("wrote", os.path.normpath(OUT))
print("首/中/末 = %04X %04X %04X" % (px[0], px[W // 2], px[W - 1]))
print("不同颜色数 = %d" % len(set(px)))
