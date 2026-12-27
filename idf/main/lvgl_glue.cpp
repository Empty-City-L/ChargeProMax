// lvgl_glue.cpp — 见 lvgl_glue.h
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

// LVGL 缓冲为行主序：pixel(x,y) 在 src[(y-y1)*sw + (x-x1)]
// 写入面板：逻辑列 x = 面板行 959-x，行内 y 连续
//
// 关键（V43 验证过的稳定方案，不能被编辑器旧缓冲回退掉）：
//   整页/大脏区必须按 **60 个逻辑列 = 60 条面板行** 分带。每带各自等
//   panel_wait_scan_clear、只写这一带、立即 msync。一次性写整宽 960 列
//   会让 722KB 连续写和 RGB DMA 抢 PSRAM -> DMA 欠载 -> 整页上下绕圈。
void flush_cb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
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
      printf("[flush-big] (%d,%d)-(%d,%d) %u px\n", x1, y1, x2, y2, (unsigned)area_px);
    }
    const uint16_t* src = (const uint16_t*)px_map;
    uint16_t* fb = (uint16_t*)panel_fb_ptr();
    if (fb != nullptr && src != nullptr) {
      const int sw = x2 - x1 + 1;
      const int sh = y2 - y1 + 1;
      constexpr int kBandCols = 60;  // 一带 = 60 逻辑列 = 60 条面板行
      // 整屏切页：先等 VSYNC，再让 16 条行带从顶部按扫描顺序推进；
      // 否则中途起写会"扫描线后面的带立即刷、前面的带等扫描"，观感一顿一顿。
      if (area_px > 200000) panel_wait_frame_start(60);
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
  printf("[flush] calls=%u(+%u) px=%uK(+%uK) last_area=(%d,%d)-(%d,%d) heap int=%uK ps=%uK\n",
         (unsigned)s_flush_calls, (unsigned)(s_flush_calls - last_calls),
         (unsigned)(s_flush_px / 1000), (unsigned)((s_flush_px - last_px) / 1000),
         s_last_a[0], s_last_a[1], s_last_a[2], s_last_a[3],
         (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
         (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  last_px = s_flush_px;
  last_calls = s_flush_calls;
}

void create_display() {
  lv_display_t* disp = lv_display_create(kW, kH);
  // V79：48 行绘制缓冲（960×48×2 = 92KB PSRAM）。
  // V77 的整屏 376 行缓冲虽然只需 1 次 flush，但面板是竖屏旋转 90° 使用：
  // 整屏 flush 按面板行（= 逻辑列）推进，横屏看在眼里是"从右往左"的横刷，
  // 和原来 12 行缓冲的"从上往下"观感相反。
  // 48 行 = 8 条横带，LVGL 按逻辑 y 从上到下逐带渲染/flush：
  //   - 方向回到从上往下；
  //   - 8 次而不是 12 行缓冲的 32 次，切页约 0.3~0.4s；
  //   - 首条带很快就开始更新，不再"整页渲染 0.3s 后才一次性刷"。
  // 数据刷新仍只 flush 小脏区，不受影响。
  int buf_lines = 48;
  size_t buf_bytes = (size_t)kW * buf_lines * 2;
  uint8_t* b1 = (uint8_t*)heap_caps_malloc(buf_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (b1 == nullptr) {
    buf_lines = 12;
    buf_bytes = (size_t)kW * buf_lines * 2;
    b1 = (uint8_t*)heap_caps_malloc(buf_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    printf("lvgl: 48-line draw buffer failed, fallback 12 lines\n");
  }
  if (b1 == nullptr) {
    buf_lines = 12;
    buf_bytes = (size_t)kW * buf_lines * 2;
    b1 = (uint8_t*)heap_caps_malloc(buf_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    printf("lvgl: PSRAM draw buffer failed, fallback 12 lines\n");
  }
  if (b1 == nullptr) {
    printf("lvgl: FATAL buffer alloc failed\n");
  }
  lv_display_set_flush_cb(disp, flush_cb);
  lv_display_set_buffers(disp, b1, nullptr, buf_bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  printf("lvgl: manual display 960x376, partial 1x%uB PSRAM (b1=%p, %d lines, int free=%uK)\n",
         (unsigned)buf_bytes, (void*)b1, buf_lines,
         (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  printf("lvgl: y_shift=%d (positive=up, yu/yd adjust)\n", (int)s_y_shift);
}

}  // namespace lvgl_glue