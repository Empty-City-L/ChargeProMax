// lvgl_glue.cpp — 见 lvgl_glue.h
//
// v16（2026-10-26）双 fb 全帧管线：
//   LVGL 用整帧缓冲（RENDER_MODE_FULL，960x376 PSRAM），flush 回调把整帧
//   旋转拷贝到 panel_write_fb() 拿到的"非扫描帧"，再 panel_flip() 翻换。
//   读写不同内存 → v15 的"分带刷新 vs bounce 补货竞态重影"结构性消除。
//   整帧旋转用 32x32 分块（源/目的 cacheline 都吃满，~1.4MB 流量/帧）。
//
// 回退路径：若 PSRAM 整帧分配失败（极小概率），降回 v15 带 - 12 行 PARTIAL
// 缓冲 + 分带门禁 + 手动 msync（保留旧机制，应对 WiFi 极限内存场景）。
#include "lvgl_glue.h"

#include <stdio.h>
#include <string.h>

#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "panel_lcd.h"

namespace {
constexpr int kW = 960;   // 逻辑横屏宽
constexpr int kH = 376;   // 逻辑横屏高
constexpr int kPW = 376;  // 面板物理宽（行内像素）
constexpr int kPH = 960;  // 面板物理高（行数）

uint32_t s_flush_calls = 0;
uint32_t s_flush_px = 0;
// 正数 = 画面上移；串口 yu/yd 实时调（默认 0，稳定基线不加偏移）
volatile int s_y_shift = 0;
int s_last_a[4] = {-1, -1, -1, -1};

bool s_full_mode = false;  // true = v16 整帧+双fb管线；false = v15 分带回退

// ---- v16：整帧旋转拷贝 ----
// 源：LVGL 行主序 960x376（row-major）。dst：面板 fb[(959-x)*376 + yy]。
// 32x32 分块：每块源读 32 行 × 64B 连续，目的写 32 条面板行 × 64B 连续
// ——读写两侧都正好铺满 32B cacheline，无 strided 浪费。
void blit_full_rotate(uint16_t* dst, const uint16_t* src) {
  constexpr int kCell = 32;
  alignas(16) uint16_t cell[kCell][kCell];
  const int shift = s_y_shift;
  for (int ty = 0; ty < kH; ty += kCell) {
    for (int tx = 0; tx < kW; tx += kCell) {
      for (int y = 0; y < kCell; ++y) {
        memcpy(&cell[y][0], src + (size_t)(ty + y) * kW + tx,
               kCell * sizeof(uint16_t));
      }
      for (int x = 0; x < kCell; ++x) {
        uint16_t* drow = dst + (size_t)(kPH - 1 - (tx + x)) * kPW;
        const uint16_t* crow = &cell[0][x];  // 列 x 的 32 个连续 y 值
        if (shift == 0) {
          for (int y = 0; y < kCell; ++y) drow[ty + y] = crow[(size_t)y * kCell];
        } else {
          for (int y = 0; y < kCell; ++y) {
            int yy = ty + y + shift;
            if (yy < 0) yy += kH;
            else if (yy >= kH) yy -= kH;
            drow[yy] = crow[(size_t)y * kCell];
          }
        }
      }
    }
  }
}

// ---- v16 flush：整帧一个回调，旋转 + 发布 ----
void flush_cb_full(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
  (void)area;
  s_flush_calls++;
  s_last_a[0] = 0; s_last_a[1] = 0; s_last_a[2] = kW - 1; s_last_a[3] = kH - 1;
  const uint16_t* src = (const uint16_t*)px_map;
  if (src != nullptr) {
    s_flush_px += (uint32_t)kW * kH;
    // 帧闸门：等上一次 flip 生效（旧帧脱离扫描），拿到本次安全写帧
    uint16_t* dst = panel_write_fb(120);
    if (dst != nullptr) {
      blit_full_rotate(dst, src);
      panel_flip();
    }
  }
  lv_display_flush_ready(disp);
}

// ---- v15 回退 flush：12 行 PARTIAL + 分带门禁 + 手动 msync ----
// 关键（V43 验证过的稳定方案）：整页/大脏区按 60 个逻辑列 = 60 条面板行
// 分带，每带各自等 wait_scan_clear、只写这一带、立即 msync。
void flush_cb_banded(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
  int x1 = area->x1, y1 = area->y1, x2 = area->x2, y2 = area->y2;
  if (x1 < 0) x1 = 0;
  if (y1 < 0) y1 = 0;
  if (x2 > kW - 1) x2 = kW - 1;
  if (y2 > kH - 1) y2 = kH - 1;
  s_flush_calls++;
  s_last_a[0] = x1; s_last_a[1] = y1; s_last_a[2] = x2; s_last_a[3] = y2;
  if (x1 <= x2 && y1 <= y2) {
    s_flush_px += (uint32_t)(x2 - x1 + 1) * (y2 - y1 + 1);
    const uint32_t area_px = (uint32_t)(x2 - x1 + 1) * (y2 - y1 + 1);
    if (area_px > 15000) {
      printf("[flush-big] (%d,%d)-(%d,%d) %u px\n", x1, y1, x2, y2,
             (unsigned)area_px);
    }
    const uint16_t* src = (const uint16_t*)px_map;
    uint16_t* fb = (uint16_t*)panel_fb_ptr();
    if (fb != nullptr && src != nullptr) {
      const int sw = x2 - x1 + 1;
      const int sh = y2 - y1 + 1;
      constexpr int kBandCols = 60;  // 一带 = 60 逻辑列 = 60 条面板行
      // 面板扫描行 0->959；逻辑列 x 递减对应面板行递增，按扫描方向推进
      for (int xs = x2; xs >= x1; xs -= kBandCols) {
        const int xe = xs;
        const int xb = (xs - kBandCols + 1 > x1) ? xs - kBandCols + 1 : x1;
        panel_wait_scan_clear(xb, xe, 50);
        for (int x = xb; x <= xe; ++x) {
          uint16_t* row = fb + (size_t)(kPH - 1 - x) * kPW;
          for (int i = 0; i < sh; ++i) {
            int yy = y1 + i - s_y_shift;
            if (yy < 0) yy += kH;
            else if (yy >= kH) yy -= kH;
            row[yy] = src[(size_t)i * sw + (x - x1)];
          }
        }
        // 本带回写（面板行 959-xe .. 959-xb），下一带继续等自己的安全窗
        const int row_lo = kPH - 1 - xe;
        const int row_hi = kPH - 1 - xb;
        esp_cache_msync((uint8_t*)fb + (size_t)row_lo * kPW * 2,
                        (size_t)(row_hi - row_lo + 1) * kPW * 2,
                        ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
      }
    }
  }
  lv_display_flush_ready(disp);
}
}  // namespace

namespace lvgl_glue {

void adjust_y(int delta) {
  int v = s_y_shift + delta;
  if (v < -24) v = -24;
  if (v > 24) v = 24;
  s_y_shift = v;
  printf("lvgl: y_shift=%d (positive=up)\n", v);
}

int y_shift() { return s_y_shift; }

void dbg_report() {
  static uint32_t last_px = 0, last_calls = 0;
  printf("[flush] calls=%u(+%u) px=%uK(+%uK) last_area=(%d,%d)-(%d,%d) %s heap int=%uK ps=%uK\n",
         (unsigned)s_flush_calls, (unsigned)(s_flush_calls - last_calls),
         (unsigned)(s_flush_px / 1000), (unsigned)((s_flush_px - last_px) / 1000),
         s_last_a[0], s_last_a[1], s_last_a[2], s_last_a[3],
         s_full_mode ? "FULL" : "BANDED",
         (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
         (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  last_px = s_flush_px;
  last_calls = s_flush_calls;
}

void create_display() {
  lv_display_t* disp = lv_display_create(kW, kH);
  // v16 整帧缓冲：960x376x2B = 721,920B，必须 PSRAM
  constexpr size_t kFullBytes = (size_t)kW * kH * 2;
  uint8_t* b1 =
      (uint8_t*)heap_caps_malloc(kFullBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  s_full_mode = (b1 != nullptr);
  if (s_full_mode) {
    lv_display_set_flush_cb(disp, flush_cb_full);
    lv_display_set_buffers(disp, b1, nullptr, kFullBytes,
                           LV_DISPLAY_RENDER_MODE_FULL);
    printf("lvgl: manual display 960x376, FULL 1x%uB PSRAM (b1=%p) + double-fb pipeline\n",
           (unsigned)kFullBytes, (void*)b1);
  } else {
    // 整帧分配失败（极小概率）→ 回退 v15 分带管线
    lv_display_set_flush_cb(disp, flush_cb_banded);
    constexpr int kBufLines = 12;
    const size_t buf_bytes = (size_t)kW * kBufLines * 2;
    b1 = (uint8_t*)heap_caps_malloc(buf_bytes,
                                    MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const bool is_internal = (b1 != nullptr);
    if (b1 == nullptr) {
      b1 = (uint8_t*)heap_caps_malloc(buf_bytes,
                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      printf("lvgl: internal draw buffer alloc failed, fallback PSRAM\n");
    }
    if (b1 == nullptr) {
      printf("lvgl: FATAL buffer alloc failed\n");
    } else {
      lv_display_set_buffers(disp, b1, nullptr, buf_bytes,
                             LV_DISPLAY_RENDER_MODE_PARTIAL);
    }
    printf("lvgl: FALLBACK manual display 960x376, partial 1x%uB %s (b1=%p, %d lines)\n",
           (unsigned)buf_bytes, is_internal ? "internal" : "PSRAM",
           (void*)b1, kBufLines);
  }
  printf("lvgl: y_shift=%d (positive=up, yu/yd adjust)\n", (int)s_y_shift);
}

}  // namespace lvgl_glue
