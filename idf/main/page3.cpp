// page3.cpp — 第3页：4 路监测（规格：交接包 20261025/规格/4路_自动选口.md）
//
// 每路一张卡：路N + A/C 芯片 + 68px 功率 + 44px 电压/电流 + 协议行 + 进度条。
// 自动选口带滞回（候选口功率 ≥ 当前口 × 1.3 持续 5s 才切，防抖）。
// 顶栏与页 2 完全一致；背景复用 p2_bg_img（同一套视觉语言）。
#include "page3.h"

#include <stdio.h>
#include <string.h>

#include "lvgl.h"

#include "app_time.h"
#include "esp_timer.h"
#include "meas.h"
#include "grad_bg.h"
#include "p2_assets.h"

LV_FONT_DECLARE(font_p3_68)
LV_FONT_DECLARE(font_p3_44)
LV_FONT_DECLARE(font_p3_24cn)
LV_FONT_DECLARE(font_p2_22u)
LV_FONT_DECLARE(font_p2_32)
LV_FONT_DECLARE(font_p2_30)

namespace page3 {
namespace {

constexpr int kW = 960;
constexpr uint32_t C_TEXT = 0x28476E;
constexpr uint32_t C_MUT = 0x7B8DA8;

struct RouteStyle {
  uint32_t main, tint;
  const lv_image_dsc_t* icon;
};
// 一路一色（与页 2 一致）：1 蓝、2 红、3 绿、4 橙
constexpr RouteStyle kStyle[4] = {
    {0xFF4F91, 0xFFE0ED, &ic_1a},  // 路1 红
    {0x54B4F7, 0xDCEEFF, &ic_1c},  // 路2 蓝
    {0x22C875, 0xDCF8E9, &ic_3a},  // 路3 绿
    {0xFFAD27, 0xFFF0D8, &ic_4a},  // 路4 橙
};

// 协议 ID → 显示名（RG 表，0x09 低 4 位；0=无输出）
const char* proto_name(uint8_t id) {
  static const char* const kNames[16] = {
      "-",     "QC 2.0", "QC 3.0", "QC 3+",  "FCP",   "SCP",   "PD",
      "PPS",   "PE 1.1", "PE 2.0", "VOOC",  "VOOC4", "SFCP",  "AFC",
      "TFCP",  "未知",
  };
  return kNames[id & 0x0F];
}

lv_obj_t* s_scr3 = nullptr;
lv_obj_t* s_dots[4] = {};  // 四页位置点（按当前顺序高亮）

// ---- 顶栏（与页 2 同构）----
lv_obj_t* s_top_vin; lv_obj_t* s_top_iin; lv_obj_t* s_top_pin; lv_obj_t* s_top_tmp; lv_obj_t* s_top_time;
char s_last_vin[12] = "", s_last_iin[12] = "", s_last_pin[12] = "", s_last_tmp[12] = "", s_last_time[12] = "";

// ---- 路卡 ----
struct Card {
  lv_obj_t* root;
  lv_obj_t* chip[2];   // A/C 芯片胶囊（0=A，1=C），文字 = "A"/"C"
  lv_obj_t* pw;
  lv_obj_t* v;
  lv_obj_t* i;
  lv_obj_t* dot;       // 状态点
  lv_obj_t* proto;     // 协议行
  lv_obj_t* fill;
  bool off;
  bool sel;            // 当前选中口（0=A，1=C）
  char pw_s[10], v_s[10], i_s[10], proto_s[24];
  int pct;
  int shown;           // 自动选口：0=A，1=C
  int pending;         // 候选（-1 无）
  uint32_t pending_ms;
  // 样式状态缓存：只有 off/shown 变化才重设样式。
  // 之前每秒无条件 set_style_bg_color(c.root) -> 整张 225x282 卡失效重绘，
  // 表现为"数字整片刷新、数字下方也跟着刷"。
  int8_t styled_off = -1;
  int8_t styled_shown = -1;
} s_card[4];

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

// ---- 顶栏一项（同页 2）----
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
  lv_obj_t* d = lv_obj_create(it);
  lv_obj_set_size(d, 32, 32);
  lv_obj_set_pos(d, 4, 10);
  lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(d, lv_color_hex(disc), 0);
  lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(d, 0, 0);
  lv_obj_set_style_pad_all(d, 0, 0);
  lv_obj_clear_flag(d, LV_OBJ_FLAG_SCROLLABLE);
  if (icon != nullptr) {
    lv_obj_t* im = lv_image_create(d);
    lv_image_set_src(im, icon);
    lv_obj_set_size(im, 28, 28);
    lv_obj_center(im);
  }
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
  lv_obj_set_style_margin_top(val, 10, 0);
  lv_obj_t* u = mk_label(vrow, uf, C_MUT);
  lv_obj_set_style_margin_left(u, 2, 0);
  lv_obj_set_style_margin_top(u, 12, 0);
  lv_label_set_text(u, unit);
  if (val_out) *val_out = val;
  return it;
}

// ---- 路卡 ----
void card_build(int r) {
  Card& c = s_card[r];
  const RouteStyle& st = kStyle[r];
  lv_obj_t* card = lv_obj_create(s_scr3);
  c.root = card;
  lv_obj_set_size(card, 225, 282);
  lv_obj_set_pos(card, 16 + r * 234, 70);
  lv_obj_set_style_radius(card, 20, 0);
  lv_obj_set_style_bg_color(card, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(card, 0, 0);
  lv_obj_set_style_shadow_width(card, 14, 0);
  lv_obj_set_style_shadow_color(card, lv_color_hex(0xD78EAF), 0);
  lv_obj_set_style_shadow_opa(card, 128, 0);
  lv_obj_set_style_pad_all(card, 0, 0);
  lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

  // 右下装饰椭圆
  lv_obj_t* decor = lv_obj_create(card);
  lv_obj_set_size(decor, 120, 78);
  lv_obj_set_pos(decor, 120, 230);
  lv_obj_set_style_radius(decor, 60, 0);
  lv_obj_set_style_bg_color(decor, lv_color_hex(st.tint), 0);
  lv_obj_set_style_bg_opa(decor, 128, 0);
  lv_obj_set_style_border_width(decor, 0, 0);
  lv_obj_clear_flag(decor, LV_OBJ_FLAG_SCROLLABLE);

  // 卡头：路N + A/C 芯片
  lv_obj_t* name = mk_label(card, &font_p2_30, C_TEXT);
  lv_obj_set_pos(name, 14, 8);
  lv_label_set_text_fmt(name, "CH%d", r + 1);
  for (int k = 0; k < 2; ++k) {
    lv_obj_t* chip = lv_obj_create(card);
    c.chip[k] = chip;
    lv_obj_set_size(chip, 40, 30);
    lv_obj_set_pos(chip, 125 + k * 46, 8);  // 右对齐：不遮 CH 名
    lv_obj_set_style_radius(chip, 9, 0);
    lv_obj_set_style_bg_color(chip, lv_color_hex(0xF5EAEE), 0);
    lv_obj_set_style_border_width(chip, 0, 0);
    lv_obj_set_style_pad_all(chip, 0, 0);
    lv_obj_clear_flag(chip, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* t = mk_label(chip, &font_p3_24cn, 0xB4A2AB);
    lv_obj_center(t);
    lv_label_set_text(t, k == 0 ? "A" : "C");
  }

  // 功率 + W（80 高行、55 高字形居中；行本身透明，不会压住 124 的电压行）
  lv_obj_t* prow = lv_obj_create(card);
  lv_obj_set_size(prow, LV_SIZE_CONTENT, 80);
  lv_obj_set_pos(prow, 14, 52);
  lv_obj_set_style_bg_opa(prow, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(prow, 0, 0);
  lv_obj_set_style_pad_all(prow, 0, 0);
  lv_obj_set_flex_flow(prow, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(prow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  lv_obj_clear_flag(prow, LV_OBJ_FLAG_SCROLLABLE);
  c.pw = mk_label(prow, &font_p3_68, st.main);
  lv_obj_t* wu = mk_label(prow, &font_p2_22u, C_MUT);
  lv_obj_set_style_margin_left(wu, 6, 0);
  lv_label_set_text(wu, "W");
  c.off = true;
  strcpy(c.pw_s, "");
  strcpy(c.v_s, "");
  strcpy(c.i_s, "");
  c.pct = -1;
  c.sel = 0;
  c.shown = 0;
  c.pending = -1;
  c.pending_ms = 0;

  // 电压行
  lv_obj_t* vrow = lv_obj_create(card);
  lv_obj_set_size(vrow, LV_SIZE_CONTENT, 50);
  lv_obj_set_pos(vrow, 14, 124);
  lv_obj_set_style_bg_opa(vrow, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(vrow, 0, 0);
  lv_obj_set_style_pad_all(vrow, 0, 0);
  lv_obj_set_flex_flow(vrow, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(vrow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  lv_obj_clear_flag(vrow, LV_OBJ_FLAG_SCROLLABLE);
  c.v = mk_label(vrow, &font_p3_44, C_TEXT);
  lv_obj_t* vu = mk_label(vrow, &font_p2_22u, C_MUT);
  lv_obj_set_style_margin_left(vu, 4, 0);
  lv_label_set_text(vu, "V");

  // 电流行
  lv_obj_t* irow = lv_obj_create(card);
  lv_obj_set_size(irow, LV_SIZE_CONTENT, 50);
  lv_obj_set_pos(irow, 14, 176);
  lv_obj_set_style_bg_opa(irow, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(irow, 0, 0);
  lv_obj_set_style_pad_all(irow, 0, 0);
  lv_obj_set_flex_flow(irow, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(irow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  lv_obj_clear_flag(irow, LV_OBJ_FLAG_SCROLLABLE);
  c.i = mk_label(irow, &font_p3_44, C_TEXT);
  lv_obj_t* iu = mk_label(irow, &font_p2_22u, C_MUT);
  lv_obj_set_style_margin_left(iu, 4, 0);
  lv_label_set_text(iu, "A");

  // 状态点 + 协议行
  c.dot = lv_obj_create(card);
  lv_obj_set_size(c.dot, 10, 10);
  lv_obj_set_pos(c.dot, 14, 234);
  lv_obj_set_style_radius(c.dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(c.dot, lv_color_hex(0x23C976), 0);
  lv_obj_set_style_bg_opa(c.dot, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(c.dot, 0, 0);
  lv_obj_clear_flag(c.dot, LV_OBJ_FLAG_SCROLLABLE);
  c.proto = mk_label(card, &font_p3_24cn, 0x188953);
  lv_obj_set_pos(c.proto, 32, 228);
  lv_label_set_text(c.proto, "未启用");

  // 进度条
  lv_obj_t* track = lv_obj_create(card);
  lv_obj_set_size(track, 197, 6);
  lv_obj_set_pos(track, 14, 268);
  lv_obj_set_style_radius(track, 3, 0);
  lv_obj_set_style_bg_color(track, lv_color_hex(st.tint), 0);
  lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(track, 0, 0);
  lv_obj_set_style_pad_all(track, 0, 0);
  lv_obj_clear_flag(track, LV_OBJ_FLAG_SCROLLABLE);
  c.fill = lv_obj_create(track);
  lv_obj_set_size(c.fill, 0, 6);
  lv_obj_set_pos(c.fill, 0, 0);
  lv_obj_set_style_radius(c.fill, 3, 0);
  lv_obj_set_style_bg_color(c.fill, lv_color_hex(st.main), 0);
  lv_obj_set_style_bg_opa(c.fill, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(c.fill, 0, 0);
}

// 自动选口（带滞回）：返回本轮展示的口（0=A，1=C）；disabled 时展示 A 且整卡灰
void route_select(int r, const meas::Port& pa, const meas::Port& pc, Card& c) {
  (void)r;
  // 以"在位"决定可选口，不再用 0.3W 功率阈值在 A/C 之间来回跳：
  // 3C 实测 0.05~0.16A（0.25~0.8W）会反复跨过 0.3W，导致 shown 每隔几秒翻一次，
  // 整卡数字/底色跟着重绘（P3 整片刷新）。
  if (!pa.present && !pc.present) { c.shown = 0; c.pending = -1; return; }
  if (pa.present && !pc.present) { c.shown = 0; c.pending = -1; return; }
  if (!pa.present && pc.present) { c.shown = 1; c.pending = -1; return; }

  // 两口都在位：按功率带 1.3x/5s 滞回
  const float wa = pa.active ? pa.voltage * pa.current : 0.0f;
  const float wc = pc.active ? pc.voltage * pc.current : 0.0f;
  const int cand = (wa >= wc) ? 0 : 1;
  if (cand == c.shown) {
    c.pending = -1;
    return;
  }
  const float cp = (cand == 0) ? wa : wc;
  const float sp = (c.shown == 0) ? wa : wc;
  const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000ULL);
  if (cp >= sp * 1.3f + 0.05f) {
    if (c.pending == cand) {
      if (now - c.pending_ms > 5000) {
        c.shown = cand;
        c.pending = -1;
      }
    } else {
      c.pending = cand;
      c.pending_ms = now;
    }
  } else {
    c.pending = -1;
  }
}

void card_refresh(int r, const meas::Snapshot& s) {
  Card& c = s_card[r];
  const RouteStyle& st = kStyle[r];
  const meas::Port& pa = s.ports[r];
  const meas::Port& pc = s.ports[4 + r];
  route_select(r, pa, pc, c);

  const meas::Port& sel = (c.shown == 0) ? pa : pc;
  const bool off = !sel.present || !sel.active;
  char buf[16];

  // 样式分两级失效：
  //   off 变 -> 整卡底色/功率颜色（此时整卡重绘是应该的）
  //   shown 变 -> 只改 A/C 胶囊、状态点、协议色；不再重设整卡底色，
  //               否则 shown 每隔几秒翻一次就整卡闪一次（P3 整片刷新的主因）。
  const bool dirty_off = (c.styled_off != (int8_t)off);
  const bool dirty_shown = (c.styled_shown != (int8_t)c.shown);
  if (dirty_off || dirty_shown) {
    c.styled_off = (int8_t)off;
    c.styled_shown = (int8_t)c.shown;
    // 芯片胶囊：选中 = 路主色白字，另一个 = #F5EAEE/#B4A2AB；未启用整卡灰
    for (int k = 0; k < 2; ++k) {
      const bool is_sel = (k == c.shown);
      uint32_t bg, tx;
      if (off) {
        bg = 0xAEB9CB;
        tx = 0xFFFFFF;
      } else if (is_sel) {
        bg = st.main;
        tx = 0xFFFFFF;
      } else {
        bg = 0xF5EAEE;
        tx = 0xB4A2AB;
      }
      lv_obj_set_style_bg_color(c.chip[k], lv_color_hex(bg), 0);
      lv_obj_set_style_text_color(lv_obj_get_child(c.chip[k], 0), lv_color_hex(tx), 0);
    }
    lv_obj_set_style_bg_color(c.dot, lv_color_hex(off ? 0xAAB5C5 : 0x23C976), 0);
    lv_obj_set_style_text_color(c.proto, lv_color_hex(off ? 0x73839A : 0x188953), 0);
  }
  if (dirty_off) {
    lv_obj_set_style_bg_color(c.root, lv_color_hex(off ? 0xFAFBFD : 0xFFFFFF), 0);
    lv_obj_set_style_text_color(c.pw, lv_color_hex(off ? 0xAEB9CB : st.main), 0);
  }

  // 状态点 + 协议行
  if (off) {
    snprintf(buf, sizeof(buf), "未启用");
  } else {
    const uint8_t pid = s.proto[r];
    const char* pn = (pid == 0 || pid == 0xFF) ? "-" : proto_name(pid);
    snprintf(buf, sizeof(buf), "%s · %s 口", pn, c.shown == 0 ? "A" : "C");
  }
  set_text(c.proto_s, sizeof(c.proto_s), c.proto, buf);

  // 功率 / 电压 / 电流（禁用态按规格置灰置零）
  if (off) snprintf(buf, sizeof(buf), "--");
  else snprintf(buf, sizeof(buf), "%.1f", sel.voltage * sel.current);
  set_text(c.pw_s, sizeof(c.pw_s), c.pw, buf);
  if (off) snprintf(buf, sizeof(buf), "0.0");
  else snprintf(buf, sizeof(buf), "%.1f", sel.voltage);
  set_text(c.v_s, sizeof(c.v_s), c.v, buf);
  if (off) snprintf(buf, sizeof(buf), "0.00");
  else snprintf(buf, sizeof(buf), "%.2f", sel.current);
  set_text(c.i_s, sizeof(c.i_s), c.i, buf);

  // 进度条（展示口功率 / 140）
  const int pct = off ? 0 : (int)((sel.voltage * sel.current) * 100 / 140.0f);
  if (pct != c.pct) {
    c.pct = pct;
    lv_obj_set_width(c.fill, 197 * (pct > 100 ? 100 : pct) / 100);
  }
}

void refresh() {
  const meas::Snapshot s = meas::snapshot();  // 副本（临界区保护）
  char buf[16];
  // 顶栏（与页 2 同源）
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

  for (int r = 0; r < 4; ++r) card_refresh(r, s);
}

}  // namespace

void begin() {
  s_scr3 = lv_obj_create(nullptr);
  lv_obj_set_style_pad_all(s_scr3, 0, 0);
  lv_obj_set_style_border_width(s_scr3, 0, 0);
  lv_obj_clear_flag(s_scr3, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_set_style_bg_color(s_scr3, lv_color_hex(0xFFE7EE), 0);
  lv_obj_set_style_bg_opa(s_scr3, LV_OPA_COVER, 0);
  lv_obj_t* bg = lv_image_create(s_scr3);
  lv_image_set_src(bg, &kGradBgImg);
  lv_image_set_inner_align(bg, LV_IMAGE_ALIGN_TILE);
  lv_obj_set_pos(bg, 0, 0);
  lv_obj_set_size(bg, kW, 376);
  lv_obj_move_background(bg);

  // 顶栏（与页 2 同构，五项）
  lv_obj_t* bar = lv_obj_create(s_scr3);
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
  // 第 5 项：时间（兔子圆底）
  lv_obj_t* it4 = top_item(bar, 4, 0xFFE5EF, nullptr, &font_p2_30, &font_p2_22u, "", &s_top_time);
  lv_obj_set_style_text_color(s_top_time, lv_color_hex(0xCF4C86), 0);
  lv_obj_set_style_margin_top(s_top_time, 12, 0);  // 时间 30px 比数值 32px 基线高 2px，单独压回对齐
  lv_obj_t* d5 = lv_obj_get_child(it4, 0);
  lv_obj_t* bn = lv_image_create(d5);
  lv_image_set_src(bn, &ic_bunny);
  lv_obj_set_size(bn, 28, 28);
  lv_obj_center(bn);

  // 四张路卡
  for (int r = 0; r < 4; ++r) card_build(r);

  // 页签点：4 页，第 3 个（当前页）宽 26 色 #FF5D98
  for (int i = 0; i < 4; ++i) {
    lv_obj_t* d = lv_obj_create(s_scr3);
    lv_obj_set_size(d, 16, 6);
    s_dots[i] = d;
    lv_obj_set_style_radius(d, 3, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(d, 0, 0);
    lv_obj_clear_flag(d, LV_OBJ_FLAG_SCROLLABLE);
  }
  set_dot_active(2);  // 默认顺序 P3=四路

  refresh();
}

void tick() {
  if (s_scr3 == nullptr || lv_screen_active() != s_scr3) return;
  refresh();
}

lv_obj_t* screen() { return s_scr3; }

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

}  // namespace page3