// custom_page.cpp — 第 7 页：自定义页（自由摆放的组件 + 三种背景）
//
// 布局完全由 custom_cfg 里的 x/y 决定：每个组件就是一个 label，左上角钉在 (x,y)，
// 没有网格也没有卡片，和网页预览一一对应。网页拖到哪儿，屏幕就出现在哪儿。
//
// 字体一律用 **全量字库**（font_msg_22/30/36，GB2312 一级字库）：
// 自定义页的文字来自用户（城市名、留言、任意中文），用子集字库必然缺字。
// 22/30px 单份就装得下；36px 因为 LVGL 单份字形表 1MB 上限被拆成 36/36b 两份，
// 靠 .fallback 串起来（见 tools/gen_msg_36.py），这里只填一个指针即可。
#include "custom_page.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app_time.h"
#include "custom_cfg.h"
#include "grad_bg.h"
#include "meas.h"
#include "photo_page.h"
#include "web_admin.h"
#include "weather.h"

LV_FONT_DECLARE(font_msg_22)
LV_FONT_DECLARE(font_msg_26)
LV_FONT_DECLARE(font_msg_30)
LV_FONT_DECLARE(font_msg_36)
LV_FONT_DECLARE(font_bc_36)
LV_FONT_DECLARE(font_bc_46)   // 时间卡：纯数字子集，比正文字库更齐整
LV_FONT_DECLARE(font_bc_54)
LV_FONT_DECLARE(font_bc_70)
LV_FONT_DECLARE(font_time_132)   // 首屏时钟的数字字形，含冒号
LV_FONT_DECLARE(font_bc_230)     // 大屏时钟的超级数字

namespace custom_page {
namespace {

constexpr int kScreenW = 960;
constexpr int kScreenH = 376;

// 取 page4 那一套：白卡 + 粉调阴影 + 深蓝字，和首页/天气页视觉统一
constexpr uint32_t C_INK = 0x28476E;
constexpr uint32_t C_MUT = 0x7B8DA8;
constexpr uint32_t C_INK_L = 0xFFFFFF;
constexpr uint32_t C_MUT_L = 0xD8D2D6;
constexpr uint32_t C_SHADOW = 0xD78EAF;

lv_obj_t* s_scr = nullptr;
lv_obj_t* s_bg = nullptr;
lv_obj_t* s_bg_photo = nullptr;
struct Card {
  lv_obj_t* box;    // 圆角卡片底
  lv_obj_t* cap;    // 顶部小标题（组件名，可关）
  lv_obj_t* val;    // 数值（曲线卡这里是 nullptr）
  int px;           // 当前用的字号（文字变了要重挑）
  int w, h;         // 卡片尺寸（重挑字号要用）
  bool show_cap;
  uint8_t fpx;
};
Card s_card[custom_cfg::kMaxItems] = {};
char s_cache[custom_cfg::kMaxItems][40] = {};
uint32_t s_cfg_seq = 0xFFFFFFFF;

// 字号随卡片大小走：在现有的字库里挑最合适的一档（再大就得新出字库，flash 放不下）
struct FontStep {
  int px;
  const lv_font_t* f;
};
// 注意：22/26/28/30/36 都是**整份 GB2312 字库**，CONFIG_SPIRAM_RODATA 会把它们搬到 PSRAM。
// 实测多挂 26/28 两档就吃掉 737KB PSRAM（照片缓冲才 721KB），所以只用 22/30/36 三档。
const FontStep kCjkLadder[] = {
    {36, &font_msg_36}, {30, &font_msg_30}, {26, &font_msg_26}, {22, &font_msg_22},
};
// 时间卡能一直放大：首屏/大屏那两套数字字形本来就是为整屏时钟做的
const FontStep kClockLadder[] = {
    {230, &font_bc_230}, {132, &font_time_132}, {70, &font_bc_70},
    {54, &font_bc_54},   {46, &font_bc_46},     {36, &font_bc_36},
};
// 估算文字宽度（单位：一个字宽）：中文 1.0、ASCII 0.55
int text_units(const char* s) {
  float u = 0;
  for (const char* p = s; *p;) {
    const unsigned char c = (unsigned char)*p;
    if (c < 0x80) {
      u += 0.55f;
      ++p;
    } else {
      u += 1.0f;
      p += (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : 2;
    }
  }
  return (int)(u + 0.5f);
}

// 在阶梯里挑"能放下且最大"的一档；放不下就一级级退
// 返回 nullptr 表示这个字号不在阶梯里
const FontStep* find_step(const FontStep* lad, int n, int px) {
  for (int i = 0; i < n; ++i) {
    if (lad[i].px == px) return &lad[i];
  }
  return nullptr;
}

int ladder_n(bool clock) {
  return clock ? (int)(sizeof(kClockLadder) / sizeof(kClockLadder[0]))
               : (int)(sizeof(kCjkLadder) / sizeof(kCjkLadder[0]));
}

// fpx != 0 时是用户手动指定的字号，不做自动挑选
const FontStep& pick_font(uint8_t id, int w, int h, bool cap, const char* text, uint8_t fpx) {
  const bool clock = (id == custom_cfg::W_CLOCK);
  const FontStep* lad = clock ? kClockLadder : kCjkLadder;
  const int n = ladder_n(clock);
  if (fpx) {
    const FontStep* hit = find_step(lad, n, (int)fpx);
    if (hit) return *hit;
  }
  const int avail_w = (w > 40) ? w - 32 : w;
  const int area = h - (cap ? 46 : 20);
  const int units = text_units(text);
  for (int i = 0; i < n; ++i) {
    const int px = lad[i].px;
    const int per_line = avail_w / px;
    if (per_line < 1) continue;
    const int lines = (units + per_line - 1) / per_line;
    if (lines * px * 12 / 10 <= area) return lad[i];
  }
  return lad[n - 1];
}

const char* widget_caption(uint8_t id) {
  switch (id) {
    case custom_cfg::W_TEMP: return "当前温度";
    case custom_cfg::W_COND: return "天气";
    case custom_cfg::W_HILO: return "今日高低温";
    case custom_cfg::W_HUM: return "湿度";
    case custom_cfg::W_WIND: return "风力";
    case custom_cfg::W_CITY: return "城市";
    case custom_cfg::W_MSG: return "留言";
    case custom_cfg::W_ANNIV: return "纪念日";
    case custom_cfg::W_POWER: return "输入功率";
    case custom_cfg::W_PORTS: return "接口占用";
    case custom_cfg::W_CLOCK: return "时间";
    case custom_cfg::W_DATE: return "日期";
    default: return "";
  }
}

void set_text_cached(lv_obj_t* label, char* cache, size_t n, const char* text) {
  if (!label) return;
  if (strncmp(cache, text, n - 1) == 0) return;
  strlcpy(cache, text, n);
  lv_label_set_text(label, text);
}

const char* widget_text(uint8_t id, uint8_t size, char* buf, size_t n) {
  switch (id) {
    case custom_cfg::W_TEMP: {
      const weather::Snapshot w = weather::snapshot();
      if (w.has_data) snprintf(buf, n, "%d°", w.now_temp);
      else snprintf(buf, n, "--°");
      break;
    }
    case custom_cfg::W_COND: {
      const weather::Snapshot w = weather::snapshot();
      snprintf(buf, n, "%s", (w.has_data && w.now_text[0]) ? w.now_text : "--");
      break;
    }
    case custom_cfg::W_HILO: {
      const weather::Snapshot w = weather::snapshot();
      if (w.has_data) snprintf(buf, n, "%d~%d°", w.today_low, w.today_high);
      else snprintf(buf, n, "--");
      break;
    }
    case custom_cfg::W_HUM: {
      const weather::Snapshot w = weather::snapshot();
      if (w.has_data && w.humidity >= 0) snprintf(buf, n, "%d%%", w.humidity);
      else snprintf(buf, n, "--");
      break;
    }
    case custom_cfg::W_WIND: {
      const weather::Snapshot w = weather::snapshot();
      if (w.has_data && w.wind >= 0) snprintf(buf, n, "%d 级", w.wind);
      else snprintf(buf, n, "--");
      break;
    }
    case custom_cfg::W_CITY: {
      const weather::Snapshot w = weather::snapshot();
      snprintf(buf, n, "%s", w.city[0] ? w.city : "未设置");
      break;
    }
    case custom_cfg::W_MSG:
      snprintf(buf, n, "%s", web_admin::couple_msg());
      break;
    case custom_cfg::W_ANNIV: {
      const int64_t ann = web_admin::couple_ann_epoch();
      if (ann > 0) {
        int64_t days = ((int64_t)time(nullptr) - ann) / 86400;
        if (days < 0) days = 0;
        snprintf(buf, n, "%lld 天", (long long)days);
      } else {
        snprintf(buf, n, "--");
      }
      break;
    }
    case custom_cfg::W_POWER: {
      const meas::Snapshot m = meas::snapshot();
      if (m.ina_ok) snprintf(buf, n, "%.1fW", m.in_power);
      else snprintf(buf, n, "--");
      break;
    }
    case custom_cfg::W_PORTS: {
      const meas::Snapshot m = meas::snapshot();
      int on = 0;
      for (int i = 0; i < 8; ++i) {
        if (m.ports[i].active) ++on;
      }
      snprintf(buf, n, "%d/8 口", on);
      break;
    }
    case custom_cfg::W_CLOCK: {
      struct tm lt;
      if (app_time::local_now(&lt)) snprintf(buf, n, "%02d:%02d", lt.tm_hour, lt.tm_min);
      else snprintf(buf, n, "--:--");
      break;
    }
    case custom_cfg::W_DATE: {
      static const char* const kW[7] = {"日", "一", "二", "三", "四", "五", "六"};
      struct tm lt;
      if (!app_time::local_now(&lt)) {
        snprintf(buf, n, "--");
        break;
      }
      // 卡片宽度不够就降级：小卡只留 月-日，中卡去掉星期
      if (size == 0) snprintf(buf, n, "%d-%02d", lt.tm_mon + 1, lt.tm_mday);
      else if (size == 1) snprintf(buf, n, "%d月%d日", lt.tm_mon + 1, lt.tm_mday);
      else snprintf(buf, n, "%d月%d日 周%s", lt.tm_mon + 1, lt.tm_mday, kW[lt.tm_wday]);
      break;
    }
    default:
      buf[0] = 0;
      break;
  }
  return buf;
}

float luma_rgb(uint32_t v) {
  const float r = (float)((v >> 16) & 0xFF), g = (float)((v >> 8) & 0xFF), b = (float)(v & 0xFF);
  return (0.299f * r + 0.587f * g + 0.114f * b) / 255.0f;
}

// 卡片所在位置的背景亮度：照片就采样那块区域（每 8 像素取一点），纯色/渐变按已知色算
float bg_luma(const custom_cfg::Cfg& c, int x, int y, int w, int h) {
  if (c.bg == 0) return luma_rgb(custom_cfg::bg_color(c.bg_idx));
  if (c.bg == 1) return 0.97f;  // 首屏渐变是浅色
  const uint16_t* p = photo_page::buffer();
  if (!p) return 0.5f;
  int x1 = x + w, y1 = y + h;
  if (x1 > 960) x1 = 960;
  if (y1 > 376) y1 = 376;
  double sum = 0;
  int n = 0;
  for (int yy = y < 0 ? 0 : y; yy < y1; yy += 8) {
    for (int xx = x < 0 ? 0 : x; xx < x1; xx += 8) {
      const uint16_t v = p[yy * 960 + xx];
      const int r5 = (v >> 11) & 31, g6 = (v >> 5) & 63, b5 = v & 31;
      sum += 0.299 * (r5 * 255.0 / 31) + 0.587 * (g6 * 255.0 / 63) + 0.114 * (b5 * 255.0 / 31);
      ++n;
    }
  }
  return n ? (float)(sum / n / 255.0) : 0.5f;
}

struct CardStyle {
  uint32_t bg;      // 卡片底色（CARD_NONE 时无效）
  lv_opa_t opa;
  uint32_t fg;      // 数值色
  uint32_t cap;     // 标题色
  bool shadow;
};

CardStyle card_style(const custom_cfg::Cfg& c, int x, int y, int w, int h) {
  const float l = bg_luma(c, x, y, w, h);
  // 用户调的不透明度（0..100 → 0..255），0 就等于完全透
  const lv_opa_t user_opa = (lv_opa_t)((uint32_t)c.card_opa * 255u / 100u);
  uint8_t mode = c.card_mode;
  if (mode == custom_cfg::CARD_AUTO) mode = (l > 0.55f) ? custom_cfg::CARD_LIGHT : custom_cfg::CARD_DARK;

  CardStyle st = {};
  if (mode == custom_cfg::CARD_NONE) {
    st.opa = 0;
    st.shadow = false;
    // 没有卡片就得让文字自己扛：按背景亮度取反差色（用户指定了颜色就用用户的）
    st.fg = c.fg_auto ? ((l > 0.55f) ? 0x28476E : 0xFFFFFF) : c.fg_rgb;
    st.cap = st.fg;
    return st;
  }
  st.bg = (c.card_mode == custom_cfg::CARD_AUTO)
              ? ((mode == custom_cfg::CARD_LIGHT) ? 0xFFFFFF : 0x1A1A20)
              : custom_cfg::card_tint_color(c.card_tint);
  const float cl = luma_rgb(st.bg);
  st.opa = (lv_opa_t)((uint32_t)user_opa * ((cl > 0.55f) ? 255u : 240u) / 255u);
  st.fg = c.fg_auto ? ((cl > 0.55f) ? 0x28476E : 0xFFFFFF) : c.fg_rgb;
  st.cap = st.fg;  // 标题用同色 + 降透明度
  st.shadow = (cl > 0.55f) && (c.card_opa > 20);
  return st;
}

void apply_bg(const custom_cfg::Cfg& c) {
  lv_obj_set_style_bg_color(s_scr, lv_color_hex(custom_cfg::bg_color(c.bg_idx)), 0);
  lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);

  if (c.bg == 1) {  // 渐变：复用首屏那张 960×8 抖动贴图
    s_bg = lv_image_create(s_scr);
    lv_image_set_src(s_bg, &kGradBgImg);
    lv_image_set_inner_align(s_bg, LV_IMAGE_ALIGN_TILE);
    lv_obj_set_pos(s_bg, 0, 0);
    lv_obj_set_size(s_bg, kScreenW, kScreenH);
    lv_obj_move_background(s_bg);
  } else if (c.bg == 2 && photo_page::ensure_loaded()) {  // 照片：共用照片页那块缓冲
    s_bg_photo = lv_image_create(s_scr);
    lv_image_set_src(s_bg_photo, photo_page::dsc());
    lv_obj_set_pos(s_bg_photo, 0, 0);
    lv_obj_move_background(s_bg_photo);
  }
}

void rebuild() {
  s_cfg_seq = custom_cfg::seq();
  if (!s_scr) return;

  lv_obj_clean(s_scr);
  s_bg = nullptr;
  s_bg_photo = nullptr;
  memset(s_card, 0, sizeof(s_card));
  memset(s_cache, 0, sizeof(s_cache));

  const custom_cfg::Cfg c = custom_cfg::get();
  apply_bg(c);



  for (int i = 0; i < c.count; ++i) {
    const custom_cfg::Item& t = c.it[i];
    int w = t.w, h = t.h;
    if (w <= 0 || h <= 0) custom_cfg::card_size(t.size, &w, &h);

    lv_obj_t* box = lv_obj_create(s_scr);
    lv_obj_set_size(box, w, h);
    lv_obj_set_pos(box, t.x, t.y);
    const CardStyle cs = card_style(c, t.x, t.y, w, h);
    lv_obj_set_style_radius(box, 20, 0);
    lv_obj_set_style_bg_color(box, lv_color_hex(cs.bg ? cs.bg : 0x000000), 0);
    lv_obj_set_style_bg_opa(box, cs.opa, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_shadow_width(box, cs.shadow ? 10 : 0, 0);
    lv_obj_set_style_shadow_ofs_y(box, 3, 0);
    lv_obj_set_style_shadow_color(box, lv_color_hex(C_SHADOW), 0);
    lv_obj_set_style_shadow_opa(box, cs.shadow ? 51 : 0, 0);
    lv_obj_set_style_pad_all(box, 0, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    const bool show_cap = t.show_cap != 0;
    lv_obj_t* cap = nullptr;
    if (show_cap) {
      cap = lv_label_create(box);
      lv_obj_set_style_text_font(cap, &font_msg_22, 0);
      lv_obj_set_style_text_color(cap, lv_color_hex(cs.cap), 0);
      lv_obj_set_style_text_opa(cap, cs.opa ? 165 : 200, 0);  // 卡片在时标题更淡一点
      lv_label_set_text(cap, widget_caption(t.id));
      lv_obj_set_pos(cap, 16, 10);
    }

    // 先按当前数值挑一档字号，后面文字变了再重挑
    char probe[40];
    widget_text(t.id, t.size, probe, sizeof(probe));
    const FontStep& fs = pick_font(t.id, w, h, show_cap, probe, t.fpx);

    lv_obj_t* val = lv_label_create(box);
    lv_obj_set_style_text_font(val, fs.f, 0);
    lv_obj_set_style_text_color(val, lv_color_hex(cs.fg), 0);
    lv_obj_set_width(val, w - 32);
    // 一律换行：城市/天气/留言这些长短不定，换行总比被切掉强
    lv_label_set_long_mode(val, LV_LABEL_LONG_WRAP);
    lv_label_set_text(val, "");
    if (show_cap) lv_obj_set_pos(val, 16, 44);
    else lv_obj_align(val, LV_ALIGN_LEFT_MID, 16, 0);  // 没有标题就垂直居中，别吊在顶上

    s_card[i] = {box, cap, val, fs.px, w, h, show_cap, t.fpx};
  }
  printf("custom: 重建 n=%u bg=%u\n", c.count, c.bg);
}

void refresh_values() {
  const custom_cfg::Cfg c = custom_cfg::get();
  for (int i = 0; i < c.count && i < custom_cfg::kMaxItems; ++i) {
    char buf[40];
    widget_text(c.it[i].id, c.it[i].size, buf, sizeof(buf));
    if (strncmp(s_cache[i], buf, sizeof(s_cache[i]) - 1) != 0 && s_card[i].val) {
      const FontStep& fs =
          pick_font(c.it[i].id, s_card[i].w, s_card[i].h, s_card[i].show_cap, buf, c.it[i].fpx);
      if (fs.px != s_card[i].px) {
        s_card[i].px = fs.px;
        lv_obj_set_style_text_font(s_card[i].val, fs.f, 0);
      }
    }
    set_text_cached(s_card[i].val, s_cache[i], sizeof(s_cache[i]), buf);
  }
}

}  // namespace

void begin() {
  s_scr = lv_obj_create(nullptr);
  lv_obj_set_style_pad_all(s_scr, 0, 0);
  lv_obj_set_style_border_width(s_scr, 0, 0);
  lv_obj_set_style_radius(s_scr, 0, 0);
  lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
  rebuild();
}

void tick() {
  if (lv_screen_active() != s_scr) return;  // 不在本页不刷新，省总线
  if (custom_cfg::seq() != s_cfg_seq) {
    rebuild();
    return;
  }
  refresh_values();
}

// show_page() 是在 lvgl_port_unlock() 之后回调的，这里不能碰 LVGL；
// 重建/刷新交给数据节拍里的 tick()（跑在 LVGL 定时器上下文）。
void on_show() {}

lv_obj_t* screen() { return s_scr; }

}  // namespace custom_page
