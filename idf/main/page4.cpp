// page4.cpp — 第 4 页：时间 + 当前天气 + 三天预报
//
// 设计事实来源：交接包 20261025/预览/page3_天气_预览.html（960×376 1:1）。
// 数据：weather 模块（心知免费版 now + daily 3 天）；无数据/失败显示 --，保留旧数据。
// 刷新：时间每一分钟一格，天气只在拉取成功（seq 变化）时逐字段改。
#include "page4.h"

#include <stdio.h>
#include <string.h>

#include "app_time.h"
#include "lvgl.h"
#include "p2_assets.h"
#include "p4_assets.h"
#include "grad_bg.h"
#include "weather.h"

LV_FONT_DECLARE(font_p4_92)
LV_FONT_DECLARE(font_p4_40)
LV_FONT_DECLARE(font_p4_34)
LV_FONT_DECLARE(font_p4_32)
LV_FONT_DECLARE(font_p4_26)
LV_FONT_DECLARE(font_p4_20)
LV_FONT_DECLARE(font_p3_68)
LV_FONT_DECLARE(font_msg_30)


namespace page4 {
namespace {

constexpr int kW = 960, kH = 376;
constexpr uint32_t C_TEXT = 0x28476E;
constexpr uint32_t C_MUT = 0x7B8DA8;
constexpr uint32_t C_ACC = 0xFF6B9A;
constexpr uint32_t C_WEAK = 0x9BADC4;
constexpr uint32_t C_SEP = 0xEADFE8;

lv_obj_t* s_scr = nullptr;
lv_obj_t* s_dots[4] = {};  // 四页位置点（按当前顺序高亮）

// ---- 时间卡 ----
lv_obj_t* s_time;
lv_obj_t* s_date;

// ---- 当前天气卡 ----
lv_obj_t* s_now_bg;
lv_obj_t* s_now_icon;
lv_obj_t* s_now_temp;
lv_obj_t* s_now_cond;
lv_obj_t* s_city;
lv_obj_t* s_today;
lv_obj_t* s_hum;
lv_obj_t* s_wind;
lv_obj_t* s_upd;

// ---- 三天预报 ----
struct Fc {
  lv_obj_t* bg;
  lv_obj_t* icon;
  lv_obj_t* cond;
  lv_obj_t* hi;
  lv_obj_t* lo;
  lv_obj_t* date;
};
Fc s_fc[3];

// ---- 缓存（只在内容变化时改写 label，避免无谓重绘）----
int s_last_min = -1;
int s_last_yday = -1;
uint32_t s_last_seq = 0xFFFFFFFF;
int s_last_icon[4] = {-1, -1, -1, -1};
char c_time[8], c_date[32], c_temp[8], c_cond[24], c_city[32], c_today[24],
    c_hum[16], c_wind[16], c_upd[12];
char c_fday[3][12], c_fdate[3][8], c_fcond[3][24], c_fhi[3][8], c_flo[3][8];

const char* const kWeek[7] = {"日", "一", "二", "三", "四", "五", "六"};
const char* const kDayName[3] = {"今天", "明天", "后天"};

struct IconDef {
  const lv_image_dsc_t* big;
  const lv_image_dsc_t* small;
  uint32_t tint;
};
// 顺序：晴 / 多云 / 阴 / 雾霾 / 雨 / 大雨 / 雷阵雨 / 雪
constexpr IconDef kIcon[8] = {
    {&wx_sun_68, &wx_sun_52, 0xFFF0D8},
    {&wx_cloudsun_68, &wx_cloudsun_52, 0xFFF0D8},
    {&wx_cloud_68, &wx_cloud_52, 0xEADFE8},
    {&wx_fog_68, &wx_fog_52, 0xEADFE8},
    {&wx_rain_68, &wx_rain_52, 0xDCEEFF},
    {&wx_heavy_68, &wx_heavy_52, 0xDCEEFF},
    {&wx_thunder_68, &wx_thunder_52, 0xEEE4FF},
    {&wx_snow_68, &wx_snow_52, 0xEAF4FF},
};

// 按文案分类（心知 code 分日夜两套，不能按数字建表）
int classify(const char* t) {
  if (strstr(t, "雷")) return 6;
  if (strstr(t, "雪") || strstr(t, "雹")) return 7;
  if (strstr(t, "雾") || strstr(t, "霾") || strstr(t, "沙") || strstr(t, "尘")) return 3;
  if (strstr(t, "暴雨") || strstr(t, "大雨") || strstr(t, "中雨")) return 5;
  if (strstr(t, "雨")) return 4;
  if (strstr(t, "阴")) return 2;
  if (strstr(t, "晴")) return strstr(t, "云") ? 1 : 0;
  if (strstr(t, "云")) return 1;
  return 2;
}

lv_obj_t* mk_box(lv_obj_t* parent, int w, int h) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);  // 必须在 set_size 之前：它会清掉已设的宽高
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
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

void set_text(char* cache, size_t n, lv_obj_t* lbl, const char* txt) {
  if (strcmp(cache, txt) != 0) {
    strlcpy(cache, txt, n);
    lv_label_set_text(lbl, txt);
  }
}

lv_obj_t* mk_card(lv_obj_t* parent, int x, int y, int w, int h) {
  lv_obj_t* c = lv_obj_create(parent);
  lv_obj_set_size(c, w, h);
  lv_obj_set_pos(c, x, y);
  lv_obj_set_style_radius(c, 20, 0);
  lv_obj_set_style_bg_color(c, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_style_bg_opa(c, 247, 0);
  lv_obj_set_style_border_width(c, 0, 0);
  lv_obj_set_style_shadow_width(c, 10, 0);
  lv_obj_set_style_shadow_ofs_y(c, 3, 0);
  lv_obj_set_style_shadow_color(c, lv_color_hex(0xD78EAF), 0);
  lv_obj_set_style_shadow_opa(c, 51, 0);
  lv_obj_set_style_pad_all(c, 0, 0);
  lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  return c;
}

lv_obj_t* mk_disc(lv_obj_t* parent, int size, uint32_t tint) {
  lv_obj_t* d = lv_obj_create(parent);
  lv_obj_remove_style_all(d);  // 同上：先清样式再设尺寸
  lv_obj_set_size(d, size, size);
  lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(d, lv_color_hex(tint), 0);
  lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
  lv_obj_clear_flag(d, LV_OBJ_FLAG_SCROLLABLE);
  return d;
}

// 弹性空白：把右侧元素推到右端
lv_obj_t* mk_spacer(lv_obj_t* parent) {
  lv_obj_t* sp = mk_box(parent, 0, 1);
  lv_obj_set_flex_grow(sp, 1);
  return sp;
}

void set_sep(lv_obj_t* sep) {
  lv_obj_remove_style_all(sep);
  lv_obj_set_size(sep, 1, 26);
  lv_obj_set_style_bg_color(sep, lv_color_hex(C_SEP), 0);
  lv_obj_set_style_bg_opa(sep, LV_OPA_COVER, 0);
  lv_obj_clear_flag(sep, LV_OBJ_FLAG_SCROLLABLE);
}

void apply_icon(int slot, int cls) {
  if (cls < 0 || cls > 7) cls = 2;
  if (s_last_icon[slot] == cls) return;
  s_last_icon[slot] = cls;
  const IconDef& d = kIcon[cls];
  if (slot == 0) {
    lv_image_set_src(s_now_icon, d.big);
    lv_obj_set_style_bg_color(s_now_bg, lv_color_hex(d.tint), 0);
  } else {
    lv_image_set_src(s_fc[slot - 1].icon, d.small);
    lv_obj_set_style_bg_color(s_fc[slot - 1].bg, lv_color_hex(d.tint), 0);
  }
}

// ---------------- 构建 ----------------
void build_clock() {
  lv_obj_t* card = mk_card(s_scr, 16, 20, 316, 160);
  lv_obj_t* box = mk_box(card, 284, 136);
  lv_obj_set_pos(box, 16, 14);
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(box, 24, 0);

  s_time = mk_label(box, &font_p4_92, C_TEXT);
  lv_obj_set_style_text_letter_space(s_time, -3, 0);
  lv_obj_set_width(s_time, 284);
  lv_obj_set_height(s_time, 73);
  lv_label_set_long_mode(s_time, LV_LABEL_LONG_CLIP);
  lv_obj_set_style_text_align(s_time, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(s_time, "--:--");
  strlcpy(c_time, "--:--", sizeof(c_time));

  s_date = mk_label(box, &font_p4_32, C_MUT);
  lv_obj_set_width(s_date, 284);
  lv_obj_set_height(s_date, 36);
  lv_label_set_long_mode(s_date, LV_LABEL_LONG_CLIP);
  lv_obj_set_style_text_align(s_date, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(s_date, "时间未同步");
  strlcpy(c_date, "时间未同步", sizeof(c_date));
}

void build_now() {
  lv_obj_t* card = mk_card(s_scr, 348, 20, 596, 160);
  lv_obj_t* box = mk_box(card, 564, 136);
  lv_obj_set_pos(box, 16, 12);
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(box, 10, 0);

  // 第一行
  lv_obj_t* r1 = mk_box(box, 564, 73);
  lv_obj_set_flex_flow(r1, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r1, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(r1, 14, 0);
  lv_obj_set_style_translate_y(r1, -4, 0);  // 温度整体上移一点

  s_now_bg = mk_disc(r1, 68, 0xEADFE8);
  s_now_icon = lv_image_create(s_now_bg);
  lv_image_set_src(s_now_icon, &wx_cloud_68);
  lv_obj_center(s_now_icon);

  lv_obj_t* trow = mk_box(r1, LV_SIZE_CONTENT, 70);
  lv_obj_set_flex_flow(trow, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(trow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(trow, 2, 0);
  s_now_temp = mk_label(trow, &font_p3_68, C_ACC);
  lv_obj_set_width(s_now_temp, LV_SIZE_CONTENT);
  lv_obj_set_height(s_now_temp, 55);
  lv_label_set_long_mode(s_now_temp, LV_LABEL_LONG_CLIP);
  lv_label_set_text(s_now_temp, "--");
  strlcpy(c_temp, "--", sizeof(c_temp));
  lv_obj_t* deg = mk_label(trow, &font_msg_30, C_MUT);
  lv_obj_set_width(deg, 36);
  lv_obj_set_height(deg, 34);
  lv_label_set_text(deg, "℃");
  lv_obj_set_style_margin_bottom(deg, 8, 0);

  s_now_cond = mk_label(r1, &font_p4_34, C_TEXT);
  lv_obj_set_width(s_now_cond, LV_SIZE_CONTENT);
  lv_obj_set_height(s_now_cond, 34);
  lv_label_set_long_mode(s_now_cond, LV_LABEL_LONG_CLIP);
  lv_label_set_text(s_now_cond, "--");
  strlcpy(c_cond, "--", sizeof(c_cond));


  // 第二行
  lv_obj_t* r2 = mk_box(box, 564, 36);
  lv_obj_set_flex_flow(r2, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r2, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(r2, 10, 0);

  s_today = mk_label(r2, &font_p4_32, C_TEXT);
  lv_obj_set_width(s_today, 225);
  lv_obj_set_height(s_today, 36);
  lv_label_set_long_mode(s_today, LV_LABEL_LONG_CLIP);
  lv_label_set_text(s_today, "今日 --");
  strlcpy(c_today, "今日 --", sizeof(c_today));
  lv_obj_t* s1 = mk_box(r2, 1, 26);
  set_sep(s1);

  s_hum = mk_label(r2, &font_p4_32, C_TEXT);
  lv_obj_set_width(s_hum, 155);
  lv_obj_set_height(s_hum, 36);
  lv_label_set_long_mode(s_hum, LV_LABEL_LONG_CLIP);
  lv_label_set_text(s_hum, "湿度 --");
  strlcpy(c_hum, "湿度 --", sizeof(c_hum));
  lv_obj_t* s2 = mk_box(r2, 1, 26);
  set_sep(s2);

  s_wind = mk_label(r2, &font_p4_32, C_TEXT);
  lv_obj_set_width(s_wind, 135);
  lv_obj_set_height(s_wind, 36);
  lv_label_set_long_mode(s_wind, LV_LABEL_LONG_CLIP);
  lv_label_set_text(s_wind, "风 --");
  strlcpy(c_wind, "风 --", sizeof(c_wind));

  // 右上角：城市 + 同步时间（同步时间在城市下面）
  lv_obj_t* rc = mk_box(card, 160, 66);
  lv_obj_set_pos(rc, 420, 12);
  lv_obj_set_flex_flow(rc, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(rc, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_row(rc, 2, 0);

  s_city = mk_label(rc, &font_msg_30, C_MUT);
  lv_obj_set_width(s_city, 160);
  lv_obj_set_height(s_city, 34);
  lv_label_set_long_mode(s_city, LV_LABEL_LONG_CLIP);
  lv_obj_set_style_text_align(s_city, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_text(s_city, "未设置");
  strlcpy(c_city, "未设置", sizeof(c_city));

  s_upd = mk_label(rc, &font_p4_20, C_WEAK);
  lv_obj_set_width(s_upd, 160);
  lv_obj_set_height(s_upd, 15);
  lv_label_set_long_mode(s_upd, LV_LABEL_LONG_CLIP);
  lv_obj_set_style_text_align(s_upd, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_text(s_upd, "· --:--");
  strlcpy(c_upd, "· --:--", sizeof(c_upd));
}

void build_forecast() {
  const int xs[3] = {16, 328, 640};
  const int ws[3] = {303, 303, 304};
  for (int i = 0; i < 3; ++i) {
    Fc& f = s_fc[i];
    lv_obj_t* card = mk_card(s_scr, xs[i], 190, ws[i], 140);
    lv_obj_t* box = mk_box(card, ws[i] - 24, 116);
    lv_obj_set_pos(box, 12, 12);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(box, 10, 0);

    lv_obj_t* head = mk_box(box, ws[i] - 24, 36);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(head, 10, 0);
    lv_obj_t* day = mk_label(head, &font_p4_32, C_TEXT);
    lv_obj_set_width(day, 100);
    lv_obj_set_height(day, 36);
    lv_obj_set_style_text_align(day, LV_TEXT_ALIGN_LEFT, 0);
    lv_label_set_text(day, kDayName[i]);
    mk_spacer(head);
    f.date = mk_label(head, &font_p4_26, C_WEAK);
    lv_obj_set_width(f.date, 80);
    lv_obj_set_height(f.date, 28);
    lv_label_set_long_mode(f.date, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(f.date, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text(f.date, "--");
    strlcpy(c_fdate[i], "--", sizeof(c_fdate[i]));
    strlcpy(c_fday[i], kDayName[i], sizeof(c_fday[i]));

    lv_obj_t* row = mk_box(box, ws[i] - 24, 52);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 4, 0);

    f.bg = mk_disc(row, 52, 0xFFF0D8);
    f.icon = lv_image_create(f.bg);
    lv_image_set_src(f.icon, &wx_cloudsun_52);
    lv_obj_center(f.icon);

    f.cond = mk_label(row, &font_p4_26, C_MUT);
    lv_obj_set_width(f.cond, 78);
    lv_obj_set_height(f.cond, 28);
    lv_label_set_long_mode(f.cond, LV_LABEL_LONG_CLIP);
    lv_label_set_text(f.cond, "--");
    strlcpy(c_fcond[i], "--", sizeof(c_fcond[i]));

    mk_spacer(row);
    f.hi = mk_label(row, &font_p4_40, C_ACC);
    lv_obj_set_width(f.hi, LV_SIZE_CONTENT);
    lv_obj_set_height(f.hi, 32);
    lv_label_set_text(f.hi, "--");
    strlcpy(c_fhi[i], "--", sizeof(c_fhi[i]));
    f.lo = mk_label(row, &font_p4_32, C_MUT);
    lv_obj_set_width(f.lo, LV_SIZE_CONTENT);
    lv_obj_set_height(f.lo, 36);
    lv_label_set_text(f.lo, "");
    c_flo[i][0] = 0;
  }
}

void build_dots() {
  lv_obj_t* dots = mk_box(s_scr, 96, 6);
  lv_obj_set_pos(dots, 432, 358);
  lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(dots, 7, 0);
  lv_obj_set_flex_align(dots, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  for (int i = 0; i < 4; ++i) {
    lv_obj_t* d = mk_disc(dots, 16, 0xE7C9D9);
    lv_obj_set_height(d, 6);
    lv_obj_set_style_radius(d, 3, 0);
    s_dots[i] = d;
  }
  set_dot_active(1);  // 默认顺序 P2=天气
}

// ---------------- 刷新 ----------------
void refresh_time() {
  struct tm lt;
  char buf[32];
  if (!app_time::local_now(&lt)) {
    set_text(c_time, sizeof(c_time), s_time, "--:--");
    set_text(c_date, sizeof(c_date), s_date, "时间未同步");
    s_last_min = -1;
    return;
  }
  const int minute_id = lt.tm_yday * 1440 + lt.tm_hour * 60 + lt.tm_min;
  if (minute_id == s_last_min) return;
  s_last_min = minute_id;
  snprintf(buf, sizeof(buf), "%02d:%02d", lt.tm_hour, lt.tm_min);
  set_text(c_time, sizeof(c_time), s_time, buf);
  snprintf(buf, sizeof(buf), "%d月%d日 星期%s", lt.tm_mon + 1, lt.tm_mday, kWeek[lt.tm_wday]);
  set_text(c_date, sizeof(c_date), s_date, buf);
}

void refresh_weather(const weather::Snapshot& s) {
  char buf[32];
  const bool has = s.has_data;

  if (has) {
    apply_icon(0, classify(s.now_text));
    snprintf(buf, sizeof(buf), "%d", s.now_temp);
    set_text(c_temp, sizeof(c_temp), s_now_temp, buf);
    set_text(c_cond, sizeof(c_cond), s_now_cond, s.now_text);
    snprintf(buf, sizeof(buf), "今日 %d~%d℃", s.today_low, s.today_high);
    set_text(c_today, sizeof(c_today), s_today, buf);
    if (s.humidity >= 0) snprintf(buf, sizeof(buf), "湿度 %d%%", s.humidity);
    else snprintf(buf, sizeof(buf), "湿度 --");
    set_text(c_hum, sizeof(c_hum), s_hum, buf);
    if (s.wind >= 0) snprintf(buf, sizeof(buf), "风 %d 级", s.wind);
    else snprintf(buf, sizeof(buf), "风 --");
    set_text(c_wind, sizeof(c_wind), s_wind, buf);
  } else {
    apply_icon(0, 2);
    set_text(c_temp, sizeof(c_temp), s_now_temp, "--");
    set_text(c_cond, sizeof(c_cond), s_now_cond, "--");
    set_text(c_today, sizeof(c_today), s_today, "今日 --");
    set_text(c_hum, sizeof(c_hum), s_hum, "湿度 --");
    set_text(c_wind, sizeof(c_wind), s_wind, "风 --");
  }
  set_text(c_city, sizeof(c_city), s_city, s.city[0] ? s.city : "未设置");

  if (has && s.upd_hh >= 0) snprintf(buf, sizeof(buf), "· %02d:%02d", s.upd_hh, s.upd_mm);
  else snprintf(buf, sizeof(buf), "· --:--");
  set_text(c_upd, sizeof(c_upd), s_upd, buf);

  for (int i = 0; i < 3; ++i) {
    if (has) {
      const weather::Day& d = s.day[i];
      apply_icon(i + 1, classify(d.text));
      set_text(c_fdate[i], sizeof(c_fdate[i]), s_fc[i].date, d.date);
      set_text(c_fcond[i], sizeof(c_fcond[i]), s_fc[i].cond, d.text);
      snprintf(buf, sizeof(buf), "%d°", d.high);
      set_text(c_fhi[i], sizeof(c_fhi[i]), s_fc[i].hi, buf);
      snprintf(buf, sizeof(buf), "/%d°", d.low);
      set_text(c_flo[i], sizeof(c_flo[i]), s_fc[i].lo, buf);
    } else {
      apply_icon(i + 1, 2);
      set_text(c_fdate[i], sizeof(c_fdate[i]), s_fc[i].date, "--");
      set_text(c_fcond[i], sizeof(c_fcond[i]), s_fc[i].cond, "--");
      set_text(c_fhi[i], sizeof(c_fhi[i]), s_fc[i].hi, "--");
      set_text(c_flo[i], sizeof(c_flo[i]), s_fc[i].lo, "");
    }
  }
}

}  // namespace

void begin() {
  s_scr = lv_obj_create(nullptr);
  lv_obj_remove_style_all(s_scr);
  lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

  // 与 P1 时间页共用同一张背景（960x1 渐变 TILE + 粉底）。
  // P4 原来用 722KB 的 p2_bg_img，切到 P4 时整页背景要读/画 722KB；
  // 换成 P1 的 960x1 渐变后，背景源只有 ~2KB（逐行平铺），
  // 切页的 flash/PSRAM 读压力明显变小，概率性位移也更不容易触发。
  lv_obj_set_style_bg_color(s_scr, lv_color_hex(0xFFE7EE), 0);
  lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
  lv_obj_t* bg = lv_image_create(s_scr);
  lv_image_set_src(bg, &kGradBgImg);
  lv_image_set_inner_align(bg, LV_IMAGE_ALIGN_TILE);
  lv_obj_set_pos(bg, 0, 0);
  lv_obj_set_size(bg, kW, kH);
  lv_obj_move_background(bg);

  build_clock();
  build_now();
  build_forecast();
  build_dots();

  refresh_time();
  const weather::Snapshot s = weather::snapshot();
  s_last_seq = s.seq;
  refresh_weather(s);
}

void tick() {
  if (s_scr == nullptr || lv_screen_active() != s_scr) return;
  refresh_time();
  const weather::Snapshot s = weather::snapshot();
  if (s.seq != s_last_seq) {
    s_last_seq = s.seq;
    refresh_weather(s);
  }
}

lv_obj_t* screen() { return s_scr; }

void set_dot_active(int pos) {
  if (pos < 0) pos = 0;
  if (pos > 3) pos = 3;
  for (int i = 0; i < 4; ++i) {
    const bool act = (i == pos);
    lv_obj_set_width(s_dots[i], act ? 26 : 16);
    lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(act ? 0xFF5D98 : 0xE7C9D9), 0);
  }
}

}  // namespace page4