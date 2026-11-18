// custom_cfg.h — 「自定义页」的配置模型（NVS 键 cpm/cust）
//
// 自由布局版：每个组件是一条"放在哪儿"的记录（类型 + 字号 + 左上角 x/y），
// 数量最多 kMaxItems 个，位置由网页拖拽决定。没有网格、不强制对齐。
//
// 只负责"存了什么"：不碰 LVGL，也不碰 HTTP。
#pragma once

#include <stdint.h>

namespace custom_cfg {

// 组件 ID（网页调色板顺序和这里一致，改顺序要同步 index.html 的 CUSTOM_W）
enum Widget : uint8_t {
  W_NONE = 0,
  W_TEMP,    // 当前温度 23°
  W_COND,    // 天气现象 多云
  W_HILO,    // 今日高低温 13~18°
  W_HUM,     // 湿度 69%
  W_WIND,    // 风力 3 级
  W_CITY,    // 城市 邵阳
  W_MSG,     // 留言
  W_ANNIV,   // 纪念日 112 天
  W_POWER,   // 输入功率 12.1W
  W_PORTS,   // 接口占用 3/8 口
  W_CLOCK,   // 时间 14:51
  W_DATE,    // 日期 11月18日 周三
  W_COUNT,
};

constexpr int kMaxItems = 10;
constexpr int kSizes = 3;        // 0=22px 1=30px 2=36px，都用全量字库
constexpr int kBgColors = 8;

struct Item {
  uint8_t id;     // Widget
  uint8_t size;   // 字号档 0..kSizes-1（只决定字的磅数，不再决定卡片大小）
  int16_t x;      // 左上角，逻辑坐标（960×376）
  int16_t y;
  int16_t w;      // 卡片宽高，网页上拖角自由缩放；0 表示用该字号档的默认值
  int16_t h;
  uint8_t show_cap;  // 是否显示卡片小标题（时间/日期这种可以只留大字）
  uint8_t fpx;       // 手动字号（px），0 = 跟着卡片大小自动选
};

// 卡片底色方案：照片背景上卡片容易糊，所以给"自动按背景亮度选深浅"这条路
enum CardMode : uint8_t {
  CARD_AUTO = 0,   // 按卡片所在位置的背景亮度自动取白卡/深卡
  CARD_LIGHT = 1,  // 强制浅色卡（颜色见 card_tint）
  CARD_DARK = 2,   // 强制深色卡
  CARD_NONE = 3,   // 不要卡片底色，只留文字（文字自动取反差色）
  CARD_MODES,
};

constexpr int kCardTints = 6;  // 白 / 暖白 / 淡蓝 / 淡粉 / 深灰 / 黑

struct Cfg {
  uint8_t bg;        // 0=纯色 1=渐变 2=照片
  uint8_t bg_idx;    // 纯色预设索引
  uint8_t count;     // it[] 里前 count 条有效
  uint8_t card_mode; // CardMode
  uint8_t card_tint; // 0..kCardTints-1
  uint8_t card_opa;  // 卡片不透明度 0..100（%）
  uint8_t fg_auto;   // 1=文字色按卡片亮度自动取反差色 0=用 fg_rgb
  uint32_t fg_rgb;   // 自定义文字色 RGB888
  Item it[kMaxItems];
};

void load();
Cfg get();
void set(const Cfg& c);   // 校验 + 写 NVS + 变更序号 +1
uint32_t seq();

Cfg defaults();
const char* widget_name(uint8_t id);
uint32_t bg_color(uint8_t idx);
uint32_t card_tint_color(uint8_t idx);
int font_px(uint8_t size);   // 0..2 -> 22/30/36
// 默认卡片尺寸（逻辑像素）：0 小 168×92 / 1 中 232×116 / 2 大 300×150
void card_size(uint8_t size, int* w, int* h);
// 卡片尺寸夹取范围
constexpr int kMinW = 120, kMinH = 70;

}  // namespace custom_cfg
