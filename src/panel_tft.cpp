// ============================================================================
//  panel_tft.cpp — 见 include/panel_tft.h
//
//  面板点亮路径逐行移植自交接包 recovered_project/src/panel_tft.cpp（已上板
//  验证：8 色带正确、无花屏）。关键坑位注释原样保留：
//    1) data_gpio_nums 顺序必须 B,G,R（LSB 在前）；
//    2) esp_lcd_panel_draw_bitmap 的 x_end/y_end 是开区间，且 color_data 必须
//       是子矩形紧密打包数据（否则图像逐行倾斜/剪切）；
//    3) RGB 起跑后再补一次 SLPOUT+DISPON，防黑屏。
// ============================================================================
#include "panel_tft.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <esp_timer.h>
#include <hal/gpio_ll.h>
#include <soc/gpio_struct.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "board_pins.h"
#include "font8x16.h"
#include "panel_st7701_init.h"

namespace {

constexpr int kPanelW = 376;  // 面板物理宽（行内像素数，竖屏取向）
constexpr int kPanelH = 960;  // 面板物理高（行数）
constexpr int kWidth = 960;   // 逻辑横屏宽
constexpr int kHeight = 376;  // 逻辑横屏高

bool g_ready = false;
uint16_t* g_canvas = nullptr;  // 逻辑 960x376 画布（绘图目标）
uint16_t* g_pfb = nullptr;     // 面板取向 376x960 画布（draw_bitmap 数据源）
uint16_t* g_stage = nullptr;   // 子矩形打包缓冲
esp_lcd_panel_handle_t g_panel = nullptr;

// ---------------------------------------------------------------------------
// 9-bit 软件 SPI（SDI=42 / SCL=2 / CS=1；每字节第 1 个时钟是 DC 位）
// ---------------------------------------------------------------------------
inline void scl_low() { digitalWrite(board::PIN_TFT_SCL, LOW); }
inline void scl_high() { digitalWrite(board::PIN_TFT_SCL, HIGH); }
inline void sdi(uint8_t level) { digitalWrite(board::PIN_TFT_SDI, level ? HIGH : LOW); }
inline void cs(uint8_t level) { digitalWrite(board::PIN_TFT_CS, level ? HIGH : LOW); }

void spi9(uint8_t dc, uint8_t value) {
  cs(0);
  sdi(dc ? 1 : 0);
  scl_low();
  scl_high();
  for (int bit = 7; bit >= 0; --bit) {
    sdi((value >> bit) & 0x01);
    scl_low();
    scl_high();
  }
  cs(1);
}

void spi9_cmd(uint8_t cmd) { spi9(0, cmd); }
void spi9_data(uint8_t data) { spi9(1, data); }

// 走完 291 字节初始化表；遇到未知 opcode 停下报错
bool send_init_table() {
  const uint8_t* t = kPanelSt7701Init;
  const unsigned n = kPanelSt7701InitLen;
  unsigned i = 0;
  while (i < n) {
    const uint8_t op = t[i];
    switch (op) {
      case 0x00: i += 1; break;                       // BEGIN_WRITE
      case 0x01:                                      // 写命令
        if (i + 1 >= n) return false;
        spi9_cmd(t[i + 1]);
        i += 2;
        break;
      case 0x06: {                                    // 写 N 字节
        if (i + 1 >= n) return false;
        const uint8_t cnt = t[i + 1];
        if (i + 2 + cnt > n) return false;
        for (uint8_t k = 0; k < cnt; ++k) spi9_data(t[i + 2 + k]);
        i += 2 + cnt;
        break;
      }
      case 0x07:                                      // 命令 + 1 字节
        if (i + 2 >= n) return false;
        spi9_cmd(t[i + 1]);
        spi9_data(t[i + 2]);
        i += 3;
        break;
      case 0x08:                                      // 命令 + 2 字节
        if (i + 3 >= n) return false;
        spi9_cmd(t[i + 1]);
        spi9_data(t[i + 2]);
        spi9_data(t[i + 3]);
        i += 4;
        break;
      case 0x0B: i += 1; break;                       // END_WRITE
      case 0x0C: {                                    // 延时 u16 ms
        if (i + 2 >= n) return false;
        delay((uint16_t)(t[i + 1] | ((uint16_t)t[i + 2] << 8)));
        i += 3;
        break;
      }
      default:
        Serial.printf("panel: unknown opcode 0x%02X at table[%u]\n", op, i);
        return false;
    }
  }
  return true;
}

}  // namespace

// ---------------------------------------------------------------------------
//  扫描同步（消撕裂）— 内部部分
//  面板时序：15MHz；每行 376+20+2+20=418 clocks = 27.867us；
//  每帧 960+20+2+20=1002 行 = 27.922ms（35.81Hz）；VSYNC 空闲高、FALLING =
//  帧起点，其后 22 行（613us）起有效第 0 行。逻辑列 x -> 面板行 959-x
//  （逻辑左边缘每帧最后扫描）。
//
//  wait_scan_clear 必须紧贴 esp_lcd_panel_draw_bitmap 调用（中间不能隔着
//  旋转/打包等前置工作——v5 的残余撕裂就是门禁放太早、前置工作吃掉裕量）：
//  前裕量 90 行 ≈ 2.5ms，覆盖拷贝本身在 PSRAM 争用下的抖动；后裕量 12 行。
// ---------------------------------------------------------------------------
namespace {
volatile uint32_t g_vsync_us = 0;    // 最近一次 VSYNC 下降沿（esp_timer us）
volatile uint32_t g_vsync_cnt = 0;
bool g_vsync_ok = false;
constexpr float kLineUs = 27.867f;   // 418 / 15MHz
constexpr float kFrameActiveOffsetUs = 22.0f * kLineUs;  // 脉冲2行+后沿20行

void IRAM_ATTR vsync_isr() {
  g_vsync_us = (uint32_t)esp_timer_get_time();
  ++g_vsync_cnt;
}

void wait_scan_clear(int row_lo, int row_hi, uint32_t timeout_ms) {
  if (!g_vsync_ok) return;
  const int64_t t_end = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
  for (;;) {
    const int64_t now = esp_timer_get_time();
    const uint32_t tv = g_vsync_us;             // 32 位对齐读，原子
    const int64_t dt = now - (int64_t)tv;
    if (dt < 0 || dt > 60000) return;           // 脉冲过期/停扫：放行兜底
    const int line = (int)(((float)dt - kFrameActiveOffsetUs) / kLineUs);
    if ((line < row_lo - 90) || (line > row_hi + 12)) return;
    if (now > t_end) return;                    // 超时放行（退化为可能撕裂）
    delayMicroseconds(100);
  }
}
}  // namespace

// ---------------------------------------------------------------------------
bool panel_begin() {
  Serial.println("panel: begin (ST7701SN + RGB)");

  // 1) 三线 SPI 引脚
  pinMode(board::PIN_TFT_CS, OUTPUT);
  digitalWrite(board::PIN_TFT_CS, HIGH);
  pinMode(board::PIN_TFT_SCL, OUTPUT);
  digitalWrite(board::PIN_TFT_SCL, LOW);
  pinMode(board::PIN_TFT_SDI, OUTPUT);
  digitalWrite(board::PIN_TFT_SDI, LOW);

  // 2) 软件复位（本板无 GPIO 复位脚，与 ESP_EN 同源）
  spi9_cmd(0x01);
  delay(120);
  Serial.println("panel: SWRESET sent");

  // 3) 291 字节初始化表
  if (!send_init_table()) {
    Serial.println("panel: init table aborted");
    return false;
  }
  Serial.println("panel: init table sent (291 B)");

  // 4) RGB 并行接口
  esp_lcd_rgb_panel_config_t cfg = {};
  cfg.clk_src = LCD_CLK_SRC_PLL160M;
  cfg.timings.pclk_hz = board::TFT_PCLK_HZ;          // 15 MHz
  cfg.timings.h_res = kPanelW;                       // 376
  cfg.timings.v_res = kPanelH;                       // 960
  cfg.timings.hsync_pulse_width = board::TFT_HSYNC_PULSE;
  cfg.timings.hsync_back_porch = board::TFT_HSYNC_BACK;
  cfg.timings.hsync_front_porch = board::TFT_HSYNC_FRONT;
  cfg.timings.vsync_pulse_width = board::TFT_VSYNC_PULSE;
  cfg.timings.vsync_back_porch = board::TFT_VSYNC_BACK;
  cfg.timings.vsync_front_porch = board::TFT_VSYNC_FRONT;
  cfg.timings.flags.hsync_idle_low = 0;
  cfg.timings.flags.vsync_idle_low = 0;
  cfg.timings.flags.de_idle_high = 0;
  cfg.timings.flags.pclk_active_neg = 0;
  cfg.timings.flags.pclk_idle_high = 0;

  cfg.data_width = 16;
  cfg.sram_trans_align = 8;
  cfg.psram_trans_align = 64;
  cfg.hsync_gpio_num = board::PIN_TFT_HSYNC;         // 8
  cfg.vsync_gpio_num = board::PIN_TFT_VSYNC;         // 18
  cfg.de_gpio_num = board::PIN_TFT_DE;               // 20
  cfg.pclk_gpio_num = board::PIN_TFT_PCLK;           // 19

  // 顺序必须 B0..B4, G0..G5, R0..R4（RGB565 低 5 位是蓝；交接包实测按 R,G,B 填会花屏）
  cfg.data_gpio_nums[0] = board::PIN_TFT_B0;
  cfg.data_gpio_nums[1] = board::PIN_TFT_B1;
  cfg.data_gpio_nums[2] = board::PIN_TFT_B2;
  cfg.data_gpio_nums[3] = board::PIN_TFT_B3;
  cfg.data_gpio_nums[4] = board::PIN_TFT_B4;
  cfg.data_gpio_nums[5] = board::PIN_TFT_G0;
  cfg.data_gpio_nums[6] = board::PIN_TFT_G1;
  cfg.data_gpio_nums[7] = board::PIN_TFT_G2;
  cfg.data_gpio_nums[8] = board::PIN_TFT_G3;
  cfg.data_gpio_nums[9] = board::PIN_TFT_G4;
  cfg.data_gpio_nums[10] = board::PIN_TFT_G5;
  cfg.data_gpio_nums[11] = board::PIN_TFT_R0;
  cfg.data_gpio_nums[12] = board::PIN_TFT_R1;
  cfg.data_gpio_nums[13] = board::PIN_TFT_R2;
  cfg.data_gpio_nums[14] = board::PIN_TFT_R3;
  cfg.data_gpio_nums[15] = board::PIN_TFT_R4;

  cfg.disp_gpio_num = -1;
  cfg.flags.disp_active_low = 1;
  cfg.flags.fb_in_psram = 1;

  esp_err_t err = esp_lcd_new_rgb_panel(&cfg, &g_panel);
  if (err != ESP_OK) {
    Serial.printf("panel: esp_lcd_new_rgb_panel failed (0x%X)\n", (unsigned)err);
    g_panel = nullptr;
    return false;
  }
  Serial.println("panel: rgb panel created");

  err = esp_lcd_panel_reset(g_panel);
  if (err != ESP_OK) Serial.printf("panel: reset rc=0x%X\n", (unsigned)err);
  err = esp_lcd_panel_init(g_panel);
  if (err != ESP_OK) {
    Serial.printf("panel: panel_init failed (0x%X)\n", (unsigned)err);
    return false;
  }

  // 5) 像素时钟已跑，补一次 SLPOUT + DISPON（防"无时钟收 DISPON"黑屏）
  delay(50);
  spi9_cmd(0x11);
  delay(120);
  spi9_cmd(0x29);
  Serial.println("panel: DISPON re-sent after RGB start");

  // 6) 画布：逻辑画布 + 面板取向画布 + 局部打包缓冲（共 ~2.2MB PSRAM）
  const size_t bytes = (size_t)kPanelW * kPanelH * 2;
  g_canvas = (uint16_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  g_pfb = (uint16_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (g_canvas == nullptr || g_pfb == nullptr) {
    Serial.println("panel: canvas alloc failed (PSRAM)");
    return false;
  }
  memset(g_canvas, 0, bytes);
  memset(g_pfb, 0, bytes);
  g_ready = true;
  Serial.printf("panel: canvas %uB + pfb %uB @PSRAM ok\n",
                (unsigned)bytes, (unsigned)bytes);
  return true;
}

bool panel_ready() { return g_ready; }

// ---------------------------------------------------------------------------
//  刷新
// ---------------------------------------------------------------------------
void panel_blit_area(int x1, int y1, int x2, int y2) {
  if (!g_ready) return;
  if (x1 < 0) x1 = 0;
  if (y1 < 0) y1 = 0;
  if (x2 > kWidth - 1) x2 = kWidth - 1;
  if (y2 > kHeight - 1) y2 = kHeight - 1;
  if (x1 > x2 || y1 > y2) return;

  // 旋转拷贝：canvas[y*960+x] -> pfb[(959-x)*376 + y]
  for (int x = x1; x <= x2; ++x) {
    const uint16_t* src = g_canvas + x;
    uint16_t* dst = g_pfb + (size_t)(kPanelH - 1 - x) * kPanelW;
    for (int y = y1; y <= y2; ++y) dst[y] = src[(size_t)y * kWidth];
  }
  // 逻辑矩形 -> 面板矩形：列=y，行=959-x
  const int px0 = y1, px1 = y2;
  const int py0 = kPanelH - 1 - x2, py1 = kPanelH - 1 - x1;

  if (px0 == 0 && py0 == 0 && px1 >= kPanelW - 1 && py1 >= kPanelH - 1) {
    // 整幅分带推屏：每带各自走安全窗、跟在扫描后面写。
    // v6 曾把 722KB 连续拷贝集中到帧起点，与面板 DMA 撞带宽 -> 右侧花屏横条
    // （交接包警告过的 PSRAM 带宽打满）。
    if (!g_stage) {
      g_stage = (uint16_t*)heap_caps_malloc((size_t)kPanelW * kPanelH * 2,
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (g_stage) {
      constexpr int kBandRows = 60;  // 扫描过带尾再写该带（下一帧生效）
      for (int r0 = 0; r0 < kPanelH; r0 += kBandRows) {
        const int r1 = (r0 + kBandRows < kPanelH) ? (r0 + kBandRows) : (kPanelH - 1);
        const size_t rows = (size_t)(r1 - r0 + 1);
        memcpy(g_stage, g_pfb + (size_t)r0 * kPanelW, rows * kPanelW * 2);
        wait_scan_clear(r0, r1, 35);
        esp_lcd_panel_draw_bitmap(g_panel, 0, r0, kPanelW, r1 + 1, g_stage);
      }
      return;
    }
    wait_scan_clear(0, kPanelH - 1, 35);  // stage 分配失败的兜底
    esp_lcd_panel_draw_bitmap(g_panel, 0, 0, kPanelW, kPanelH, g_pfb);
    return;
  }
  if (!g_stage) {  // 按需分配
    g_stage = (uint16_t*)heap_caps_malloc((size_t)kPanelW * kPanelH * 2,
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_stage) {  // 兜底：整幅推（慢但正确）
      wait_scan_clear(0, kPanelH - 1, 35);
      esp_lcd_panel_draw_bitmap(g_panel, 0, 0, kPanelW, kPanelH, g_pfb);
      return;
    }
  }
  // 驱动按 (x_end-x_start) 逐行步进且 x_end/y_end 为开区间：
  // color_data 必须是子矩形紧密打包，且传 (px1+1, py1+1)
  const size_t wpx = (size_t)(px1 - px0 + 1);
  for (int r = py0; r <= py1; ++r) {
    memcpy(g_stage + (size_t)(r - py0) * wpx,
           g_pfb + (size_t)r * kPanelW + px0, wpx * 2);
  }
  // 门禁紧贴竞速拷贝（前面只隔打包，无长前置工作）
  wait_scan_clear(py0, py1, 35);
  esp_lcd_panel_draw_bitmap(g_panel, px0, py0, px1 + 1, py1 + 1, g_stage);
}

void panel_blit_full() { panel_blit_area(0, 0, kWidth - 1, kHeight - 1); }

// ---------------------------------------------------------------------------
//  扫描同步 — 公共接口（内部实现见文件上方）
// ---------------------------------------------------------------------------
bool panel_vsync_enable() {
  // 只置 IO_MUX 的输入使能位（gpio_ll_input_enable），绝不碰输出通路——
  // 之前用 gpio_set_direction(INPUT_OUTPUT) 会把输出重新接回 GPIO 寄存器，
  // 实测把 VSYNC 压成恒低（v4 诊断 level=0..0）。
  gpio_ll_input_enable(&GPIO, (gpio_num_t)board::PIN_TFT_VSYNC);

  // 先轮询确认引脚上真有脉冲（35.8Hz -> 200ms 约 7 个周期、14 次电平变化）
  uint32_t changes = 0;
  int last = -1, lo = 1, hi = 0;
  const uint32_t tp = millis();
  while (millis() - tp < 200) {
    const int v = digitalRead(board::PIN_TFT_VSYNC);
    if (last < 0) last = v;
    else if (v != last) { ++changes; last = v; }
    if (v < lo) lo = v;
    if (v > hi) hi = v;
  }
  if (changes < 4) {
    Serial.printf("vsync: no edges on pin (%u changes/200ms, level %d..%d)"
                  " - tear guard off\n", (unsigned)changes, lo, hi);
    g_vsync_ok = false;
    return false;
  }

  // 有脉冲：挂中断（空闲高 -> 下降沿 = 帧起点），再验证
  attachInterrupt(digitalPinToInterrupt(board::PIN_TFT_VSYNC), vsync_isr, FALLING);
  const uint32_t c0 = g_vsync_cnt;
  const uint32_t t0 = millis();
  while (millis() - t0 < 120) delay(2);
  const uint32_t pulses = g_vsync_cnt - c0;
  if (pulses >= 3) {
    g_vsync_ok = true;
    Serial.printf("vsync: locked (%u isr pulses/120ms, pin edges %u/200ms)\n",
                  (unsigned)pulses, (unsigned)changes);
    return true;
  }
  detachInterrupt(digitalPinToInterrupt(board::PIN_TFT_VSYNC));
  Serial.printf("vsync: pin toggles (%u/200ms) but isr silent (%u/120ms)\n",
                (unsigned)changes, (unsigned)pulses);
  g_vsync_ok = false;
  return false;
}

bool panel_vsync_ok() { return g_vsync_ok; }

// ---------------------------------------------------------------------------
//  背光
// ---------------------------------------------------------------------------
void bl_init() {
  ledcSetup(board::LEDC_CH_TFT_BL, board::LEDC_BL_FREQ, board::LEDC_BL_BITS);
  ledcAttachPin(board::PIN_TFT_BL, board::LEDC_CH_TFT_BL);
  ledcWrite(board::LEDC_CH_TFT_BL, 0);
}
void bl_set(uint8_t duty) { ledcWrite(board::LEDC_CH_TFT_BL, duty); }
uint8_t bl_get() {
  return (uint8_t)ledcRead(board::LEDC_CH_TFT_BL);
}

// ---------------------------------------------------------------------------
//  画布绘图
// ---------------------------------------------------------------------------
uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

void gfx_clear(uint16_t c) { gfx_fill_rect(0, 0, kWidth, kHeight, c); }

void gfx_pixel(int x, int y, uint16_t c) {
  if (x < 0 || y < 0 || x >= kWidth || y >= kHeight) return;
  g_canvas[(size_t)y * kWidth + x] = c;
}

void gfx_fill_rect(int x, int y, int w, int h, uint16_t c) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > kWidth) w = kWidth - x;
  if (y + h > kHeight) h = kHeight - y;
  if (w <= 0 || h <= 0) return;
  for (int row = 0; row < h; ++row) {
    uint16_t* p = g_canvas + (size_t)(y + row) * kWidth + x;
    for (int col = 0; col < w; ++col) p[col] = c;
  }
}

void gfx_hline(int x, int y, int w, uint16_t c) { gfx_fill_rect(x, y, w, 1, c); }
void gfx_vline(int x, int y, int h, uint16_t c) { gfx_fill_rect(x, y, 1, h, c); }

void gfx_rect(int x, int y, int w, int h, uint16_t c) {
  if (w <= 0 || h <= 0) return;
  gfx_hline(x, y, w, c);
  gfx_hline(x, y + h - 1, w, c);
  gfx_vline(x, y, h, c);
  gfx_vline(x + w - 1, y, h, c);
}

void gfx_text(int x, int y, int scale, uint16_t c, const char* s) {
  if (scale <= 0) return;
  int cx = x;
  for (const char* p = s; *p != '\0'; ++p) {
    const uint8_t ch = (uint8_t)*p;
    if (ch < 0x20 || ch > 0x7E) {  // 非ASCII画成实心块
      gfx_fill_rect(cx, y, 8 * scale, 16 * scale, c);
      cx += 8 * scale;
      continue;
    }
    const uint8_t* glyph = kFont8x16[ch - 0x20];
    for (int gy = 0; gy < 16; ++gy) {
      const uint8_t bits = glyph[gy];
      if (!bits) continue;
      for (int gx = 0; gx < 8; ++gx) {
        if (bits & (0x80 >> gx)) {
          gfx_fill_rect(cx + gx * scale, y + gy * scale, scale, scale, c);
        }
      }
    }
    cx += 8 * scale;
  }
}

void gfx_textf(int x, int y, int scale, uint16_t c, const char* fmt, ...) {
  char buf[128];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  gfx_text(x, y, scale, c, buf);
}
