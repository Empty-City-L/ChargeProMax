// ============================================================================
//  time_page.cpp — 时间页 UI（规格 esp32-time-page-ui-spec.md · 横屏 960×376 · 浅色 A）
//
//  严格遵守规格：不加外壳装饰、不用模糊/发光/多层阴影、深色不做默认、
//  时间固定按北京时间（UTC+8）计算、页面左右滑动 + 底部页签点。
//  坐标全部来自规格 §4（与 preview.html 逐项核对）。
// ============================================================================
#include "time_page.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "lvgl.h"

#include "app_time.h"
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
lv_obj_t* s_lbl_days = nullptr;
lv_obj_t* s_bar_fill = nullptr;
lv_obj_t* s_lbl_note = nullptr;
lv_obj_t* s_lbl_msg = nullptr;
lv_obj_t* s_lbl_meta = nullptr;
lv_obj_t* s_dots[3] = {};
int s_last_yday = -1;
char s_last_msg[128] = "";
int64_t s_last_ann = -1;  // 上次渲染的纪念日 epoch（变了才重算天数卡片）

const char* kWeek[7] = {"星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"};

// 北京时间（固定 UTC+8，与设备时区无关，§2.1）
void beijing_now(struct tm* out) {
  const time_t t = (time_t)(app_time::epoch_sec_now() + 8LL * 3600);
  gmtime_r(&t, out);
}

// 纪念日：web 配置优先，默认占位 2024-05-20 UTC（上线前换真实日期，§5）
int64_t ann_epoch() {
  const int64_t ann = web_admin::couple_ann_epoch();
  return ann > 0 ? ann : 1716163200LL;
}

void update_dots(int page) {
  const int p = page < 0 ? 0 : (page > 2 ? 2 : page);
  for (int i = 0; i < 3; ++i) {
    const bool on = (i == p);
    lv_obj_set_size(s_dots[i], on ? 26 : 16, 6);
    lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(on ? 0xFF5D98 : 0xE7C9D9), 0);
  }
}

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

  const bool synced = web_admin::sntp_synced();
  const char* st = synced ? "已同步" : "未同步";
  if (strcmp(st, lv_label_get_text(s_lbl_sync)) != 0) {
    lv_label_set_text(s_lbl_sync, st);
    lv_obj_set_style_bg_color(s_dot_sync, lv_color_hex(synced ? C_OK : C_DOT_OFF), 0);
  }

  // 跨天 / 留言变化 / 纪念日变化 才重算纪念日卡片（网页改纪念日立即生效）
  const char* msg = web_admin::couple_msg();
  const int64_t ann = web_admin::couple_ann_epoch();
  if (lt.tm_yday != s_last_yday || strcmp(msg, s_last_msg) != 0 || ann != s_last_ann) {
    s_last_ann = ann;
    s_last_yday = lt.tm_yday;
    strlcpy(s_last_msg, msg, sizeof(s_last_msg));

    const int64_t now8 = app_time::epoch_sec_now() + 8LL * 3600;
    const int64_t mid_utc = (now8 / 86400) * 86400 - 8LL * 3600;  // 北京今日零点(UTC)
    const long days = (long)((mid_utc - ann_epoch()) / 86400) + 1;
    const long target = (days / 100 + 1) * 100;

    snprintf(buf, sizeof(buf), "%ld", days);
    lv_label_set_text(s_lbl_days, buf);
    lv_obj_set_width(s_bar_fill, (int32_t)((days % 100) * 200 / 100));
    snprintf(buf, sizeof(buf), "距%ld天还有%ld天", target, target - days);
    lv_label_set_text(s_lbl_note, buf);

    lv_label_set_text(s_lbl_msg, msg);
    snprintf(buf, sizeof(buf), "来自手机 · %s", web_admin::couple_msg_time());
    lv_label_set_text(s_lbl_meta, buf);
  }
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
  lv_obj_set_pos(tblock, 26, 58);  // 与卡片同步上移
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
    lv_obj_set_pos(c, x, 58);  // 用户：卡片整体上移一点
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

  // ---- §4-4 卡片1「在一起」：标签在上方居中（加大），主体居中 ----
  lv_obj_t* card1 = mk_card(418, 240);
  lv_obj_t* k1 = mk_label(card1, &font_msg_26, C_SECONDARY);
  lv_obj_set_width(k1, 200);
  lv_obj_set_pos(k1, 0, 10);  // 用户：再往下移一点
  lv_obj_set_style_text_align(k1, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(k1, "在一起");

  lv_obj_t* big_row = lv_obj_create(card1);
  lv_obj_set_size(big_row, 200, LV_SIZE_CONTENT);
  lv_obj_set_pos(big_row, 0, 74);
  lv_obj_set_style_border_width(big_row, 0, 0);
  lv_obj_set_style_bg_opa(big_row, LV_OPA_TRANSP, 0);
  lv_obj_set_style_pad_all(big_row, 0, 0);
  lv_obj_set_flex_flow(big_row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(big_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_START);  // 数字+天 水平居中
  lv_obj_clear_flag(big_row, LV_OBJ_FLAG_SCROLLABLE);
  s_lbl_days = mk_label(big_row, &font_big_52, C_ACCENT);
  lv_label_set_text(s_lbl_days, "0");
  lv_obj_t* unit = mk_label(big_row, &font_big_52, C_PRIMARY);
  lv_obj_set_style_margin_left(unit, 8, 0);
  lv_label_set_text(unit, "天");

  lv_obj_t* track = lv_obj_create(card1);  // §4-4c/4d
  lv_obj_set_size(track, 200, 8);
  lv_obj_set_pos(track, 0, 148);
  lv_obj_set_style_radius(track, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(track, lv_color_hex(C_TRACK), 0);
  lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(track, 0, 0);
  lv_obj_set_style_pad_all(track, 0, 0);
  lv_obj_clear_flag(track, LV_OBJ_FLAG_SCROLLABLE);
  s_bar_fill = lv_obj_create(track);
  lv_obj_set_size(s_bar_fill, 0, 8);
  lv_obj_set_pos(s_bar_fill, 0, 0);
  lv_obj_set_style_radius(s_bar_fill, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(s_bar_fill, lv_color_hex(C_ACCENT_SOFT), 0);
  lv_obj_set_style_bg_grad_color(s_bar_fill, lv_color_hex(C_ACCENT), 0);
  lv_obj_set_style_bg_grad_dir(s_bar_fill, LV_GRAD_DIR_HOR, 0);
  lv_obj_set_style_bg_opa(s_bar_fill, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(s_bar_fill, 0, 0);

  s_lbl_note = mk_label(card1, &font_msg_22, C_SECONDARY);  // 用户：加大
  lv_obj_set_width(s_lbl_note, 200);
  lv_obj_set_pos(s_lbl_note, 0, 180);  // 用户：往下挪一点
  lv_obj_set_style_text_align(s_lbl_note, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(s_lbl_note, "距-天还有-天");

  // ---- §4-5 卡片2「留言」：标签左上角（加大），正文加大，来源右下角 ----
  lv_obj_t* card2 = mk_card(680, 254);
  lv_obj_t* k2 = mk_label(card2, &font_msg_26, C_SECONDARY);
  lv_obj_set_pos(k2, 0, 0);
  lv_label_set_text(k2, "留言");

  s_lbl_msg = lv_label_create(card2);  // 30px 全量字库，2 行裁剪
  lv_obj_set_width(s_lbl_msg, 214);
  lv_obj_set_height(s_lbl_msg, 90);
  lv_obj_set_pos(s_lbl_msg, 0, 44);
  lv_obj_set_style_text_font(s_lbl_msg, &font_msg_30, 0);
  lv_obj_set_style_text_color(s_lbl_msg, lv_color_hex(C_PRIMARY), 0);
  lv_obj_set_style_text_line_space(s_lbl_msg, 11, 0);  // 行高 ~1.35
  lv_label_set_long_mode(s_lbl_msg, LV_LABEL_LONG_WRAP);
  lv_label_set_text(s_lbl_msg, "今天也要一起吃饭");

  s_lbl_meta = mk_label(card2, &font_ui_16, C_SECONDARY);
  lv_obj_set_width(s_lbl_meta, 214);
  lv_obj_set_pos(s_lbl_meta, 0, 206);
  lv_obj_set_style_text_align(s_lbl_meta, LV_TEXT_ALIGN_RIGHT, 0);  // 来源右下角
  lv_label_set_text(s_lbl_meta, "来自手机 · --:--");

  // ---- §4-6 页签指示点 ×3（样式与页 2/页 3 统一：16×6，激活 26 #FF5D98）----
  lv_obj_t* dots = mk_obj(s_scr, 94, 6);
  lv_obj_set_pos(dots, 433, 358);
  lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(dots, 7, 0);  // 间距 7
  lv_obj_set_flex_align(dots, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  for (int i = 0; i < 3; ++i) {
    s_dots[i] = lv_obj_create(dots);
    lv_obj_set_size(s_dots[i], i == 0 ? 26 : 16, 6);
    lv_obj_set_style_radius(s_dots[i], 3, 0);
    lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(i == 0 ? 0xFF5D98 : 0xE7C9D9), 0);
    lv_obj_set_style_bg_opa(s_dots[i], LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_dots[i], 0, 0);
  }

  update_dots(0);
  lv_timer_t* tmr = lv_timer_create(tick_cb, 1000, nullptr);
  tick_cb(tmr);
}

}  // namespace time_page