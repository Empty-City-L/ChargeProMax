// ============================================================================
//  main.cpp — ChargeProMax 点屏测试程序
//
//  画面（上电自动轮播 5s/屏，按任意键转手动）：
//    P1 INFO         构建号/分辨率/运行时间/背光/刷新统计
//    P2 COLOR BARS   8 色带（RGB 通道顺序、基本发色）
//    P3 RGBW SWEEP   整屏纯色轮播（600ms/色，坏点/异物）
//    P4 GRAY RAMP    灰阶 + RGB 单通道渐变（DAC 线性/断层）
//    P5 CHECKER      大小棋盘格（时序/分辨率）
//    P6 FRAME/MARGIN 边框/十字线（可视区域、方向）
//    P7 MOVE/TEAR    动块（50fps 目标）+ FPS 读数（刷新、撕裂）
//    P8 GRID/PIXEL   网格点阵（坏点定位）
//
//  按键：KEY_A(GPIO0)=下一屏，KEY_UP(GPIO5)=上一屏，KEY_B(GPIO6)=背光
//  100/69/40/15%。KEY_A/KEY_UP 首次按下转手动模式。
// ============================================================================
#include <Arduino.h>

#include "board_pins.h"
#include "panel_tft.h"

#define BUILD_TAG "CPM-SCRTEST-20261024-v7"

// ---------------------------------------------------------------------------
// 常用色（RGB565）
// ---------------------------------------------------------------------------
constexpr uint16_t kBlack = 0x0000;
constexpr uint16_t kWhite = 0xFFFF;
constexpr uint16_t kGrey = 0x8410;
constexpr uint16_t kRed = 0xF800;
constexpr uint16_t kGreen = 0x07E0;
constexpr uint16_t kBlue = 0x001F;
constexpr uint16_t kYellow = 0xFFE0;
constexpr uint16_t kCyan = 0x07FF;
constexpr uint16_t kMagenta = 0xF81F;
constexpr uint16_t kBarBg = 0x1082;    // 深蓝灰
constexpr uint16_t kChromeBg = 0x2945; // 顶/底栏
constexpr uint16_t kTextDim = 0xB596;  // 次要文字

constexpr int kNumPat = 8;
const char* kPatNames[kNumPat] = {
    "INFO", "COLOR BARS", "RGBW SWEEP", "GRAY RAMP",
    "CHECKER", "FRAME/MARGIN", "MOVE/TEAR", "GRID/PIXEL",
};

// 内容区（顶栏 32px / 底栏 24px 之间）
constexpr int kContentY = 32;
constexpr int kContentH = 376 - 32 - 24;

// ---------------------------------------------------------------------------
// 全局状态
// ---------------------------------------------------------------------------
int g_pat = 0;             // 当前画面
bool g_auto = true;        // 自动轮播
uint32_t g_pat_enter_ms = 0;
uint32_t g_last_key_ms = 0;

// 背光档位（0..255）
const uint8_t kBlSteps[] = {255, 178, 102, 38};
constexpr int kBlStepNum = sizeof(kBlSteps) / sizeof(kBlSteps[0]);
int g_bl_step = 0;

// FPS 统计
uint32_t g_blits = 0;
uint32_t g_fps_window_ms = 0;
uint32_t g_fps_window_blits = 0;
int g_last_fps = 0;
uint32_t g_last_render_ms = 0;  // 最近一次整屏绘制耗时

// P3 扫描状态
int g_sweep_idx = 0;
uint32_t g_sweep_next_ms = 0;

// P7 动块状态
// 节拍 = 面板帧周期 27.9ms（35.8Hz）：每次扫描恰好一帧新位置，无跳帧拍频；
// 实际写入再由 vsync 安全窗对齐（panel_wait_scan_clear_logical）。
struct Move {
  int x = 100, y = 100, dx = 4, dy = 3;   // ~143px/s / ~107px/s
  uint32_t frames = 0;
  uint32_t next_us = 0;                   // micros() 节拍
} g_move;

// ---------------------------------------------------------------------------
// 小工具
// ---------------------------------------------------------------------------
int blPercent() { return (int)kBlSteps[g_bl_step] * 100 / 255; }

uint32_t g_last_ms_count = 0;
uint32_t g_ms_total = 0;  // 累计毫秒

void tick_time() {
  const uint32_t now = millis();
  g_ms_total += now - g_last_ms_count;
  g_last_ms_count = now;
}

void fmt_uptime(char* out, size_t n) {
  const uint32_t s = g_ms_total / 1000;
  snprintf(out, n, "%u:%02u:%02u", s / 3600, (s / 60) % 60, s % 60);
}

void blit_full_count() {
  panel_blit_full();
  ++g_blits;
  ++g_fps_window_blits;
}

void blit_area_count(int x1, int y1, int x2, int y2) {
  panel_blit_area(x1, y1, x2, y2);
  ++g_blits;
  ++g_fps_window_blits;
}

// ---------------------------------------------------------------------------
// 顶/底栏
// ---------------------------------------------------------------------------
void draw_chrome() {
  gfx_fill_rect(0, 0, 960, 32, kChromeBg);
  gfx_fill_rect(0, 376 - 24, 960, 24, kChromeBg);

  gfx_text(8, 8, 1, kWhite, "CPM SCREEN TEST");
  gfx_textf(960 - 8 - 8 * 24, 8, 1, kWhite, "P%d/%d %-12s",
            g_pat + 1, kNumPat, kPatNames[g_pat]);
  gfx_textf(8, 376 - 20, 1, kTextDim,
            "A:NEXT  UP:PREV  B:BACKLIGHT %d%%  MODE:%s  FPS:%d",
            blPercent(), g_auto ? "AUTO" : "MANUAL", g_last_fps);
  gfx_text(960 - 8 - 8 * 19, 376 - 20, 1, kTextDim, BUILD_TAG + 4);
}

// ---------------------------------------------------------------------------
// P1 INFO
// ---------------------------------------------------------------------------
void draw_info() {
  const uint32_t t0 = millis();
  gfx_clear(kBarBg);
  draw_chrome();

  gfx_text(24, 52, 3, kWhite, "ChargeProMax");
  gfx_text(24, 104, 2, kCyan, "SCREEN TEST");

  char up[16];
  fmt_uptime(up, sizeof(up));
  int y = 150;
  gfx_textf(24, y, 1, kWhite, "BUILD : %s", BUILD_TAG); y += 24;
  gfx_text (24, y, 1, kWhite, "PANEL : ST7701SN 960x376 RGB565 PCLK 15MHz ~35.8fps"); y += 24;
  gfx_text (24, y, 1, kWhite, "FRAME : PSRAM canvas 960x376 -> panel 376x960"); y += 24;
  gfx_textf(24, y, 1, kWhite, "UP TIME : %s   LAST RENDER : %u ms", up,
            (unsigned)g_last_render_ms); y += 24;
  gfx_textf(24, y, 1, kWhite, "BLIT TOTAL : %u   P7 FPS : %d",
            (unsigned)g_blits, g_last_fps); y += 24;
  gfx_text (24, y, 1, kTextDim, "KEY_A next / KEY_UP prev / KEY_B backlight 100-70-40-15");

  const uint16_t sw[4] = {kRed, kGreen, kBlue, kWhite};
  const char* sn[4] = {"R", "G", "B", "W"};
  for (int i = 0; i < 4; ++i) {
    const int x = 700 + i * 60;
    gfx_fill_rect(x, 160, 48, 48, sw[i]);
    gfx_rect(x, 160, 48, 48, kGrey);
    gfx_text(x + 20, 214, 1, kTextDim, sn[i]);
  }
  g_last_render_ms = millis() - t0;
}

// ---------------------------------------------------------------------------
// P2 COLOR BARS（继承交接包上板验证过的布局）
// ---------------------------------------------------------------------------
void draw_bars() {
  const uint32_t t0 = millis();
  gfx_clear(kBlack);
  draw_chrome();

  const uint16_t bars[8] = {kRed, kGreen, kBlue, kWhite, kYellow, kCyan, kMagenta, kBlack};
  const int barW = 960 / 8;
  for (int i = 0; i < 8; ++i) {
    gfx_fill_rect(i * barW, kContentY, barW, kContentH, bars[i]);
  }
  gfx_fill_rect(0, kContentY, 960, 4, kBlack);
  gfx_fill_rect(0, 376 - 24 - 4, 960, 4, kBlack);
  gfx_fill_rect(8, kContentY + 8, 40, 40, kBlack);
  g_last_render_ms = millis() - t0;
}

// ---------------------------------------------------------------------------
// P4 GRAY RAMP
// ---------------------------------------------------------------------------
void draw_gray_ramp() {
  const uint32_t t0 = millis();
  gfx_clear(kBlack);
  draw_chrome();

  const int bands = 4;
  const int bandH = kContentH / bands;
  for (int x = 0; x < 960; ++x) {
    const uint8_t v = (uint8_t)((long)x * 255 / 959);
    gfx_fill_rect(x, kContentY, 1, bandH, rgb565(v, v, v));
    gfx_fill_rect(x, kContentY + bandH, 1, bandH, rgb565(v, 0, 0));
    gfx_fill_rect(x, kContentY + 2 * bandH, 1, bandH, rgb565(0, v, 0));
    gfx_fill_rect(x, kContentY + 3 * bandH, 1, bandH, rgb565(0, 0, v));
  }
  gfx_text(8, kContentY + 4, 1, kYellow, "GRAY");
  gfx_text(8, kContentY + bandH + 4, 1, kWhite, "RED");
  gfx_text(8, kContentY + 2 * bandH + 4, 1, kWhite, "GREEN");
  gfx_text(8, kContentY + 3 * bandH + 4, 1, kWhite, "BLUE");
  g_last_render_ms = millis() - t0;
}

// ---------------------------------------------------------------------------
// P5 CHECKER
// ---------------------------------------------------------------------------
void draw_checker() {
  const uint32_t t0 = millis();
  gfx_clear(kBlack);
  draw_chrome();

  const int half = kContentH / 2;
  const int big = 32, small = 8;
  for (int y = 0; y < half; y += big) {
    for (int x = 0; x < 960; x += big) {
      if (((x / big) + (y / big)) % 2 == 0) {
        gfx_fill_rect(x, kContentY + y, big, big, kWhite);
      }
    }
  }
  for (int y = half; y < kContentH; y += small) {
    for (int x = 0; x < 960; x += small) {
      if (((x / small) + (y / small)) % 2 == 0) {
        gfx_fill_rect(x, kContentY + y, small, small, kWhite);
      }
    }
  }
  gfx_text(8, kContentY + 4, 1, kGreen, "CHECK 32px");
  gfx_text(8, kContentY + half + 4, 1, kGreen, "CHECK 8px");
  gfx_hline(0, kContentY + half, 960, kGreen);
  g_last_render_ms = millis() - t0;
}

// ---------------------------------------------------------------------------
// P6 FRAME / MARGIN
// ---------------------------------------------------------------------------
void draw_frame() {
  const uint32_t t0 = millis();
  gfx_clear(kWhite);
  draw_chrome();

  const int y0 = kContentY, y1 = kContentY + kContentH;
  const int s = 12;
  gfx_fill_rect(0, y0, 960, s, kRed);          // 顶=红
  gfx_fill_rect(0, y1 - s, 960, s, kGreen);    // 底=绿
  gfx_fill_rect(0, y0, s, kContentH, kBlue);   // 左=蓝
  gfx_fill_rect(960 - s, y0, s, kContentH, kYellow);  // 右=黄

  gfx_rect(28, y0 + 28, 960 - 56, kContentH - 56, kBlack);
  gfx_rect(29, y0 + 29, 960 - 58, kContentH - 58, kBlack);
  gfx_fill_rect(480 - 1, y0 + kContentH / 2 - 50, 2, 100, kBlack);
  gfx_fill_rect(480 - 50, y0 + kContentH / 2 - 1, 100, 2, kBlack);
  gfx_text(480 - 8 * 10, y0 + 8, 1, kBlack, "TOP = RED");
  g_last_render_ms = millis() - t0;
}

// ---------------------------------------------------------------------------
// P8 GRID / PIXEL
// ---------------------------------------------------------------------------
void draw_grid() {
  const uint32_t t0 = millis();
  gfx_clear(0x2104);
  draw_chrome();

  const int y0 = kContentY, y1 = kContentY + kContentH;
  for (int y = y0; y < y1; y += 20) {
    for (int x = 0; x < 960; x += 20) {
      gfx_pixel(x, y, 0x03E0);
    }
  }
  for (int y = y0; y < y1; y += 100) gfx_hline(0, y, 960, 0x03E0);
  for (int x = 0; x < 960; x += 100) gfx_vline(x, y0, y1 - y0, 0x03E0);
  gfx_fill_rect(480 - 1, y0, 2, kContentH, kWhite);
  gfx_fill_rect(0, y0 + kContentH / 2, 960, 2, kWhite);
  g_last_render_ms = millis() - t0;
}

// ---------------------------------------------------------------------------
// P7 MOVE / TEAR — 节拍对齐面板帧周期（35.8Hz，一帧一画面，无跳帧拍频）；
// 推屏前用 vsync 安全窗等待（panel_wait_scan_clear_logical），写帧缓冲时
// 扫描不在脏区行带内 -> 无撕裂。脏区只含"旧块 ∪ 新块"（~94x69），
// FPS 文字行固定在弹跳区上方、每秒单独刷新。
// ---------------------------------------------------------------------------
constexpr int kBoxW = 90, kBoxH = 66;
constexpr int kMoveLabelY = kContentY + 4;   // 文字行
constexpr int kMoveAreaY = kContentY + 26;   // 方块弹跳区上界（避开文字行）

void move_draw_box(int x, int y) {
  gfx_fill_rect(x, y, kBoxW, kBoxH, kWhite);
  gfx_rect(x, y, kBoxW, kBoxH, kRed);
  gfx_rect(x + 1, y + 1, kBoxW - 2, kBoxH - 2, kRed);
}

void move_label() {
  gfx_fill_rect(8, kMoveLabelY, 8 * 40, 16, kBlack);
  gfx_textf(8, kMoveLabelY, 1, kGreen, "FPS:%d  FRAMES:%u",
            g_last_fps, (unsigned)g_move.frames);
}

void move_tick() {
  const int y1 = kContentY + kContentH;

  const int oldx = g_move.x, oldy = g_move.y;
  g_move.x += g_move.dx;
  g_move.y += g_move.dy;
  if (g_move.x < 0) { g_move.x = 0; g_move.dx = -g_move.dx; }
  if (g_move.y < kMoveAreaY) { g_move.y = kMoveAreaY; g_move.dy = -g_move.dy; }
  if (g_move.x + kBoxW > 960) { g_move.x = 960 - kBoxW; g_move.dx = -g_move.dx; }
  if (g_move.y + kBoxH > y1) { g_move.y = y1 - kBoxH; g_move.dy = -g_move.dy; }
  ++g_move.frames;

  // 脏区 = 旧块 ∪ 新块（闭区间）
  const int dx1 = min(oldx, g_move.x), dy1 = min(oldy, g_move.y);
  const int dx2 = max(oldx, g_move.x) + kBoxW;
  const int dy2 = max(oldy, g_move.y) + kBoxH;

  gfx_fill_rect(dx1, dy1, dx2 - dx1, dy2 - dy1, kBlack);
  move_draw_box(g_move.x, g_move.y);
  // 推屏内部自带 vsync 安全窗（紧贴 draw_bitmap 的竞速拷贝）
  blit_area_count(dx1, dy1, dx2 - 1, dy2 - 1);
}

void draw_move_enter() {
  const uint32_t t0 = millis();
  gfx_clear(kBlack);
  draw_chrome();
  g_move.x = 100;
  g_move.y = kMoveAreaY + 40;
  g_move.frames = 0;
  g_move.next_us = micros();
  move_label();
  move_draw_box(g_move.x, g_move.y);
  g_last_render_ms = millis() - t0;
}

// ---------------------------------------------------------------------------
// 画面切换
// ---------------------------------------------------------------------------
void enter_pattern(int idx) {
  g_pat = idx;
  g_pat_enter_ms = millis();

  switch (g_pat) {
    case 0: draw_info(); break;
    case 1: draw_bars(); break;
    case 2:  // RGBW SWEEP：无 chrome，纯色整屏
      g_sweep_idx = 0;
      g_sweep_next_ms = millis();
      gfx_clear(kBlack);
      break;
    case 3: draw_gray_ramp(); break;
    case 4: draw_checker(); break;
    case 5: draw_frame(); break;
    case 6: draw_move_enter(); break;
    default: draw_grid(); break;
  }
  if (g_pat != 2) blit_full_count();

  Serial.printf("[screen] P%d/%d %s (%s)\n", g_pat + 1, kNumPat,
                kPatNames[g_pat], g_auto ? "auto" : "manual");
}

// ---------------------------------------------------------------------------
// 按键（低电平按下，含消抖）
// ---------------------------------------------------------------------------
bool key_pressed(int pin, bool& last) {
  const bool now = (digitalRead(pin) == LOW);
  const bool edge = now && !last;
  last = now;
  return edge && (millis() - g_last_key_ms > 200);
}

// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("================================================================");
  Serial.println("  BUILD TAG : " BUILD_TAG "  (screen bring-up test)");
  Serial.println("================================================================");

  pinMode(board::PIN_KEY_A, INPUT_PULLUP);
  pinMode(board::PIN_KEY_UP, INPUT_PULLUP);
  pinMode(board::PIN_KEY_B, INPUT_PULLUP);

  bl_init();
  if (!panel_begin()) {
    Serial.println("FATAL: panel init failed, halted");
    while (true) delay(1000);
  }
  panel_vsync_enable();  // 尝试读回帧同步（消撕裂）；失败自动退化为直接刷

  Serial.printf("psram free: %u  heap free: %u\n",
                (unsigned)ESP.getFreePsram(), (unsigned)ESP.getFreeHeap());

  enter_pattern(0);
  bl_set(kBlSteps[g_bl_step]);  // 点亮背光（默认 100%）
  Serial.printf("backlight %d%%, auto-cycle every 5s\n", blPercent());
  g_fps_window_ms = millis();
}

void loop() {
  tick_time();
  const uint32_t now = millis();

  // ---- 按键 ----
  static bool lastA = false, lastUp = false, lastB = false;
  if (key_pressed(board::PIN_KEY_A, lastA)) {
    g_last_key_ms = now;
    if (g_auto) {
      g_auto = false;
      Serial.println("[key] KEY_A -> manual mode");
    } else {
      Serial.println("[key] KEY_A -> next screen");
    }
    enter_pattern((g_pat + 1) % kNumPat);
  }
  if (key_pressed(board::PIN_KEY_UP, lastUp)) {
    g_last_key_ms = now;
    if (g_auto) {
      g_auto = false;
      Serial.println("[key] KEY_UP -> manual mode");
    } else {
      Serial.println("[key] KEY_UP -> prev screen");
    }
    enter_pattern((g_pat + kNumPat - 1) % kNumPat);
  }
  if (key_pressed(board::PIN_KEY_B, lastB)) {
    g_last_key_ms = now;
    g_bl_step = (g_bl_step + 1) % kBlStepNum;
    bl_set(kBlSteps[g_bl_step]);
    Serial.printf("[key] KEY_B -> backlight %d%%\n", blPercent());
    enter_pattern(g_pat);  // 重画以刷新底栏百分比
  }

  // ---- 自动轮播 ----
  if (g_auto && now - g_pat_enter_ms >= 5000) {
    enter_pattern((g_pat + 1) % kNumPat);
  }

  // ---- 动态画面 ----
  if (g_pat == 2 && (int32_t)(now - g_sweep_next_ms) >= 0) {
    static const uint16_t sweep[5] = {kRed, kGreen, kBlue, kWhite, kBlack};
    static const char* names[5] = {"RED", "GREEN", "BLUE", "WHITE", "BLACK"};
    gfx_clear(sweep[g_sweep_idx]);
    blit_full_count();
    Serial.printf("[sweep] %s\n", names[g_sweep_idx]);
    g_sweep_idx = (g_sweep_idx + 1) % 5;
    g_sweep_next_ms = now + 600;
  }
  if (g_pat == 6) {
    const uint32_t now_us = micros();
    if ((int32_t)(now_us - g_move.next_us) >= 0) {
      move_tick();
      g_move.next_us = now_us + 28000;  // ≈面板帧周期 27.92ms
    }
  }

  // ---- FPS 窗口（1Hz）----
  if (now - g_fps_window_ms >= 1000) {
    g_last_fps = (int)g_fps_window_blits;
    g_fps_window_blits = 0;
    g_fps_window_ms = now;
    if (g_pat == 0) {
      draw_info();
      blit_full_count();  // INFO 页每秒刷新数值
    }
    if (g_pat == 6) {
      move_label();       // P7 文字行只在这里刷新（不进每帧脏区）
      blit_area_count(8, kMoveLabelY, 8 + 8 * 40 - 1, kMoveLabelY + 15);
      Serial.printf("[fps] %d\n", g_last_fps);
    }
  }

  delay(1);
}
