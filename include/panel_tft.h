// ============================================================================
//  panel_tft.h — ST7701SN RGB 面板驱动 + 画布绘图原语
//
//  架构（继承交接包已上板验证的方案）：
//    g_canvas  960x376 逻辑横屏画布（PSRAM），所有绘图都在这里
//    g_pfb     376x960 面板取向画布（PSRAM），esp_lcd_panel_draw_bitmap 的数据源
//    stage     面板取向子矩形打包缓冲（PSRAM），局部刷新用
//  逻辑(x,y) -> 面板：pfb[(959-x)*376 + y]（等价 Arduino_RGB_Display rotation=3）
// ============================================================================
#pragma once

#include <stdint.h>

// ---- 生命周期 ----
bool panel_begin();          // SWSPI 初始化 + esp_lcd RGB 面板 + 画布分配
bool panel_ready();

// ---- 刷新（画布 -> 面板）----
// 内部自带扫描安全窗：锁定 vsync 后，draw_bitmap 前会等面板扫描离开
// 目标行带（消撕裂）；未锁定时直接刷。
void panel_blit_full();                        // 整幅旋转 + 推屏
void panel_blit_area(int x1, int y1, int x2, int y2);  // 只推脏区（逻辑坐标，闭区间）

// ---- 扫描同步（消撕裂）----
// VSYNC(GPIO18) 本是给面板的输出信号；这里只额外打开该脚的输入缓冲读回
// 帧起点（不改输出路径）。检测到 ~35.8Hz 脉冲则返回 true。
bool panel_vsync_enable();
bool panel_vsync_ok();

// ---- 背光（GPIO7 / LEDC0 / 20kHz / 8bit）----
void bl_init();
void bl_set(uint8_t duty);   // 0..255
uint8_t bl_get();

// ---- 画布绘图（逻辑坐标 960x376，RGB565）----
uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b);
void gfx_clear(uint16_t c);
void gfx_pixel(int x, int y, uint16_t c);
void gfx_fill_rect(int x, int y, int w, int h, uint16_t c);
void gfx_rect(int x, int y, int w, int h, uint16_t c);        // 1px 边框
void gfx_hline(int x, int y, int w, uint16_t c);
void gfx_vline(int x, int y, int h, uint16_t c);
void gfx_text(int x, int y, int scale, uint16_t c, const char* s);
void gfx_textf(int x, int y, int scale, uint16_t c, const char* fmt, ...)
    __attribute__((format(printf, 5, 6)));
