// ============================================================================
//  panel_lcd.h — ST7701SN RGB 面板（原生 ESP-IDF v6 版）
//
//  与 PlatformIO 版的本质区别：拿到 esp_lcd 的帧缓冲指针后**直接画**，
//  没有"逻辑画布 + 旋转拷贝 + draw_bitmap"三级中转（那正是 PSRAM 带宽
//  打满、花屏横条的来源），一次写入、零拷贝。
//  消撕裂改为官方 on_vsync 回调（驱动内部事件，不再 GPIO 读回）。
//
//  逻辑横屏 960x376；面板物理竖屏 376x960；
//  映射：逻辑(x,y) -> fb[(959-x)*376 + y]（等价 Arduino_RGB_Display rotation=3）
// ============================================================================
#pragma once

#include <stdint.h>

#include "esp_lcd_types.h"

// ---- 生命周期 ----
bool panel_begin();   // SWSPI 初始化表 + esp_lcd RGB 面板 + vsync 回调 + 取 fb
bool panel_ready();
esp_lcd_panel_handle_t panel_raw_handle();  // 交给 esp_lvgl_port 用
const uint16_t* panel_fb_ptr();             // 面板取向帧缓冲（截屏用）

// ---- 扫描同步（消撕裂，官方 vsync 事件驱动）----
bool panel_vsync_ok();
uint32_t panel_frame_us();  // 帧周期（us），动画节拍用
// 等下一个 VSYNC 帧起点（整屏 flush 前用，保证从顶部按扫描顺序均匀推进）
void panel_wait_frame_start(uint32_t timeout_ms);
// 等面板扫描离开逻辑列带 [x1,x2] 对应的面板行带，最多 timeout_ms
void panel_wait_scan_clear(int x1, int x2, uint32_t timeout_ms);
// 纯色整屏：分 60 行带、各带走安全窗跟在扫描后面写（避免带宽尖峰）
void panel_fill_banded(uint16_t color);

// ---- 缓存回写（IDF v6 PSRAM 是回写缓存：CPU 直画后必须 msync，
//      否则面板 DMA 读到旧数据 -> 花屏。应在安全窗内、画完后立即调用）----
void panel_fb_sync_all();                       // 整幅（翻页级绘制后）
void panel_fb_sync_logical(int x1, int x2);     // 逻辑列带 [x1,x2]（脏区绘制后）
void panel_restart();

// 诊断：在逻辑(470,0)画 30x30 品红块并立即回写。用于判断屏歪是 FB 内容还是面板扫描。
void panel_mark();                           // 手动请求 RGB DMA 重同步（下一 VSYNC）
void panel_reinit();                            // 手动重发面板初始化表（SWRESET + 291B）

// ---- 背光（GPIO7 / LEDC / 20kHz / 8bit）----
void bl_init();
void bl_set(uint8_t duty);
uint8_t bl_get();

// ---- 绘图原语（逻辑坐标 960x376，直接写面板 fb，RGB565）----
uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b);
void gfx_clear(uint16_t c);
void gfx_pixel(int x, int y, uint16_t c);
void gfx_fill_rect(int x, int y, int w, int h, uint16_t c);
void gfx_rect(int x, int y, int w, int h, uint16_t c);
void gfx_hline(int x, int y, int w, uint16_t c);
void gfx_vline(int x, int y, int h, uint16_t c);
void gfx_text(int x, int y, int scale, uint16_t c, const char* s);
void gfx_textf(int x, int y, int scale, uint16_t c, const char* fmt, ...)
    __attribute__((format(printf, 5, 6)));