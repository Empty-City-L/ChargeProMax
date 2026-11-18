// ============================================================================
//  time_page.cpp — 时间页 UI（规格 esp32-time-page-ui-spec.md · 横屏 960×376 · 浅色 A）
//
//  严格遵守规格：不加外壳装饰、不用模糊/发光/多层阴影、深色不做默认、
//  时间固定按北京时间（UTC+8）计算、页面左右滑动 + 底部页签点。
//  坐标全部来自规格 §4（与 preview.html 逐项核对）。
// ============================================================================
#include "time_page.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <initializer_list>

#include "lvgl.h"

#include "app_time.h"
#include "cards.h"
#include "grad_bg.h"
#include "web_admin.h"

LV_FONT_DECLARE(font_time_132)
LV_FONT_DECLARE(font_big_52)
LV_FONT_DECLARE(font_ui_24)
LV_FONT_DECLARE(font_ui_19)
LV_FONT_DECLARE(font_ui_18)
LV_FONT_DECLARE(font_ui_16)
LV_FONT_DECLARE(font_msg_22)
LV_FONT_DECLARE(font_msg_26)
LV_FONT_DECLARE(font_msg_28)
LV_FONT_DECLARE(font_msg_30)
LV_FONT_DECLARE(font_msg_36)

// ---- 设计令牌（§3 + preview.html 定值）----
#define C_PRIMARY 0x4A2C38   // textPrimary
#define C_SECONDARY 0x8F7C84 // textSecondary
#define C_SUB 0x5C3E49       // 副行 85%
#define C_ACCENT 0xFF6B9A
#define C_ACCENT_SOFT 0xFF9EC0
#define C_CARD_BORDER 0xFFD9E3
#define C_TRACK 0xFFE0E9
#define C_OK 0x4ECB8F
#define C_DOT_ON 0x6D4F5A    // 75%
#define C_DOT_OFF 0xD9C3CB   // 22%
#define C_BAT 0x9B7D88       // 电池描边/填充（55% 按右侧背景合成定值）
#define C_WHITE 0xFFFFFF


namespace {
lv_obj_t* s_scr = nullptr;
lv_obj_t* s_dot_sync = nullptr;
lv_obj_t* s_lbl_sync = nullptr;
lv_obj_t* s_lbl_hh = nullptr;
lv_obj_t* s_lbl_sub = nullptr;
lv_obj_t* s_dots[3] = {};

// 一张卡片面板 = 两套版式（天数卡片 / 留言卡片），同一时刻只显示其中一套。
// 两套都按 V79 之前的原样坐标摆，所以"样式跟原来一样"，只是内容可切换。
struct PanelUi {
  int32_t inner_w = 0;
  // 天数版式（原第 1 张）
  lv_obj_t* d_title = nullptr;
  lv_obj_t* d_num = nullptr;
  lv_obj_t* d_unit = nullptr;
  lv_obj_t* d_track = nullptr;
  lv_obj_t* d_bar = nullptr;
  lv_obj_t* d_note = nullptr;
  // 留言版式（原第 2 张）
  lv_obj_t* m_title = nullptr;
  lv_obj_t* m_body = nullptr;
  lv_obj_t* m_meta = nullptr;
  int shown = -1;  // 0=天数，1=留言
};
PanelUi s_p1;  // 第 1 卡片（x=418）
PanelUi s_p2;  // 留言面板（x=680）

// 只在文本真的变了时才重设（LVGL 脏区越小越好，1Hz 也不能整页重画）
void set_lbl(lv_obj_t* lbl, const char* txt) {
  if (!lbl || !txt) return;
  if (strcmp(lv_label_get_text(lbl), txt) == 0) return;
  lv_label_set_text(lbl, txt);
}

// 纪念日 → "北京日序号"（和 cards 的 date_days 同一坐标系）；没设置用占位 2024-05-20
int32_t ann_days() {
  const int64_t ann = web_admin::couple_ann_epoch();
  return (int32_t)(ann > 0 ? ann / 86400 : 1716163200LL / 86400);
}

const char* kWeek[7] = {"星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"};

// 北京时间（固定 UTC+8，与设备时区无关，§2.1）
void beijing_now(struct tm* out) {
  const time_t t = (time_t)(app_time::epoch_sec_now() + 8LL * 3600);
  gmtime_r(&t, out);
}

void update_dots(int) {}  // V77：底部导航条已删除

void pager_scroll_cb(lv_event_t* e) {
  lv_obj_t* pager = (lv_obj_t*)lv_event_get_target(e);
  update_dots((int)((lv_obj_get_scroll_x(pager) + 480) / 960));
}

lv_obj_t* mk_obj(lv_obj_t* parent, int32_t w, int32_t h) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_border_width(o, 0, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
  lv_obj_set_style_radius(o, 0, 0);
  lv_obj_set_style_pad_all(o, 0, 0);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

lv_obj_t* mk_label(lv_obj_t* parent, const lv_font_t* font, uint32_t color) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  return l;
}

// 切到某套版式（另一套整组隐藏，LVGL 不再绘制它们）
void show_mode(PanelUi& u, int mode) {
  if (u.shown == mode) return;
  u.shown = mode;
  const bool days = (mode == 0);
  for (lv_obj_t* o : {u.d_title, u.d_num, u.d_unit, u.d_track, u.d_note}) {
    if (days) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
  }
  for (lv_obj_t* o : {u.m_title, u.m_body, u.m_meta}) {
    if (days) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
  }
}

// 一张面板该显示什么：天数版式 or 留言版式（样式沿用原来的两张卡片）
void render_panel(PanelUi& u, const cards::Panel& p, int64_t now) {
  char num[20], note[56], title[32], buf[64];
  const int32_t ann = ann_days();
  if (!cards::want_message(p, now)) {
    // 天数版式：纪念日 / 自定义日期；算不出来就退回纪念日
    if (!cards::days_text(p, now, ann, num, sizeof(num), note, sizeof(note))) {
      if (!cards::format_days_from(ann, now, num, sizeof(num), note, sizeof(note))) {
        strlcpy(num, "0", sizeof(num));
        strlcpy(note, "时间未校准", sizeof(note));
      }
    }
    cards::panel_title(p, now, title, sizeof(title));
    show_mode(u, 0);
    set_lbl(u.d_title, title);
    set_lbl(u.d_num, num);
    set_lbl(u.d_note, note);
    long d = strtol(num, nullptr, 10);
    if (d < 0) d = 0;
    lv_obj_set_width(u.d_bar, (int32_t)(d % 100) * u.inner_w / 100);
    return;
  }
  // 留言版式（标题同样可以自定义）
  const char* msg = web_admin::couple_msg();
  cards::panel_title(p, now, title, sizeof(title));
  show_mode(u, 1);
  set_lbl(u.m_title, title);
  set_lbl(u.m_body, msg && msg[0] ? msg : "今天也要一起吃饭");
  snprintf(buf, sizeof(buf), "来自手机 · %s", web_admin::couple_msg_time());
  set_lbl(u.m_meta, buf);
}

// 在一张卡片里建好两套版式（坐标与原 V79 完全一致），init_mode 决定先显示哪套
// 首页留言字号：0=默认 30，可选 22/26/30/36（26 那份字库本来就被标题用着，不额外占空间）
const lv_font_t* msg_font_for(int px) {
  switch (px) {
    case 22: return &font_msg_22;
    case 26: return &font_msg_26;
    case 36: return &font_msg_36;
    default: return &font_msg_30;
  }
}

void msg_font_apply(lv_obj_t* lbl) {
  if (!lbl) return;
  const int px = web_admin::couple_msg_px();
  lv_obj_set_style_text_font(lbl, msg_font_for(px), 0);
}

void build_panel(PanelUi& u, lv_obj_t* card, int32_t inner_w, int init_mode) {
  u.inner_w = inner_w;

  // 天数版式（原第 1 张）
  u.d_title = mk_label(card, &font_msg_26, C_SECONDARY);
  lv_obj_set_width(u.d_title, inner_w);
  lv_obj_set_pos(u.d_title, 0, 10);
  lv_obj_set_style_text_align(u.d_title, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(u.d_title, "在一起");

  lv_obj_t* row = mk_obj(card, inner_w, LV_SIZE_CONTENT);
  lv_obj_set_pos(row, 0, 74);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_START);
  u.d_num = mk_label(row, &font_big_52, C_ACCENT);
  lv_label_set_text(u.d_num, "0");
  u.d_unit = mk_label(row, &font_big_52, C_PRIMARY);
  lv_obj_set_style_margin_left(u.d_unit, 8, 0);
  lv_label_set_text(u.d_unit, "天");

  u.d_track = mk_obj(card, inner_w, 8);
  lv_obj_set_pos(u.d_track, 0, 148);
  lv_obj_set_style_radius(u.d_track, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(u.d_track, lv_color_hex(C_TRACK), 0);
  lv_obj_set_style_bg_opa(u.d_track, LV_OPA_COVER, 0);
  u.d_bar = lv_obj_create(u.d_track);
  lv_obj_set_size(u.d_bar, 0, 8);
  lv_obj_set_pos(u.d_bar, 0, 0);
  lv_obj_set_style_radius(u.d_bar, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(u.d_bar, lv_color_hex(C_ACCENT_SOFT), 0);
  lv_obj_set_style_bg_grad_color(u.d_bar, lv_color_hex(C_ACCENT), 0);
  lv_obj_set_style_bg_grad_dir(u.d_bar, LV_GRAD_DIR_HOR, 0);
  lv_obj_set_style_bg_opa(u.d_bar, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(u.d_bar, 0, 0);

  u.d_note = mk_label(card, &font_msg_22, C_SECONDARY);
  lv_obj_set_width(u.d_note, inner_w);
  lv_obj_set_pos(u.d_note, 0, 180);
  lv_obj_set_style_text_align(u.d_note, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(u.d_note, "距-天还有-天");

  // 留言版式（原第 2 张）
  u.m_title = mk_label(card, &font_msg_26, C_SECONDARY);
  lv_obj_set_pos(u.m_title, 0, 0);
  lv_label_set_text(u.m_title, "留言");

  u.m_body = mk_label(card, &font_msg_30, C_PRIMARY);
  msg_font_apply(u.m_body);   // 用户可能设过留言字号（22/26/30/36）
  lv_obj_set_width(u.m_body, inner_w);
  lv_obj_set_height(u.m_body, 150);
  lv_obj_set_pos(u.m_body, 0, 44);
  lv_obj_set_style_text_line_space(u.m_body, 11, 0);
  lv_label_set_long_mode(u.m_body, LV_LABEL_LONG_WRAP);
  lv_label_set_text(u.m_body, "今天也要一起吃饭");

  u.m_meta = mk_label(card, &font_ui_16, C_SECONDARY);
  lv_obj_set_width(u.m_meta, inner_w);
  lv_obj_set_pos(u.m_meta, 0, 206);
  lv_obj_set_style_text_align(u.m_meta, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_text(u.m_meta, "来自手机 · --:--");

  show_mode(u, init_mode);
}

// ---- 1Hz：只动变化的 label（§6 刷新要求）----
void tick_cb(lv_timer_t*) {
  static int s_cnt = 0;
  if (++s_cnt % 10 == 0) {  // §8.6：静止页性能记录
    printf("[ui] lv idle %d%%\n", (int)lv_timer_get_idle());
  }
  struct tm lt;
  beijing_now(&lt);

  char buf[64];
  snprintf(buf, sizeof(buf), "%02d:%02d", lt.tm_hour, lt.tm_min);
  if (strcmp(buf, lv_label_get_text(s_lbl_hh)) != 0) lv_label_set_text(s_lbl_hh, buf);

  snprintf(buf, sizeof(buf), "%02d 秒 · %d月%d日 %s", lt.tm_sec, lt.tm_mon + 1,
           lt.tm_mday, kWeek[lt.tm_wday]);
  if (strcmp(buf, lv_label_get_text(s_lbl_sub)) != 0) lv_label_set_text(s_lbl_sub, buf);
  // 网页改了留言字号就跟着换（比较一个 int，几乎零成本）
  static int s_px_applied = -1;
  const int px_now = web_admin::couple_msg_px();
  if (px_now != s_px_applied) {
    s_px_applied = px_now;
    msg_font_apply(s_p1.m_body);
    msg_font_apply(s_p2.m_body);
    printf("ui: 留言字号 -> %dpx\n", px_now ? px_now : 30);
  }

  const bool synced = web_admin::sntp_synced();
  const char* st = synced ? "已同步" : "未同步";
  if (strcmp(st, lv_label_get_text(s_lbl_sync)) != 0) {
    lv_label_set_text(s_lbl_sync, st);
    lv_obj_set_style_bg_color(s_dot_sync, lv_color_hex(synced ? C_OK : C_DOT_OFF), 0);
  }

  // 两张面板：跨天、留言/纪念日/配置变化、轮换翻转，都在 1Hz 里收敛
  // （set_lbl 只在文本不同时才写，不会每秒制造脏区）
  const int64_t now = app_time::epoch_sec_now();
  const cards::Cfg cf = cards::cfg();
  render_panel(s_p1, cf.c1, now);
  render_panel(s_p2, cf.mg, now);
}

}  // namespace

namespace time_page {

void begin() {
  s_scr = lv_screen_active();
  lv_obj_set_style_pad_all(s_scr, 0, 0);
  lv_obj_set_style_border_width(s_scr, 0, 0);
  lv_obj_set_style_radius(s_scr, 0, 0);
  lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

  // 屏幕三段渐变（§3，90° 横向）—— 用 960x1 渐变图 TILE 平铺铺底。
  // 不用 lv_grad_dsc_t：LV_USE_DRAW_SW_COMPLEX_GRADIENTS 未开，多段渐变渲染成竖条纹（实测）。
  lv_obj_set_style_bg_color(s_scr, lv_color_hex(0xFFE7EE), 0);
  lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
  lv_obj_t* bg = lv_image_create(s_scr);
  lv_image_set_src(bg, &kGradBgImg);
  lv_image_set_inner_align(bg, LV_IMAGE_ALIGN_TILE);
  lv_obj_set_pos(bg, 0, 0);
  lv_obj_set_size(bg, 960, 376);
  lv_obj_move_background(bg);

  // ---- 左右滑动容器 + 3 页（§2.4）----
  lv_obj_t* pager = lv_obj_create(s_scr);
  lv_obj_set_size(pager, 960, 376);
  lv_obj_set_pos(pager, 0, 0);
  lv_obj_set_style_border_width(pager, 0, 0);
  lv_obj_set_style_bg_opa(pager, LV_OPA_TRANSP, 0);
  lv_obj_set_style_pad_all(pager, 0, 0);
  lv_obj_set_flex_flow(pager, LV_FLEX_FLOW_ROW);
  lv_obj_set_scroll_snap_x(pager, LV_SCROLL_SNAP_CENTER);
  lv_obj_set_scrollbar_mode(pager, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_scroll_dir(pager, LV_DIR_HOR);
  lv_obj_add_event_cb(pager, pager_scroll_cb, LV_EVENT_SCROLL, nullptr);

  lv_obj_t* pages[3];
  for (int i = 0; i < 3; ++i) {
    pages[i] = lv_obj_create(pager);
    lv_obj_set_size(pages[i], 960, 376);
    lv_obj_set_style_border_width(pages[i], 0, 0);
    lv_obj_set_style_bg_opa(pages[i], LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(pages[i], 0, 0);
    lv_obj_clear_flag(pages[i], LV_OBJ_FLAG_SCROLLABLE);
  }
  lv_obj_t* p1 = pages[0];

  // ---- §4-1 状态行·左：同步点 + 已同步 ----
  s_dot_sync = mk_obj(p1, 11, 11);
  lv_obj_set_pos(s_dot_sync, 26, 34);
  lv_obj_set_style_radius(s_dot_sync, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(s_dot_sync, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(s_dot_sync, lv_color_hex(C_DOT_OFF), 0);

  s_lbl_sync = mk_label(p1, &font_ui_19, C_PRIMARY);
  lv_obj_set_pos(s_lbl_sync, 45, 27);
  lv_label_set_text(s_lbl_sync, "未同步");

  // ---- §4-2 状态行·右：电量显示整体去掉（用户要求；硬件无电量计，后续接了再上）----

  // ---- §4-3 时间块（370×267，内容垂直居中）----
  lv_obj_t* tblock = lv_obj_create(p1);
  lv_obj_set_size(tblock, 370, 267);
  lv_obj_set_pos(tblock, 26, 62);  // V79：用户要求第 1 页卡片再往上抬一点
  lv_obj_set_style_border_width(tblock, 0, 0);
  lv_obj_set_style_bg_opa(tblock, LV_OPA_TRANSP, 0);
  lv_obj_set_style_pad_all(tblock, 0, 0);
  lv_obj_set_flex_flow(tblock, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(tblock, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(tblock, LV_OBJ_FLAG_SCROLLABLE);

  s_lbl_hh = mk_label(tblock, &font_time_132, C_PRIMARY);
  lv_obj_set_style_text_letter_space(s_lbl_hh, -4, 0);
  lv_label_set_text(s_lbl_hh, "00:00");

  s_lbl_sub = mk_label(tblock, &font_ui_24, C_SUB);
  lv_obj_set_style_margin_top(s_lbl_sub, 12, 0);
  lv_label_set_text(s_lbl_sub, "00 秒 · -");

  // ---- 卡片公共样式（绝对定位，子元素手动摆位）----
  auto mk_card = [&](int x, int w) {
    lv_obj_t* c = lv_obj_create(p1);
    lv_obj_set_size(c, w, 267);
    lv_obj_set_pos(c, x, 62);  // V79：用户要求第 1 页卡片再往上抬一点
    lv_obj_set_style_radius(c, 26, 0);
    lv_obj_set_style_bg_color(c, lv_color_hex(C_WHITE), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_border_color(c, lv_color_hex(C_CARD_BORDER), 0);
    lv_obj_set_style_pad_hor(c, 20, 0);
    lv_obj_set_style_pad_ver(c, 18, 0);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    return c;
  };

  // ---- 两张卡片面板：同一套组件（天数版式 + 留言版式），内容可各自切换 ----
  // 坐标沿用 V79 的原样：卡片 240/254 宽、y=62、圆角 26、内边距 20/18。
  lv_obj_t* card1 = mk_card(418, 240);
  build_panel(s_p1, card1, 200, 0);  // 第 1 卡片：默认天数版式
  lv_obj_t* card2 = mk_card(680, 254);
  build_panel(s_p2, card2, 214, 1);  // 留言面板：默认留言版式

  // V77：底部导航条（3 个页签点）已按用户要求删除。
  lv_timer_t* tmr = lv_timer_create(tick_cb, 1000, nullptr);
  tick_cb(tmr);
}

}  // namespace time_page