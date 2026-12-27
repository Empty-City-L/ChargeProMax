// page2.cpp — 八口监测页（规格 §1-§6；配色/坐标以预览 HTML 为准）
//
// 底色/柔光/波浪烘焙进 p2_bg_img；卡片按 4×2 网格 225×136；字段级脏区刷新。
// 数据来自 meas::snapshot()（INA226 输入 + 4×SW3538 口位 + TMP112 温度）。
#include "page2.h"

#include <stdio.h>
#include <string.h>

#include "lvgl.h"

#include "app_time.h"
#include "meas.h"
#include "grad_bg.h"
#include "p2_assets.h"

LV_FONT_DECLARE(font_p2_40)
LV_FONT_DECLARE(font_p2_32)
LV_FONT_DECLARE(font_p2_30)
LV_FONT_DECLARE(font_p2_26)
LV_FONT_DECLARE(font_p2_22cn)
LV_FONT_DECLARE(font_p2_22u)
LV_FONT_DECLARE(font_p2_18u)
LV_FONT_DECLARE(font_p2_16u)

namespace page2 {
namespace {

constexpr int kW = 960, kH = 376;
constexpr uint32_t C_TEXT = 0x28476E;    // 主文字
constexpr uint32_t C_MUT = 0x7B8DA8;     // 次要/单位
constexpr uint32_t C_SEP = 0xEADFE8;     // 顶栏分隔线
constexpr uint32_t C_OK_BG = 0xEDFFF5, C_OK_BR = 0xC8F1DC, C_OK_TX = 0x188953, C_OK_DOT = 0x23C976;
constexpr uint32_t C_OFF_BG = 0xF3F5F8, C_OFF_BR = 0xE5E9F0, C_OFF_TX = 0x73839A, C_OFF_DOT = 0xAAB5C5;

struct PortStyle {
  uint32_t main, tint;
  const lv_image_dsc_t* icon;  // active 图标
};
// 口位配色（用户 2026-10-25：一路一色——1 路蓝、2 路红、3 路绿、4 路橙，A/C 同色）
constexpr PortStyle kStyle[8] = {
    {0x54B4F7, 0xDCEEFF, &ic_1c},  // 1A 蓝
    {0xFF4F91, 0xFFE0ED, &ic_1a},  // 2A 红
    {0x22C875, 0xDCF8E9, &ic_3a},  // 3A 绿
    {0xFFAD27, 0xFFF0D8, &ic_4a},  // 4A 橙
    {0x54B4F7, 0xDCEEFF, &ic_1c},  // 1C 蓝
    {0xFF4F91, 0xFFE0ED, &ic_1a},  // 2C 红
    {0x22C875, 0xDCF8E9, &ic_3a},  // 3C 绿
    {0xFFAD27, 0xFFF0D8, &ic_4a},  // 4C 橙
};
constexpr const char* kName[8] = {"1A", "2A", "3A", "4A", "1C", "2C", "3C", "4C"};

lv_obj_t* s_scr2 = nullptr;
bool s_visible = false;
lv_obj_t* s_dots[4] = {};  // 四页位置点（按当前顺序高亮）

// ---- 顶栏 ----
lv_obj_t* s_top_vin; lv_obj_t* s_top_iin; lv_obj_t* s_top_pin; lv_obj_t* s_top_tmp; lv_obj_t* s_top_time;
char s_last_vin[12] = "", s_last_iin[12] = "", s_last_pin[12] = "", s_last_tmp[12] = "", s_last_time[12] = "";

// ---- 卡片 ----
struct Card {
  lv_obj_t* root;
  lv_obj_t* caps;      // 状态胶囊容器
  lv_obj_t* caps_dot;
  lv_obj_t* caps_lbl;
  lv_obj_t* pw;        // 功率数字
  lv_obj_t* v;         // 电压数字
  lv_obj_t* a;         // 电流数字
  lv_obj_t* fill;      // 进度条填充
  bool off;            // 当前禁用态
  char pw_s[10], v_s[10], a_s[10];
  int pct;
  bool caps_on;
} s_card[8];

lv_obj_t* mk_label(lv_obj_t* parent, const lv_font_t* f, uint32_t color) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  return l;
}

void set_text(char* cache, size_t n, lv_obj_t* lbl, const char* txt) {
  if (strcmp(cache, txt) != 0) {
    strlcpy(cache, txt, n);
    lv_label_set_text(lbl, txt);
  }
}

// ---- 顶栏一项：圆底 32 + 图标 28 + 数值 + 单位。返回项容器；icon 可空（由调用者填圆底）
lv_obj_t* top_item(lv_obj_t* bar, int idx, uint32_t disc, const lv_image_dsc_t* icon,
                   const lv_font_t* vf, const lv_font_t* uf, const char* unit,
                   lv_obj_t** val_out = nullptr) {
  lv_obj_t* it = lv_obj_create(bar);
  lv_obj_set_size(it, 182, 52);
  lv_obj_set_pos(it, 8 + idx * 182, 0);
  lv_obj_set_style_bg_opa(it, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(it, 0, 0);
  lv_obj_set_style_pad_all(it, 0, 0);
  lv_obj_clear_flag(it, LV_OBJ_FLAG_SCROLLABLE);
  // 圆底
  lv_obj_t* d = lv_obj_create(it);
  lv_obj_set_size(d, 32, 32);
  lv_obj_set_pos(d, 4, 10);
  lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(d, lv_color_hex(disc), 0);
  lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(d, 0, 0);
  lv_obj_set_style_pad_all(d, 0, 0);
  lv_obj_clear_flag(d, LV_OBJ_FLAG_SCROLLABLE);
  // 图标（可空）
  if (icon != nullptr) {
    lv_obj_t* im = lv_image_create(d);
    lv_image_set_src(im, icon);
    lv_obj_set_size(im, 28, 28);
    lv_obj_center(im);
  }
  // 数值 + 单位（flex 流排：单位永远紧跟数值）
  lv_obj_t* vrow = lv_obj_create(it);
  lv_obj_set_size(vrow, LV_SIZE_CONTENT, 52);
  lv_obj_set_pos(vrow, 44, 0);
  lv_obj_set_style_bg_opa(vrow, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(vrow, 0, 0);
  lv_obj_set_style_pad_all(vrow, 0, 0);
  lv_obj_set_flex_flow(vrow, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(vrow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  lv_obj_clear_flag(vrow, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* val = mk_label(vrow, vf, C_TEXT);
  lv_obj_set_style_margin_top(val, 10, 0);  // 与页 3 同值，两页顶栏数字同高
  lv_obj_t* u = mk_label(vrow, uf, C_MUT);
  lv_obj_set_style_margin_left(u, 2, 0);
  lv_obj_set_style_margin_top(u, 12, 0);
  lv_label_set_text(u, unit);
  if (val_out) *val_out = val;
  return it;
}

// ---- 单张口位卡片 ----
void card_build(int i) {
  const PortStyle& st = kStyle[i];
  Card& c = s_card[i];
  lv_obj_t* card = lv_obj_create(s_scr2);
  c.root = card;
  lv_obj_set_size(card, 225, 136);
  // 摆位：C 口上排、A 口下排（用户 2026-10-25）；槽位→格位换算
  const int slot = (i < 4) ? i + 4 : i - 4;
  lv_obj_set_pos(card, 16 + (slot % 4) * 234, 70 + (slot / 4) * 145);
  lv_obj_set_style_radius(card, 17, 0);
  lv_obj_set_style_bg_color(card, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(card, 0, 0);
  lv_obj_set_style_shadow_width(card, 14, 0);
  lv_obj_set_style_shadow_color(card, lv_color_hex(0xD78EAF), 0);
  lv_obj_set_style_shadow_opa(card, 128, 0);
  lv_obj_set_style_pad_all(card, 0, 0);
  lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

  // 右下装饰椭圆（tint 55%）
  lv_obj_t* decor = lv_obj_create(card);
  lv_obj_set_size(decor, 105, 65);
  lv_obj_set_pos(decor, 132, 95);
  lv_obj_set_style_radius(decor, 52, 0);
  lv_obj_set_style_bg_color(decor, lv_color_hex(st.tint), 0);
  lv_obj_set_style_bg_opa(decor, 140, 0);
  lv_obj_set_style_border_width(decor, 0, 0);
  lv_obj_clear_flag(decor, LV_OBJ_FLAG_SCROLLABLE);

  // 图标 + 口位名
  lv_obj_t* im = lv_image_create(card);
  lv_image_set_src(im, st.icon);
  lv_obj_set_pos(im, 11, 8);
  lv_obj_t* name = mk_label(card, &font_p2_30, C_TEXT);
  lv_obj_set_pos(name, 47, 6);
  lv_label_set_text(name, kName[i]);

  // 状态胶囊（右对齐）
  lv_obj_t* caps = lv_obj_create(card);
  c.caps = caps;
  lv_obj_set_size(caps, 104, 34);
  lv_obj_set_pos(caps, 107, 6);
  lv_obj_set_style_radius(caps, 13, 0);
  lv_obj_set_style_bg_color(caps, lv_color_hex(C_OK_BG), 0);
  lv_obj_set_style_border_width(caps, 1, 0);
  lv_obj_set_style_border_color(caps, lv_color_hex(C_OK_BR), 0);
  lv_obj_set_style_pad_all(caps, 0, 0);
  lv_obj_clear_flag(caps, LV_OBJ_FLAG_SCROLLABLE);
  c.caps_dot = lv_obj_create(caps);
  lv_obj_set_size(c.caps_dot, 8, 8);
  lv_obj_set_pos(c.caps_dot, 9, 13);
  lv_obj_set_style_radius(c.caps_dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(c.caps_dot, lv_color_hex(C_OK_DOT), 0);
  lv_obj_set_style_bg_opa(c.caps_dot, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(c.caps_dot, 0, 0);
  lv_obj_clear_flag(c.caps_dot, LV_OBJ_FLAG_SCROLLABLE);
  c.caps_lbl = mk_label(caps, &font_p2_22cn, C_OK_TX);
  lv_obj_set_pos(c.caps_lbl, 24, 4);
  lv_label_set_text(c.caps_lbl, "运行中");
  c.caps_on = true;

  // 功率 + W（flex 流排：单位永远紧跟数值，不随位数错位）
  lv_obj_t* prow = lv_obj_create(card);
  lv_obj_set_size(prow, LV_SIZE_CONTENT, 46);
  lv_obj_set_pos(prow, 8, 46);
  lv_obj_set_style_bg_opa(prow, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(prow, 0, 0);
  lv_obj_set_style_pad_all(prow, 0, 0);
  lv_obj_set_flex_flow(prow, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(prow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  lv_obj_clear_flag(prow, LV_OBJ_FLAG_SCROLLABLE);
  c.pw = mk_label(prow, &font_p2_40, st.main);
  lv_obj_t* wu = mk_label(prow, &font_p2_22u, C_MUT);
  lv_obj_set_style_margin_left(wu, 6, 0);
  lv_obj_set_style_margin_bottom(wu, 6, 0);
  lv_label_set_text(wu, "W");
  c.off = true;  // 先按禁用态布点，begin 后统一刷新
  strcpy(c.pw_s, "");
  strcpy(c.v_s, "");
  strcpy(c.a_s, "");
  c.pct = -1;

  // 电压 + V + 竖分隔 + 电流 + A（flex 流排，单位跟数值走）
  lv_obj_t* rrow = lv_obj_create(card);
  lv_obj_set_size(rrow, LV_SIZE_CONTENT, 33);
  lv_obj_set_pos(rrow, 8, 92);
  lv_obj_set_style_bg_opa(rrow, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(rrow, 0, 0);
  lv_obj_set_style_pad_all(rrow, 0, 0);
  lv_obj_set_flex_flow(rrow, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(rrow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  lv_obj_clear_flag(rrow, LV_OBJ_FLAG_SCROLLABLE);
  c.v = mk_label(rrow, &font_p2_26, C_TEXT);
  lv_obj_t* vu = mk_label(rrow, &font_p2_18u, C_MUT);
  lv_obj_set_style_margin_left(vu, 3, 0);
  lv_label_set_text(vu, "V");
  lv_obj_t* sep = lv_obj_create(rrow);
  lv_obj_set_size(sep, 1, 30);
  lv_obj_set_style_margin_left(sep, 5, 0);
  lv_obj_set_style_margin_right(sep, 5, 0);
  lv_obj_set_style_bg_color(sep, lv_color_hex(C_SEP), 0);
  lv_obj_set_style_bg_opa(sep, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(sep, 0, 0);
  lv_obj_clear_flag(sep, LV_OBJ_FLAG_SCROLLABLE);
  c.a = mk_label(rrow, &font_p2_26, C_TEXT);
  lv_obj_t* au = mk_label(rrow, &font_p2_18u, C_MUT);
  lv_obj_set_style_margin_left(au, 3, 0);
  lv_label_set_text(au, "A");

  // 进度条
  lv_obj_t* track = lv_obj_create(card);
  lv_obj_set_size(track, 203, 5);
  lv_obj_set_pos(track, 11, 125);
  lv_obj_set_style_radius(track, 3, 0);
  lv_obj_set_style_bg_color(track, lv_color_hex(st.tint), 0);
  lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(track, 0, 0);
  lv_obj_set_style_pad_all(track, 0, 0);
  lv_obj_clear_flag(track, LV_OBJ_FLAG_SCROLLABLE);
  c.fill = lv_obj_create(track);
  lv_obj_set_size(c.fill, 0, 5);
  lv_obj_set_pos(c.fill, 0, 0);
  lv_obj_set_style_radius(c.fill, 3, 0);
  lv_obj_set_style_bg_color(c.fill, lv_color_hex(st.main), 0);
  lv_obj_set_style_bg_opa(c.fill, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(c.fill, 0, 0);
}

void card_refresh(int i, const meas::Port& p) {
  Card& c = s_card[i];
  const PortStyle& st = kStyle[i];
  const bool off = !p.present || !p.active;
  char buf[16];

  // 状态胶囊
  if (c.off != off || c.caps_on != (!off)) {
    c.off = off;
    c.caps_on = !off;
    printf("[card] %s -> %s (I=%.2fA V=%.1fV)\n", kName[i], off ? "未启用" : "运行中",
           p.current, p.voltage);  // 状态变化记录：物理口↔卡片映射核对用
    lv_obj_set_style_bg_color(c.caps, lv_color_hex(off ? C_OFF_BG : C_OK_BG), 0);
    lv_obj_set_style_border_color(c.caps, lv_color_hex(off ? C_OFF_BR : C_OK_BR), 0);
    lv_obj_set_style_bg_color(c.caps_dot, lv_color_hex(off ? C_OFF_DOT : C_OK_DOT), 0);
    lv_obj_set_style_text_color(c.caps_lbl, lv_color_hex(off ? C_OFF_TX : C_OK_TX), 0);
    lv_label_set_text(c.caps_lbl, off ? "未启用" : "运行中");
    // 禁用整卡：底色改灰白渐变（用近似浅灰实色），数字灰
    lv_obj_set_style_bg_color(c.root, lv_color_hex(off ? 0xFAFBFD : 0xFFFFFF), 0);
    lv_obj_set_style_text_color(c.pw, lv_color_hex(off ? 0xAEB9CB : st.main), 0);
  }

  // 功率：禁用 "--"，否则整数 W
  if (off) snprintf(buf, sizeof(buf), "--");
  else snprintf(buf, sizeof(buf), "%.0f", p.voltage * p.current);
  set_text(c.pw_s, sizeof(c.pw_s), c.pw, buf);

  // 电压 2 位小数 / 电流 3 位小数（用户 2026-10-25 加精度）
  if (off) snprintf(buf, sizeof(buf), "0.00");
  else snprintf(buf, sizeof(buf), "%.2f", p.voltage);
  set_text(c.v_s, sizeof(c.v_s), c.v, buf);
  if (off) snprintf(buf, sizeof(buf), "0.00");
  else snprintf(buf, sizeof(buf), "%.2f", p.current);
  set_text(c.a_s, sizeof(c.a_s), c.a, buf);

  // 进度条量程：A 口 30W / C 口 140W
  const int range = (i < 4) ? 30 : 140;

  // 进度条：功率 ÷ 量程（A 口 30W / C 口 140W）
  const int pct = off ? 0 : (int)((p.voltage * p.current) * 100 / (float)range);
  if (pct != c.pct) {
    c.pct = pct;
    lv_obj_set_width(c.fill, 203 * (pct > 100 ? 100 : pct) / 100);
  }
}

void refresh() {
  const meas::Snapshot s = meas::snapshot();  // 副本（临界区保护）
  char buf[16];
  // 顶栏
  if (s.ina_ok) {
    snprintf(buf, sizeof(buf), "%.2f", s.in_voltage);
    set_text(s_last_vin, sizeof(s_last_vin), s_top_vin, buf);
    snprintf(buf, sizeof(buf), "%.2f", s.in_current);
    set_text(s_last_iin, sizeof(s_last_iin), s_top_iin, buf);
    snprintf(buf, sizeof(buf), "%.1f", s.in_power);
    set_text(s_last_pin, sizeof(s_last_pin), s_top_pin, buf);
  } else {
    set_text(s_last_vin, sizeof(s_last_vin), s_top_vin, "--");
    set_text(s_last_iin, sizeof(s_last_iin), s_top_iin, "--");
    set_text(s_last_pin, sizeof(s_last_pin), s_top_pin, "--");
  }
  if (s.tmp_ok) {
    snprintf(buf, sizeof(buf), "%.1f", s.temperature);
    set_text(s_last_tmp, sizeof(s_last_tmp), s_top_tmp, buf);
  } else {
    set_text(s_last_tmp, sizeof(s_last_tmp), s_top_tmp, "--");
  }
  struct tm lt;
  const time_t t8 = (time_t)(app_time::epoch_sec_now() + 8LL * 3600);
  gmtime_r(&t8, &lt);
  snprintf(buf, sizeof(buf), "%02d:%02d:%02d", lt.tm_hour, lt.tm_min, lt.tm_sec);
  set_text(s_last_time, sizeof(s_last_time), s_top_time, buf);
  // 八口
  for (int i = 0; i < 8; ++i) card_refresh(i, s.ports[i]);
}

}  // namespace

void begin() {
  s_scr2 = lv_obj_create(nullptr);
  lv_obj_set_style_pad_all(s_scr2, 0, 0);
  lv_obj_set_style_border_width(s_scr2, 0, 0);
  lv_obj_clear_flag(s_scr2, LV_OBJ_FLAG_SCROLLABLE);

  // 背景与 P1/P2 统一：960x1 渐变 TILE + 粉底（背景源 ~2KB，切页读压力小）
  lv_obj_set_style_bg_color(s_scr2, lv_color_hex(0xFFE7EE), 0);
  lv_obj_set_style_bg_opa(s_scr2, LV_OPA_COVER, 0);
  lv_obj_t* bg = lv_image_create(s_scr2);
  lv_image_set_src(bg, &kGradBgImg);
  lv_image_set_inner_align(bg, LV_IMAGE_ALIGN_TILE);
  lv_obj_set_pos(bg, 0, 0);
  lv_obj_set_size(bg, kW, kH);
  lv_obj_move_background(bg);

  // 顶栏
  lv_obj_t* bar = lv_obj_create(s_scr2);
  lv_obj_set_size(bar, 928, 52);
  lv_obj_set_pos(bar, 16, 10);
  lv_obj_set_style_radius(bar, 20, 0);
  lv_obj_set_style_bg_color(bar, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_style_bg_opa(bar, 217, 0);
  lv_obj_set_style_border_width(bar, 1, 0);
  lv_obj_set_style_border_color(bar, lv_color_hex(0xFFE0EC), 0);
  lv_obj_set_style_pad_all(bar, 0, 0);
  lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

  struct TopDef { uint32_t disc; const lv_image_dsc_t* icon; const char* unit; };
  static const TopDef tops[4] = {
      {0xFFE0ED, &ic_vin, "V"}, {0xDCEEFF, &ic_iin, "A"},
      {0xEEE4FF, &ic_pin, "W"}, {0xFFF0D8, &ic_tmp, "℃"},
  };
  lv_obj_t* it0 = top_item(bar, 0, tops[0].disc, tops[0].icon, &font_p2_32, &font_p2_22u, "V", &s_top_vin);
  (void)it0;
  lv_obj_t* it1 = top_item(bar, 1, tops[1].disc, tops[1].icon, &font_p2_32, &font_p2_22u, "A", &s_top_iin);
  (void)it1;
  lv_obj_t* it2 = top_item(bar, 2, tops[2].disc, tops[2].icon, &font_p2_32, &font_p2_22u, "W", &s_top_pin);
  (void)it2;
  lv_obj_t* it3 = top_item(bar, 3, tops[3].disc, tops[3].icon, &font_p2_32, &font_p2_22u, "℃", &s_top_tmp);
  (void)it3;
  // 第 5 项：时间（兔子圆底图，用户 2026-10-25：从左下角挪来，删掉自绘时钟/占位图标）
  lv_obj_t* it4 = top_item(bar, 4, 0xFFE5EF, nullptr, &font_p2_30, &font_p2_22u, "", &s_top_time);
  lv_obj_set_style_text_color(s_top_time, lv_color_hex(0xCF4C86), 0);
  lv_obj_set_style_margin_top(s_top_time, 12, 0);  // 时间 30px 比数值 32px 基线高 2px，单独压回对齐
  lv_obj_t* d5 = lv_obj_get_child(it4, 0);  // 项容器的圆底
  lv_obj_t* bn = lv_image_create(d5);
  lv_image_set_src(bn, &ic_bunny);
  lv_obj_set_size(bn, 28, 28);
  lv_obj_center(bn);

  // 八张卡片
  for (int i = 0; i < 8; ++i) card_build(i);

  // 页签点：4 页，第 2 个（当前页）宽 26 高亮 #FF5D98，其余 #E7C9D9
  for (int i = 0; i < 4; ++i) {
    lv_obj_t* d = lv_obj_create(s_scr2);
    lv_obj_set_size(d, 16, 6);
    s_dots[i] = d;
    lv_obj_set_style_radius(d, 3, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(d, 0, 0);
    lv_obj_clear_flag(d, LV_OBJ_FLAG_SCROLLABLE);
  }
  set_dot_active(3);  // 默认顺序 P4=八口

  refresh();
}

void tick() {
  // 以"当前激活屏幕"为准，不依赖切页标志（标志与按键次数曾失步导致页面冻结在旧数据）
  if (s_scr2 == nullptr || lv_screen_active() != s_scr2) return;
  refresh();
}

void set_visible(bool v) { s_visible = v; }

void set_dot_active(int pos) {
  if (pos < 0) pos = 0;
  if (pos > 3) pos = 3;
  int x = 432;
  for (int i = 0; i < 4; ++i) {
    const bool act = (i == pos);
    const int w = act ? 26 : 16;
    lv_obj_set_size(s_dots[i], w, 6);
    lv_obj_set_pos(s_dots[i], x, 358);
    lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(act ? 0xFF5D98 : 0xE7C9D9), 0);
    x += w + 7;
  }
}

lv_obj_t* screen() { return s_scr2; }

}  // namespace page2