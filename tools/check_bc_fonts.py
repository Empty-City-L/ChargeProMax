# -*- coding: utf-8 -*-
"""check_bc_fonts.py — 静态核对大屏时间页每个 label 要画的字符，是否真的在对应字库里

为什么查这个：lv_font_conv 对"字体里没有的码位"是静默跳过的（整段都没有才报错），
少一个字就是一片方框，而且只有实机才看得出来。这里把生成的 .c 里的 cmap 解析出来，
逐字符核对，避免"看着编译过了、上屏全是豆腐块"。

用法：python tools/check_bc_fonts.py
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FONTS = os.path.join(HERE, "..", "idf", "main", "fonts")


def covered(path):
    """解析 LVGL 9 binfont 的 cmap，返回码点集合

    两种块：unicode_list=NULL 是密集段（整段都有）；否则是稀疏段，
    只有 unicode_list 里那些"相对 range_start 的偏移"真的有字。
    把密集段当成全集来算是错的 —— 那会让任何字符都"通过"。
    """
    src = open(path, encoding="utf-8").read()
    cps = set()
    for m in re.finditer(
        r"\.range_start = (\d+), \.range_length = (\d+), \.glyph_id_start = \d+,\s*"
        r"\.unicode_list = (\w+),",
        src,
    ):
        start, length, lst = int(m.group(1)), int(m.group(2)), m.group(3)
        if lst == "NULL":
            cps.update(range(start, start + length))
            continue
        block = re.search(r"static const uint\d+_t %s\[\] = \{(.*?)\n\};" % lst, src, re.S)
        if not block:
            raise RuntimeError("找不到 %s" % lst)
        body = re.sub(r"/\*.*?\*/", "", block.group(1), flags=re.S)
        for v in re.findall(r"0x[0-9A-Fa-f]+|\b\d+\b", body):
            cps.add(start + (int(v, 16) if v.startswith("0x") else int(v)))
    return cps


def fallback_of(name):
    """返回该字库 .fallback 指向的另一个字库名（36px 全量库拆成了两份，见 tools/gen_msg_36.py）"""
    src = open(os.path.join(FONTS, name + ".c"), encoding="utf-8").read()
    m = re.search(r"\.fallback = &(\w+),", src)
    if not m or m.group(1) == "NULL":
        return None
    return m.group(1)


def covered_with_fb(name):
    cps = covered(os.path.join(FONTS, name + ".c"))
    fb = fallback_of(name)
    while fb and os.path.exists(os.path.join(FONTS, fb + ".c")):
        cps |= covered(os.path.join(FONTS, fb + ".c"))
        fb = fallback_of(fb)
    return cps


# 页面上每个 label 实际会出现的文案（含兜底串）
SAMPLES = {
    "font_bc_230": ["0123456789", ":"],
    "font_bc_70": ["2359", ":08", "--", "-5°", "26°", "100°"],
    "font_bc_46": ["0123456789", ":59", ":08", "--"],
    "font_bc_54": ["0123456789", ":59", ":08", "--"],
    "font_bc_colon": [":"],
    "font_bc_36": ["11月04日 星期三", " · ", "在一起 112 天", "12月25日 星期六",
                   "月日星期一二三四五六", "01789"],
    "font_bc_22": ["多云转晴", "阵雨", "雷阵雨", "中雨转大雨", "雾", "霾", "雪", "冰雹",
                   "晴间多云", "等待数据", "未配置密钥", "--", "-5"],
    "font_bc_20": ["高28° 低19°", "湿度62%", "风3级", "更新 07:35", "尚未更新",
                   "湿度 --", "风 --", "今日 --", "--", "-10℃"],
    # 样式2（V94）把星期胶囊、天数、留言也放到这个全量字库上，所以要一起核对
    "font_msg_22": ["杭州", "未设置城市", "北京市", "乌鲁木齐", "呼和浩特",
                    "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六",
                    "· 在一起 112 天", "当知足高于一切幸福将贯彻一生", "晚安，明天见",
                    "等待数据", "未配置密钥"],
    # 样式2（V95）的日期行 + 留言行：同一个全量 36px 库
    "font_msg_36": ["11月04日", "12月25日", "1月1日", "当知足高于一切幸福将贯彻一生",
                    "今天也要一起吃饭", "晚安，明天见", "爱你哦！", "（测试）：；？…",
                    "，。！？、；：“”‘’…—·°℃"],
    # 样式2 的星期胶囊 / 天数（V96 从 22px 提到 30px，用的是第 4 页已有的全量库，不加体积）
    "font_msg_30": ["星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六",
                  "· 在一起 112 天", "· 在一起 1 天"],
    "font_msg_26": ["今天也要一起吃饭", "晚安，明天见", "爱你哦！", "（测试）：；？…"],
    "font_ui_16": ["来自手机 · 21:30", "来自手机 · --:--"],
}


def main():
    bad = 0
    for name, texts in SAMPLES.items():
        path = os.path.join(FONTS, name + ".c")
        if not os.path.exists(path):
            print("FAIL  %s 字库文件不存在" % name)
            bad += 1
            continue
        cps = covered_with_fb(name)
        miss = sorted({c for t in texts for c in t if ord(c) not in cps})
        if miss:
            print("FAIL  %-14s 共 %d 个字，缺 %d 个：%s" % (
                name, len(cps), len(miss), " ".join("%s(U+%04X)" % (c, ord(c)) for c in miss)))
            bad += 1
        else:
            print("PASS  %-14s %d 个字，文案全覆盖" % (name, len(cps)))
    print("\n=== %s ===" % ("全部覆盖" if bad == 0 else "%d 份字库缺字" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
