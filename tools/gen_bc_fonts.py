# -*- coding: utf-8 -*-
"""gen_bc_fonts.py — 大屏时间页（第 5 页）字库

坐标/字号来自用户 2026-11-04 在布局编辑器里定稿的那版：
  时间 250px、秒 46px、温度 70px、日期行 36px、天气状况 22px、天气明细 20px。
签名那行用现成的全量字库 font_msg_26，不在这里生成（新出一份全量 24px 装不进剩余分区）。

大数字一律 **微软雅黑 Bold（msyhbd.ttf）** —— 第 1 页的 font_time_132 就是它生成的
（见该文件头部 Opts），第 5 页必须和第一页同一款字，否则 Consolas 的斜杠 0 会显得突兀。

重新生成：python tools/gen_bc_fonts.py
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT = os.path.join(ROOT, "idf", "main", "fonts")
MSYH = os.path.join(HERE, "fonts", "msyh.ttf")
BIG = os.path.join(HERE, "fonts", "msyhbd.ttf")   # 与第 1 页 font_time_132 同源
LVC = "lv_font_conv.cmd" if os.name == "nt" else "lv_font_conv"

# 天气状况文案（与 gen_p4_fonts.py 的 CNWEATHER 保持同一份，心知返回什么都有字）
# 尾部是本页自己的兜底串："等待数据" / "未配置密钥"
CNWEATHER = "晴多云少间局部阴阵雨雷伴有冰雹夹雪小中大暴特雾霾浓强扬沙浮尘未知热冷转微到短" \
            "等待数据配置密钥"
# 日期行：11月04日 星期三 · 在一起 112 天
CNDATE = "月日星期一二三四五六在一起天"
# 天气明细：高 28° 低 19° / 湿度 62% / 风 3 级 / 更新 07:35 + 兜底串
# （城市名单独用全量字库 font_msg_22，因为它是用户随便填的中文，固定字集盖不住）
CNDETAIL = "高低湿度风级更新今日未设置城尚"


def ranges(chars):
    return ",".join("0x%04X" % ord(c) for c in chars)


def gen(size, name, ascii_range, font, cjk=""):
    cmd = [LVC, "--font", font, "--size", str(size), "--bpp", "4",
           "--format", "lvgl", "--no-compress",
           "--range", ascii_range]
    if cjk:
        cmd += ["--range", ranges(cjk)]
    cmd += ["-o", os.path.join(OUT, name + ".c"), "--lv-font-name", name]
    print(" ".join(cmd))
    subprocess.run(cmd, check=True)
    out = os.path.join(OUT, name + ".c")
    with open(out, encoding="utf-8") as f:
        s = f.read()
    s = s.replace('#include "lvgl/lvgl.h"', '#include "lvgl.h"')
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(s)


def main():
    os.makedirs(OUT, exist_ok=True)
    print("大数字字体：", BIG)
    # 时间 230px：0-9 和冒号（冒号和数字同一份字库，基线天然对齐）。
    # 定稿写的是 250，但那是按预览里 Consolas 的字宽 0.55em 算的；
    # 第 1 页用的是微软雅黑 Bold，实测 adv=154@250px（0.616em），整行 734px，
    # 加上秒就顶到天气栏（x=804）。降到 230px 后整行 672、秒 697..754，留 50px 余量。
    gen(230, "font_bc_230", "0x30-0x3A", BIG)
    # 冒号单独一份 200px：实拍反馈两点还是偏大、视觉重量压过数字。
    # 跨字号对齐要同时补基线差和墨迹中心差，公式在 big_clock.cpp 里。
    gen(200, "font_bc_colon", "0x3A", BIG)
    # 秒 46px：数字 + 冒号 + 短横（没校时前占位是 "--"，少了 - 就是两个方框）
    gen(46, "font_bc_46", "0x2D,0x30-0x3A", BIG)      # 样式1 的秒
    gen(54, "font_bc_54", "0x2D,0x30-0x3A", BIG)      # 样式2 的秒（V95：用户要"大一点点"）
    # 温度 70px：数字、短横、小数点、°（Consolas 没有 ℃ 这个码位，
    # 温度统一用「26°」这种写法，℃ 只出现在 20px 明细里，那份用微软雅黑生成）
    gen(70, "font_bc_70", "0x20,0x2D,0x2E,0x30-0x3A,0xB0", BIG)
    # 日期行 36px：数字 + · + 中文
    gen(36, "font_bc_36", "0x20,0x30-0x39,0xB7", MSYH, CNDATE)
    # 天气状况 22px
    gen(22, "font_bc_22", "0x20,0x2D,0x30-0x39,0xB0", MSYH, CNWEATHER)
    # 天气明细 20px：数字 + ° ℃ % · : 短横 + 中文（"高28° 低19°"、"湿度62%"、"更新 07:35"）
    gen(20, "font_bc_20", "0x20,0x25,0x2D,0x2E,0x30-0x3A,0xB0,0xB7,0x2103,0xFF05", MSYH, CNDETAIL)
    # 签名行前面的爱心：雅黑/黑体都没有 U+2665，只有 Segoe UI Symbol 有。
    # 这是一次性生成、产物提交进仓库的 .c，编译本身不依赖这个系统字体。
    heart = r"C:\Windows\Fonts\seguisym.ttf"
    if os.path.exists(heart):
        gen(26, "font_bc_heart", "0x2665", heart)
    else:
        print("跳过爱心字库：找不到", heart)
    return 0


if __name__ == "__main__":
    sys.exit(main())
