// ============================================================================
//  panel_lcd.h — ST7701SN RGB 面板（原生 ESP-IDF v6 版）
//
//  v16（2026-10-26）双 fb 全帧管线：
//    - 驱动侧 num_fbs=2（两份 PSRAM 帧缓冲轮换）+ bounce buffer 940px（防欠载）
//    - CPU 只写"非扫描帧"（panel_write_fb 里有帧闸门：等上次 flip 生效）
//    - 写完 panel_flip() 翻转（draw_bitmap 传 fb 指针 = 驱动纯指针切换）
//    - 扫描侧永远读上一帧 → 读写不同内存，bounce 补货与刷写竞态结构性消除
//  逻辑横屏 960x376；面板物理竖屏 376x960；
//  映射：逻辑(x,y) -> fb[(959-x)*376 + y]（等价 Arduino_RGB_Display rotation=3）
// ============================================================================
#pragma once

#include <stdint.h>

#include "esp_lcd_types.h"

// ---- 生命周期 ----
bool panel_begin();   // SWSPI 初始化表 + esp_lcd RGB 面板 + vsync 回调 + 取双 fb
bool panel_ready();
esp_lcd_panel_handle_t panel_raw_handle();  // 交给 esp_lvgl_port 用
const uint16_t* panel_fb_ptr();             // 当前绘制目标帧（诊断/截屏读它）

// ---- v16 帧管线（防撕裂核心）----
uint16_t* panel_write_fb(uint32_t timeout_ms);  // 写帧闸门+取目标帧
void panel_flip();                              // 手头帧提交上屏
void panel_prefill(uint16_t color);             // 开机：两块 fb 同铺（诊断底色）

// ---- 扫描同步（官方 vsync 事件驱动；PARTIAL 回退路径仍在用）----
bool panel_vsync_ok();
uint32_t panel_frame_us();  // 帧周期（us），动画节拍用
// 等面板扫描离开逻辑列带 [x1,x2] 对应的面板行带，最多 timeout_ms
void panel_wait_scan_clear(int x1, int x2, uint32_t timeout_ms);

// ---- 缓存回写（仅 PARTIAL 回退路径需要；双fb管线经 CPU cache 读，天然一致）----
void panel_fb_sync_all();                       // 整幅
void panel_fb_sync_logical(int x1, int x2);     // 逻辑列带 [x1,x2]
void panel_restart();

// 诊断：在逻辑(470,0)画 30x30 品红并 flip 上屏。判断花屏是 FB 内容还是扫描问题。
void panel_mark();
void panel_reinit();                            // 手动重发面板初始化表（SWRESET + 291B）
uint32_t panel_restarts();                      // v17 诊断：传输重启次数（自愈+手动，驱动计数器）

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