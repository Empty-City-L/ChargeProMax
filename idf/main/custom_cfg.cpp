// custom_cfg.cpp — 自定义页配置：默认布局 / 校验 / NVS 存取 / 变更序号
#include "custom_cfg.h"

#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "nvs.h"

namespace custom_cfg {
namespace {

constexpr const char* kNvs = "cpm";
constexpr const char* kKey = "cust";
constexpr uint8_t kMagic = 0xCD;  // 结构变更就改这个，老记录自动作废（0xCC：Item 带 show_cap）

struct __attribute__((packed)) Blob {
  uint8_t magic;
  Cfg cfg;  // 3 + 10*6 = 63 字节
};

Cfg s_cfg = {};
uint32_t s_seq = 0;
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

// 纯色预设：浅色系为主，最后两个是深色
const uint32_t kBgPalette[kBgColors] = {
    0xFFF5F7, 0xF3F7FB, 0xEFF6F0, 0xFFF8EC,
    0xF2F3F7, 0xEAF2FB, 0x1B1B1F, 0x2A2430,
};

// 卡片配色预设：前四个浅、后两个深
const uint32_t kCardTintPalette[kCardTints] = {
    0xFFFFFF,  // 白
    0xFFF8F0,  // 暖白
    0xF2F8FF,  // 淡蓝
    0xFFF2F7,  // 淡粉
    0x2A2A30,  // 深灰
    0x141418,  // 黑
};

int clamp16(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

bool valid(const Cfg& c) {
  if (c.bg > 2) return false;
  if (c.bg_idx >= kBgColors) return false;
  if (c.card_mode >= CARD_MODES) return false;
  if (c.card_tint >= kCardTints) return false;
  if (c.card_opa > 100) return false;
  if (c.fg_auto > 1) return false;
  if (c.count > kMaxItems) return false;
  for (int i = 0; i < c.count; ++i) {
    const Item& t = c.it[i];
    if (t.id == W_NONE || t.id >= W_COUNT) return false;
    if (t.size >= kSizes) return false;
    if (t.w != 0 && (t.w < kMinW || t.w > 960)) return false;
    if (t.h != 0 && (t.h < kMinH || t.h > 376)) return false;
  }
  return true;
}

}  // namespace

Cfg defaults() {
  Cfg c = {};
  c.bg = 1;
  c.bg_idx = 1;
  c.card_mode = CARD_AUTO;  // 默认按背景自动选深浅，照片背景也不会糊
  c.card_tint = 0;
  c.card_opa = 97;          // 默认 97% 白卡
  c.fg_auto = 1;            // 文字色跟着卡片亮度自动反差
  c.fg_rgb = 0x28476E;
  // 一套"看得懂"的初始摆放：左侧温度大号，右侧几个小项，再加城市和留言
  const Item d[] = {
      {W_CLOCK, 2, 40, 40, 300, 150, 1, 0},   // 时间：左侧大卡，字号自动
      {W_DATE, 0, 40, 210, 168, 92, 0, 0},    // 日期不显示标题，只留大字
      {W_TEMP, 1, 370, 40, 232, 116, 1, 0},
      {W_HUM, 0, 370, 165, 168, 92, 0, 0},
      {W_CITY, 0, 570, 40, 168, 92, 1, 0},
      {W_MSG, 1, 560, 150, 320, 150, 1, 0},
  };
  c.count = (uint8_t)(sizeof(d) / sizeof(d[0]));
  memcpy(c.it, d, sizeof(d));
  return c;
}

void load() {
  Cfg c = defaults();
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READONLY, &h) == ESP_OK) {
    Blob b = {};
    size_t len = sizeof(b);
    if (nvs_get_blob(h, kKey, &b, &len) == ESP_OK && len == sizeof(b) && b.magic == kMagic &&
        valid(b.cfg)) {
      c = b.cfg;
    }
    nvs_close(h);
  }
  taskENTER_CRITICAL(&s_mux);
  s_cfg = c;
  taskEXIT_CRITICAL(&s_mux);
  printf("custom: cfg bg=%u idx=%u card=%u/%u opa=%u fg=%u/%06X n=%u\n", c.bg, c.bg_idx,
         c.card_mode, c.card_tint, c.card_opa, c.fg_auto, (unsigned)c.fg_rgb, c.count);
}

Cfg get() {
  Cfg c;
  taskENTER_CRITICAL(&s_mux);
  c = s_cfg;
  taskEXIT_CRITICAL(&s_mux);
  return c;
}

uint32_t seq() {
  uint32_t v;
  taskENTER_CRITICAL(&s_mux);
  v = s_seq;
  taskEXIT_CRITICAL(&s_mux);
  return v;
}

void set(const Cfg& in) {
  Cfg c = in;
  if (c.count > kMaxItems) c.count = kMaxItems;
  for (int i = 0; i < c.count; ++i) {
    if (c.it[i].size >= kSizes) c.it[i].size = 0;
    // 按卡片实际尺寸夹位置：整张卡都得留在屏幕里，别拖出去以后找不回来
    int dw = 0, dh = 0;
    card_size(c.it[i].size, &dw, &dh);
    if (c.it[i].w == 0) c.it[i].w = (int16_t)dw;   // 老配置没带尺寸就用该档默认
    if (c.it[i].h == 0) c.it[i].h = (int16_t)dh;
    c.it[i].w = (int16_t)clamp16(c.it[i].w, kMinW, 960);
    c.it[i].h = (int16_t)clamp16(c.it[i].h, kMinH, 376);
    c.it[i].x = (int16_t)clamp16(c.it[i].x, 0, 960 - c.it[i].w);
    c.it[i].y = (int16_t)clamp16(c.it[i].y, 0, 376 - c.it[i].h);
    if (c.it[i].id >= W_COUNT || c.it[i].id == W_NONE) c.it[i].id = W_TEMP;
  }
  if (c.card_opa > 100) c.card_opa = 100;
  if (c.fg_auto > 1) c.fg_auto = 1;
  if (!valid(c)) c = defaults();

  taskENTER_CRITICAL(&s_mux);
  s_cfg = c;
  ++s_seq;
  taskEXIT_CRITICAL(&s_mux);

  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READWRITE, &h) == ESP_OK) {
    Blob b = {};
    b.magic = kMagic;
    b.cfg = c;
    nvs_set_blob(h, kKey, &b, sizeof(b));
    nvs_commit(h);
    nvs_close(h);
  }
  printf("custom: 保存 bg=%u idx=%u card=%u/%u opa=%u fg=%u/%06X n=%u\n", c.bg, c.bg_idx,
         c.card_mode, c.card_tint, c.card_opa, c.fg_auto, (unsigned)c.fg_rgb, c.count);
}

const char* widget_name(uint8_t id) {
  static const char* const kNames[W_COUNT] = {
      "空", "温度", "天气", "高低温", "湿度", "风力",
      "城市", "留言", "纪念日", "功率", "接口", "时间", "日期",
  };
  return id < W_COUNT ? kNames[id] : "?";
}

uint32_t bg_color(uint8_t idx) { return kBgPalette[idx < kBgColors ? idx : 0]; }

int font_px(uint8_t size) {
  static const int kPx[kSizes] = {22, 30, 36};
  return kPx[size < kSizes ? size : 0];
}

uint32_t card_tint_color(uint8_t idx) {
  return kCardTintPalette[idx < kCardTints ? idx : 0];
}

void card_size(uint8_t size, int* w, int* h) {
  static const int kW[kSizes] = {168, 232, 300};
  static const int kH[kSizes] = {92, 116, 150};
  const int i = size < kSizes ? size : 0;
  if (w) *w = kW[i];
  if (h) *h = kH[i];
}

}  // namespace custom_cfg
