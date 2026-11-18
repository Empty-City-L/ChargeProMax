#!/usr/bin/env python3
# 共享工具：把连续渐变渲染成 RGB565 贴图，并做 8x8 Bayer 有序抖动。
#
# 为什么需要抖动：这块板子从 LVGL 到面板全程 16 位（panel 0x3A=0x50、data_width=16、
# 只有 16 根 RGB 数据线），5/6/5 量化后，色差小的渐变会退化成一条条几十~上百像素宽的
# 硬色带（首屏渐变只剩 10 种颜色、最长一段 154px）。抖动把 ±0.5 LSB 的偏移按 Bayer
# 图案摊到相邻像素上，视觉上把台阶打散成细颗粒，等效多出几倍灰阶。
#
# 贴图必须 ≥8 行高：原来是 960x1 纵向 TILE，每行像素完全相同，抖动只能在 x 方向抖，
# 纵向重复同一图案 → 变成细竖纹。8 行正好是 8x8 Bayer 的一个周期，纵向平铺看不出重复。
import zlib
import struct

BAYER8 = [
    [0, 32, 8, 40, 2, 34, 10, 42],
    [48, 16, 56, 24, 50, 18, 58, 26],
    [12, 44, 4, 36, 14, 46, 6, 38],
    [60, 28, 52, 20, 62, 30, 54, 22],
    [3, 35, 11, 43, 1, 33, 9, 41],
    [51, 19, 59, 27, 49, 17, 57, 25],
    [15, 47, 7, 39, 13, 45, 5, 37],
    [63, 31, 55, 23, 61, 29, 53, 21],
]


def lerp(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def sample(stops, n):
    """stops = [(pos 0..1, (r,g,b)), ...] → 返回 n 个浮点颜色"""
    stops = sorted(stops)
    out = []
    for i in range(n):
        p = i / (n - 1)
        c = stops[-1][1]
        if p <= stops[0][0]:
            c = stops[0][1]
        else:
            for k in range(len(stops) - 1):
                p0, c0 = stops[k]
                p1, c1 = stops[k + 1]
                if p <= p1:
                    c = lerp(c0, c1, 0.0 if p1 == p0 else (p - p0) / (p1 - p0))
                    break
        out.append(c)
    return out


def _clamp(v, hi):
    return 0 if v < 0 else (hi if v > hi else v)


def to565(colors, w, h, dither=True, amp=1.0):
    """连续颜色 → RGB565 像素（w*h 个，逐行）。amp 单位是 LSB。"""
    px = []
    for y in range(h):
        for x in range(w):
            r, g, b = colors[x]
            if dither:
                d = ((BAYER8[y & 7][x & 7] + 0.5) / 64.0 - 0.5) * amp
                r5 = _clamp(round(r / 255.0 * 31 + d), 31)
                g6 = _clamp(round(g / 255.0 * 63 + d), 63)
                b5 = _clamp(round(b / 255.0 * 31 + d), 31)
            else:
                r5 = _clamp(int(r) >> 3, 31)
                g6 = _clamp(int(g) >> 2, 63)
                b5 = _clamp(int(b) >> 3, 31)
            px.append((r5 << 11) | (g6 << 5) | b5)
    return px


def emit_image(name, px, w, h, comment):
    """生成 C 数组 + lv_image_dsc_t 的文本"""
    out = [comment, "inline const uint16_t %s[%d] = {" % (name, len(px))]
    row = []
    for v in px:
        row.append("0x%04X" % v)
        if len(row) == 8:
            out.append("    " + ",".join(row) + ",")
            row = []
    if row:
        out.append("    " + ",".join(row) + ",")
    out.append("};")
    out.append("")
    out.append("inline const lv_image_dsc_t %sImg = {" % name)
    out.append(
        "    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .flags = 0,"
        " .w = %d, .h = %d, .stride = %d, .reserved_2 = 0}," % (w, h, w * 2)
    )
    out.append("    .data_size = sizeof(%s)," % name)
    out.append("    .data = (const uint8_t*)%s," % name)
    out.append("    .reserved = nullptr,")
    out.append("    .reserved_2 = nullptr,")
    out.append("};")
    return "\n".join(out)


def write_png(path, w, h, px):
    """把 565 像素写成 1:1 PNG，用来肉眼对比（不参与固件）"""
    def to8(v):
        return (((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31)

    raw = bytearray()
    for y in range(h):
        raw.append(0)
        for x in range(w):
            raw += bytes(to8(px[y * w + x]))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(bytes(raw), 9)))
        f.write(chunk(b"IEND", b""))
