// ============================================================================
//  panel_lcd.cpp — 见 panel_lcd.h（原生 ESP-IDF v6 移植）
//
//  面板点亮参数逐项继承 PlatformIO 版（交接包逆向验证）：
//    9-bit SWSPI 初始化表 / RGB 时序 / 数据线 B,G,R 顺序 / SLPOUT+DISPON 补发。
//  面板帧时序：15MHz / (418*1002) = 35.81Hz；行 27.867us；
//  vsync 事件后 22 行（613us）起有效第 0 行；逻辑列 x -> 面板行 959-x。
// ============================================================================
#include "panel_lcd.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "board_pins.h"
#include "font8x16.h"
#include "panel_st7701_init.h"

namespace {

constexpr int kPanelW = 376;  // 面板物理宽（行内像素，竖屏取向）
constexpr int kPanelH = 960;  // 面板物理高（行数）
constexpr int kWidth = 960;   // 逻辑横屏宽
constexpr int kHeight = 376;  // 逻辑横屏高

bool g_ready = false;
esp_lcd_panel_handle_t g_panel = nullptr;
uint16_t* g_fb = nullptr;  // esp_lcd 内部帧缓冲（PSRAM），直接写

// ---------------- 扫描时序（参数化：改这里即可换刷新率）----------------
// 实测台账（2026-10-24，故障现象：整画面抖动/内容垂直叠影）：
//   15MHz   + 原消隐 20/2/20 -> 35.8Hz  稳定（原厂值）
//   17.78MHz(160M/9) + H:8/2/8 V:19/2/19 -> 45.1Hz  当前试验（15~20 灰区）
//   20MHz   + 原消隐         -> 47.7Hz  故障
//   24MHz   + 紧消隐         -> 60.00Hz 故障（引脚降驱动 10mA 无效）
//   26.67MHz+ 原消隐         -> 63.7Hz  故障
//   PSRAM 带宽理论已排除；PSRAM@120M 被 IDF v6.1 编译 bug 挡住。
// 台账更新：17.78MHz 两种消隐均为周期性水平撕裂（行内像素采样错位，
// PCLK 边际不足，换消隐救不了）——灰区也不行，>15MHz 即不稳。
// 当前定稿：LVGL 渲染缓冲放回 PSRAM（给 WiFi/lwip 让内部 RAM）+ 降点时钟到 29.4Hz
// 缓解带宽对撞（用户方案）。消隐保持原厂（教训：动 H/V 消隐分别引发偏移/vsync 异常）。
// PCLK 160M/13 = 12.31MHz，12.31e6/(418*1002) = 29.41Hz。信号余量更大（越低越稳）。
// V64：按用户要求试 25fps（160MHz/15 = 10.6667MHz）。
// 帧率 = 10.6667e6/(418*1002) = 25.47Hz；比 29.4Hz 更低边沿/更慢，给 RF/DMA 更多余量。
// 如果观感太慢或有新问题，改回 12307692（29.4Hz）。
constexpr uint32_t kPclkHz = 10666667;  // 160MHz/15 -> 25.47Hz
// V73 试过 HBP 20->19，顶线无变化 -> 不是 HBP 差 1 像素，已还原。
constexpr int kHsyncF = 20, kHsyncP = 2, kHsyncB = 20;       // 行总计 418（原厂）
constexpr int kVsyncF = 20, kVsyncP = 2, kVsyncB = 20;       // 原厂
constexpr int kHTotal = 376 + kHsyncF + kHsyncP + kHsyncB;  // 418
constexpr int kVTotal = 960 + kVsyncF + kVsyncP + kVsyncB;  // 1002 -> 29.41Hz
constexpr float kLineUs = (float)kHTotal * 1.0e6f / (float)kPclkHz;
constexpr float kFrameActiveOffsetUs = (float)(kVsyncP + kVsyncB) * kLineUs;

// Bounce 行数：0=关闭（回退直读 PSRAM）。
// V75：8 -> 32，对齐同款设备的 SCR_W*32。
// 32 行 = 24,064 B/块，两块共 48KB 内部 RAM；25.47Hz 下一块能顶
// 32*39.2us = 1.25ms 补货窗口，EOF 中断只有 30 次/帧。
// 代价：LVGL 12 行绘制缓冲（23KB）必须让出内部 RAM，改放 PSRAM（见 lvgl_glue.cpp）。
// 721920 % 24064 = 30，满足驱动整除校验。
constexpr int kBounceRows = 32;

// ---------------- vsync（官方回调）----------------
volatile uint32_t g_vsync_us = 0;
volatile uint32_t g_vsync_cnt = 0;
bool g_vsync_ok = false;

bool IRAM_ATTR on_vsync_cb(esp_lcd_panel_handle_t,
                           const esp_lcd_rgb_panel_event_data_t*, void*) {
  g_vsync_us = (uint32_t)esp_timer_get_time();
  g_vsync_cnt = g_vsync_cnt + 1;  // C++26 禁用 volatile 的 ++ 运算
  return false;
}

// 等扫描行离开 [row_lo,row_hi]：前裕量 90 行（~2.5ms 写入时间），
// 后裕量 12 行；超时放行。必须紧贴要写 fb 的代码。
// 注意：等待必须用 µs 级忙等——vTaskDelay(1) 的毫秒粒度会让行估算带 ±30 行
// 误差（1ms≈30 行），大幅重绘时门禁失守写入撞扫描 → 行撕裂（页2 全屏重绘实测）。
void wait_scan_clear(int row_lo, int row_hi, uint32_t timeout_ms) {
  if (!g_vsync_ok) return;
  const int64_t t_end = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
  for (;;) {
    const int64_t now = esp_timer_get_time();
    const uint32_t tv = g_vsync_us;
    const int64_t dt = now - (int64_t)tv;
    if (dt < 0 || dt > 60000) return;
    const int line = (int)(((float)dt - kFrameActiveOffsetUs) / kLineUs);
    if ((line < row_lo - 90) || (line > row_hi + 12)) return;
    if (now > t_end) return;
    esp_rom_delay_us(300);
  }
}

// ---------------- 9-bit 软件 SPI（SDI=42 / SCL=2 / CS=1）----------------
inline void scl_low() { gpio_set_level((gpio_num_t)board::PIN_TFT_SCL, 0); }
inline void scl_high() { gpio_set_level((gpio_num_t)board::PIN_TFT_SCL, 1); }
inline void sdi(uint8_t v) { gpio_set_level((gpio_num_t)board::PIN_TFT_SDI, v ? 1 : 0); }
inline void cs(uint8_t v) { gpio_set_level((gpio_num_t)board::PIN_TFT_CS, v ? 1 : 0); }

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

bool send_init_table() {
  const uint8_t* t = kPanelSt7701Init;
  const unsigned n = kPanelSt7701InitLen;
  unsigned i = 0;
  while (i < n) {
    const uint8_t op = t[i];
    switch (op) {
      case 0x00: i += 1; break;
      case 0x01:
        if (i + 1 >= n) return false;
        spi9_cmd(t[i + 1]);
        i += 2;
        break;
      case 0x06: {
        if (i + 1 >= n) return false;
        const uint8_t cnt = t[i + 1];
        if (i + 2 + cnt > n) return false;
        for (uint8_t k = 0; k < cnt; ++k) spi9_data(t[i + 2 + k]);
        i += 2 + cnt;
        break;
      }
      case 0x07:
        if (i + 2 >= n) return false;
        spi9_cmd(t[i + 1]);
        spi9_data(t[i + 2]);
        i += 3;
        break;
      case 0x08:
        if (i + 3 >= n) return false;
        spi9_cmd(t[i + 1]);
        spi9_data(t[i + 2]);
        spi9_data(t[i + 3]);
        i += 4;
        break;
      case 0x0B: i += 1; break;
      case 0x0C: {
        if (i + 2 >= n) return false;
        vTaskDelay(pdMS_TO_TICKS((uint16_t)(t[i + 1] | ((uint16_t)t[i + 2] << 8))));
        i += 3;
        break;
      }
      default:
        printf("panel: unknown opcode 0x%02X at table[%u]\n", op, i);
        return false;
    }
  }
  return true;
}

// LEDC 背光
uint8_t g_bl_duty = 0;

}  // namespace

// ---------------------------------------------------------------------------
bool panel_begin() {
  printf("panel: begin (ST7701SN + RGB, native IDF)\n");

  // 1) 三线 SPI 引脚
  const int spi_pins[3] = {board::PIN_TFT_CS, board::PIN_TFT_SCL, board::PIN_TFT_SDI};
  for (int p : spi_pins) {
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << p;
    io.mode = GPIO_MODE_OUTPUT;
    io.pull_up_en = GPIO_PULLUP_DISABLE;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&io);
  }
  gpio_set_level((gpio_num_t)board::PIN_TFT_CS, 1);
  gpio_set_level((gpio_num_t)board::PIN_TFT_SCL, 0);
  gpio_set_level((gpio_num_t)board::PIN_TFT_SDI, 0);

  // 2) 软件复位（本板无 GPIO 复位脚，与 EN 同源）
  spi9_cmd(0x01);
  vTaskDelay(pdMS_TO_TICKS(120));
  printf("panel: SWRESET sent\n");

  // 3) 291 字节初始化表
  if (!send_init_table()) {
    printf("panel: init table aborted\n");
    return false;
  }
  printf("panel: init table sent (291 B)\n");

  // 4) RGB 并行接口
  esp_lcd_rgb_panel_config_t cfg = {};
  cfg.clk_src = LCD_CLK_SRC_PLL160M;  // 160M/8 = 20MHz 整数分频
  cfg.timings.pclk_hz = kPclkHz;
  cfg.timings.h_res = kPanelW;
  cfg.timings.v_res = kPanelH;
  cfg.timings.hsync_pulse_width = kHsyncP;
  cfg.timings.hsync_back_porch = kHsyncB;
  cfg.timings.hsync_front_porch = kHsyncF;
  cfg.timings.vsync_pulse_width = kVsyncP;
  cfg.timings.vsync_back_porch = kVsyncB;
  cfg.timings.vsync_front_porch = kVsyncF;
  cfg.timings.flags.hsync_idle_low = 0;
  cfg.timings.flags.vsync_idle_low = 0;
  cfg.timings.flags.de_idle_high = 0;
  cfg.timings.flags.pclk_active_neg = 0;
  cfg.timings.flags.pclk_idle_high = 0;
  cfg.data_width = 16;  // v6 已移除 sram/psram_trans_align 字段
  // V74：同款设备实测参数。GDMA 64 字节突发 = PSRAM cacheline 整拍，
  // 减少行首取数等待/半拍错位（默认 0 由驱动自选，通常 16）。
  cfg.dma_burst_size = 64;
  cfg.hsync_gpio_num = (gpio_num_t)board::PIN_TFT_HSYNC;
  cfg.vsync_gpio_num = (gpio_num_t)board::PIN_TFT_VSYNC;
  cfg.de_gpio_num = (gpio_num_t)board::PIN_TFT_DE;
  cfg.pclk_gpio_num = (gpio_num_t)board::PIN_TFT_PCLK;
  // 顺序必须 B0..B4, G0..G5, R0..R4（RGB565 低 5 位是蓝）
  cfg.data_gpio_nums[0] = (gpio_num_t)board::PIN_TFT_B0;
  cfg.data_gpio_nums[1] = (gpio_num_t)board::PIN_TFT_B1;
  cfg.data_gpio_nums[2] = (gpio_num_t)board::PIN_TFT_B2;
  cfg.data_gpio_nums[3] = (gpio_num_t)board::PIN_TFT_B3;
  cfg.data_gpio_nums[4] = (gpio_num_t)board::PIN_TFT_B4;
  cfg.data_gpio_nums[5] = (gpio_num_t)board::PIN_TFT_G0;
  cfg.data_gpio_nums[6] = (gpio_num_t)board::PIN_TFT_G1;
  cfg.data_gpio_nums[7] = (gpio_num_t)board::PIN_TFT_G2;
  cfg.data_gpio_nums[8] = (gpio_num_t)board::PIN_TFT_G3;
  cfg.data_gpio_nums[9] = (gpio_num_t)board::PIN_TFT_G4;
  cfg.data_gpio_nums[10] = (gpio_num_t)board::PIN_TFT_G5;
  cfg.data_gpio_nums[11] = (gpio_num_t)board::PIN_TFT_R0;
  cfg.data_gpio_nums[12] = (gpio_num_t)board::PIN_TFT_R1;
  cfg.data_gpio_nums[13] = (gpio_num_t)board::PIN_TFT_R2;
  cfg.data_gpio_nums[14] = (gpio_num_t)board::PIN_TFT_R3;
  cfg.data_gpio_nums[15] = (gpio_num_t)board::PIN_TFT_R4;
  cfg.disp_gpio_num = (gpio_num_t)-1;
  cfg.flags.disp_active_low = 1;
  cfg.flags.fb_in_psram = 1;
  cfg.num_fbs = 1;  // 单帧缓冲：避免双 fb 链接切换的上下位移（V40 实测）
  // ---- Bounce buffer（参照 1211lala/esp-rgb-panel-480x480，2026-11-02）----
  // 该参考工程的实际量产配置就是：单帧缓冲 + bounce_buffer_size_px=10 行 +
  // VSYNC 同步写 + SPIRAM_FETCH_INSTRUCTIONS/RODATA + 120M/240M。
  // 原理：DMA 改读内部 RAM 的双 bounce 块，GDMA EOF 中断里再从 PSRAM 补货。
  // WiFi / HTTPS(TLS) / LVGL 一次性读背景图造成的 PSRAM 延迟毛刺，只会让
  // 补货晚几十~几百 us，由另一块 bounce 顶着，不再直接饿死 LCD FIFO；
  // 从根上消除"GDMA 跳段重同步 → 整幅上下折叠/永久偏移"（V33 已实测病灶）。
  // 本板内部 RAM 紧（LVGL 12 行缓冲占 23KB），故取 5 行而不是参考板的 10 行：
  // 5*376*2 = 3760 B/块，两块共 7.5KB；25.47Hz 下一块能顶 5*39.2us = 196us
  // 的补货窗口，而单次 flush 的最大突发只有 60 列*12 行*2B ≈ 1.4KB（~35us），
  // 余量足够。fb_size 721920 % 3760 = 0，满足驱动的整除校验。
  cfg.bounce_buffer_size_px = kBounceRows * kPanelW;

  esp_err_t err = esp_lcd_new_rgb_panel(&cfg, &g_panel);
  if (err != ESP_OK) {
    printf("panel: esp_lcd_new_rgb_panel failed (0x%X)\n", (unsigned)err);
    g_panel = nullptr;
    return false;
  }
  printf("panel: rgb panel created (single fb, bounce %u px = %d rows, int free=%uK)\n",
         (unsigned)cfg.bounce_buffer_size_px, kBounceRows,
         (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));

  // 官方 vsync 回调（替代 GPIO 读回方案）
  esp_lcd_rgb_panel_event_callbacks_t cbs = {};
  cbs.on_vsync = on_vsync_cb;
  esp_lcd_rgb_panel_register_event_callbacks(g_panel, &cbs, nullptr);

  err = esp_lcd_panel_reset(g_panel);
  if (err != ESP_OK) printf("panel: reset rc=0x%X\n", (unsigned)err);
  err = esp_lcd_panel_init(g_panel);
  if (err != ESP_OK) {
    printf("panel: panel_init failed (0x%X)\n", (unsigned)err);
    return false;
  }

  // 5) 补一次 SLPOUT + DISPON（防"无时钟收 DISPON"黑屏）
  vTaskDelay(pdMS_TO_TICKS(50));
  spi9_cmd(0x11);
  vTaskDelay(pdMS_TO_TICKS(120));
  spi9_cmd(0x29);
  printf("panel: DISPON re-sent after RGB start\n");

  // 6) 取帧缓冲指针：此后所有绘图直接写这里，零拷贝（v6 变参输出形式）
  void* fb = nullptr;
  if (esp_lcd_rgb_panel_get_frame_buffer(g_panel, 1, &fb) != ESP_OK ||
      fb == nullptr) {
    printf("panel: get_frame_buffer failed\n");
    return false;
  }
  g_fb = (uint16_t*)fb;
  memset(g_fb, 0, (size_t)kPanelW * kPanelH * 2);
  g_ready = true;
  printf("panel: fb @%p (direct draw)\n", g_fb);

  // 7) 等 vsync 事件确认（150ms 内应到 ~5 个）
  const uint32_t c0 = g_vsync_cnt;
  const int64_t t0 = esp_timer_get_time();
  while (esp_timer_get_time() - t0 < 150000) vTaskDelay(pdMS_TO_TICKS(10));
  const uint32_t pulses = g_vsync_cnt - c0;
  g_vsync_ok = pulses >= 3;
  printf("vsync: %s (%u pulses/150ms)\n",
         g_vsync_ok ? "locked" : "NOT detected", (unsigned)pulses);
  return true;
}

bool panel_ready() { return g_ready; }
esp_lcd_panel_handle_t panel_raw_handle() { return g_panel; }
const uint16_t* panel_fb_ptr() { return g_fb; }
bool panel_vsync_ok() { return g_vsync_ok; }

uint32_t panel_frame_us() {
  return (uint32_t)((uint64_t)kHTotal * kVTotal * 1000000ULL / kPclkHz);
}

// 等下一个 VSYNC 帧起点（整屏 flush 前调用，让 16 条行带按扫描顺序
// 从顶部到底部均匀推进，避免中途起写时"前一半立即刷、后一半等扫描"的卡顿）。
void panel_wait_frame_start(uint32_t timeout_ms) {
  if (!g_vsync_ok) return;
  const uint32_t c0 = g_vsync_cnt;
  const int64_t end = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
  while (g_vsync_cnt == c0 && esp_timer_get_time() < end) {
    esp_rom_delay_us(100);
  }
}

void panel_wait_scan_clear(int x1, int x2, uint32_t timeout_ms) {
  if (!g_vsync_ok) return;
  const int row_lo = kPanelH - 1 - x2;
  const int row_hi = kPanelH - 1 - x1;
  wait_scan_clear(row_lo, row_hi, timeout_ms);
}

namespace {
// 把面板行带 [row_lo,row_hi] 的 CPU 写入回写到 PSRAM（DMA 才能看到）
void fb_sync_rows(int row_lo, int row_hi) {
  if (!g_fb) return;
  const size_t off = (size_t)row_lo * kPanelW * 2;
  const size_t len = (size_t)(row_hi - row_lo + 1) * kPanelW * 2;
  esp_cache_msync((uint8_t*)g_fb + off, len,
                  ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
}
}  // namespace

void panel_fb_sync_all() { fb_sync_rows(0, kPanelH - 1); }

void panel_fb_sync_logical(int x1, int x2) {
  fb_sync_rows(kPanelH - 1 - x2, kPanelH - 1 - x1);
}

// 驱动只置 need_restart，真正复位 GDMA/LCD FIFO 在下一个 VSYNC 中断里做。
// 不要每帧调用（每 VBlank 强制重启实测会上下抖）。
void panel_mark() {
  if (!g_ready) return;
  gfx_fill_rect(470, 0, 30, 30, 0xF81F);  // 品红
  panel_fb_sync_all();
  printf("panel: MARK logical (470,0) 30x30 magenta\n");
}

void panel_restart() {
  if (g_panel == nullptr) return;
  const esp_err_t err = esp_lcd_rgb_panel_restart(g_panel);
  printf("panel: restart requested (rc=0x%X)\n", (unsigned)err);
}

void panel_reinit() {
  if (g_panel == nullptr) return;
  printf("panel: reinit (SWRESET + init table)\n");
  spi9_cmd(0x01);  // SWRESET
  vTaskDelay(pdMS_TO_TICKS(120));
  send_init_table();  // 表尾自带 SLPOUT + 120ms + DISPON
  vTaskDelay(pdMS_TO_TICKS(50));
  spi9_cmd(0x11);  // 再补一次，防"无时钟收 DISPON"黑屏
  vTaskDelay(pdMS_TO_TICKS(120));
  spi9_cmd(0x29);
  printf("panel: reinit done\n");
}

void panel_fill_banded(uint16_t color) {
  if (!g_ready) return;
  // 分带跟在扫描后面写：瞬时带宽低，不会与面板 DMA 对撞；
  // 每带写完立即回写缓存（安全窗内完成）
  constexpr int kBandRows = 60;
  for (int r0 = 0; r0 < kPanelH; r0 += kBandRows) {
    const int r1 = (r0 + kBandRows < kPanelH) ? (r0 + kBandRows) : (kPanelH - 1);
    wait_scan_clear(r0, r1, 35);
    for (int r = r0; r <= r1; ++r) {
      uint16_t* row = g_fb + (size_t)r * kPanelW;
      for (int c = 0; c < kPanelW; ++c) row[c] = color;
    }
    fb_sync_rows(r0, r1);
  }
}

// ---------------------------------------------------------------------------
//  背光（LEDC）
// ---------------------------------------------------------------------------
void bl_init() {
  ledc_timer_config_t t = {};
  t.speed_mode = LEDC_LOW_SPEED_MODE;
  t.timer_num = LEDC_TIMER_0;
  t.duty_resolution = LEDC_TIMER_8_BIT;
  t.freq_hz = 20000;
  t.clk_cfg = LEDC_AUTO_CLK;
  ledc_timer_config(&t);

  ledc_channel_config_t ch = {};
  ch.speed_mode = LEDC_LOW_SPEED_MODE;
  ch.channel = LEDC_CHANNEL_0;
  ch.timer_sel = LEDC_TIMER_0;
  ch.intr_type = LEDC_INTR_DISABLE;
  ch.gpio_num = board::PIN_TFT_BL;
  ch.duty = 0;
  ch.hpoint = 0;
  ledc_channel_config(&ch);
}

void bl_set(uint8_t duty) {
  g_bl_duty = duty;
  ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
  ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

uint8_t bl_get() { return g_bl_duty; }

// ---------------------------------------------------------------------------
//  绘图原语：直接写面板 fb（逻辑坐标 -> fb[(959-x)*376+y]）
// ---------------------------------------------------------------------------
uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

void gfx_pixel(int x, int y, uint16_t c) {
  if (x < 0 || y < 0 || x >= kWidth || y >= kHeight) return;
  g_fb[(size_t)(kPanelH - 1 - x) * kPanelW + y] = c;
}

void gfx_fill_rect(int x, int y, int w, int h, uint16_t c) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > kWidth) w = kWidth - x;
  if (y + h > kHeight) h = kHeight - y;
  if (w <= 0 || h <= 0) return;
  for (int cx = x; cx < x + w; ++cx) {
    // 逻辑列 cx = 面板行 959-cx，行内 y..y+h-1 连续
    uint16_t* row = g_fb + (size_t)(kPanelH - 1 - cx) * kPanelW + y;
    for (int i = 0; i < h; ++i) row[i] = c;
  }
}

void gfx_clear(uint16_t c) { gfx_fill_rect(0, 0, kWidth, kHeight, c); }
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
    if (ch < 0x20 || ch > 0x7E) {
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