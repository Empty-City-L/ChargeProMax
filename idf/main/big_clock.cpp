// big_clock.cpp — 大屏时间页，两种样式（布局说明见 big_clock.h）。
// 样式1 = V84~V93 用户定稿那版（默认；几何与配色一行没改，只是把公用的算法抽了函数）；
// 样式2 = V94 蓝白卡片。
#include "big_clock.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app_time.h"
#include "bg_blue.h"
#include "cards.h"
#include "grad_bg.h"
#include "page4.h"
#include "web_admin.h"
#include "weather.h"

LV_FONT_DECLARE(font_bc_230)
LV_FONT_DECLARE(font_bc_colon)
LV_FONT_DECLARE(font_bc_46)
LV_FONT_DECLARE(font_bc_70)
LV_FONT_DECLARE(font_bc_36)
LV_FONT_DECLARE(font_bc_22)
LV_FONT_DECLARE(font_bc_20)
LV_FONT_DECLARE(font_msg_22)
LV_FONT_DECLARE(font_msg_30)
LV_FONT_DECLARE(font_msg_36)
LV_FONT_DECLARE(font_bc_54)

namespace big_clock {
namespace {

constexpr int SCREEN_H = 376;
constexpr int kStyleClassic = 0;
constexpr int kStyleBlue = 1;

// ---- 样式1 定稿坐标（960×376 设备像素，原点左上角）----
constexpr int CLOCK_X = 19;
// 230px 数字的墨迹高 180px、基线在 label 顶下 178px（font_bc_230：line_height 181 / base_line 3，
// '0' 的 box_h 180 / ofs_y −3）⇒ 墨迹 = [CLOCK_Y+1, CLOCK_Y+181]，中心 = CLOCK_Y+91。
// V93（用户要求）：时间**垂直居中屏幕** → 中心取 376/2=188 → CLOCK_Y=97，墨迹 98..278。
// （历史上这里试过 3/34/40/60：3 贴顶被否，40 是"签名还在"时的居中值，60 是删签名后的居中值。）
constexpr int CLOCK_Y = 97;
constexpr int COLON_SLOT = 110;  // 冒号占的空档：点在这个宽度里居中
constexpr int SEC_GAP = 6;       // 秒跟在时间整行后面的间隙（y 按基线算，不写死）
constexpr int DATE_X = 21;
// V93（用户要求）：日期挪到**最底下**，只留一点空隙。这一行不写死 y，
// 改成按字库实际度量反推（见 build_classic 里的 date_y）：GAP 就是唯一的旋钮。
// （写死过 333 —— 那时按"墨迹下沿=基线"算，实测 '日' 的 ofs_y=−4 会往下探 4px，
//   屏幕底就只剩 8 了，和想要的 12 不一致。）
constexpr int DATE_BOTTOM_GAP = 12;  // 日期墨迹下沿 ↔ 屏幕下边框的像素数
constexpr int WX_X = 804;
constexpr int WX_Y = 14;
constexpr int WX_W = 143;
constexpr int WX_H = 349;

constexpr uint32_t C_BG = 0xFFE7EE;    // 天气页同款粉底
constexpr uint32_t C_TEXT = 0x28476E;
constexpr uint32_t C_ACC = 0xFF6B9A;
constexpr uint32_t C_MUT = 0x7B8DA8;
constexpr uint32_t C_WEAK = 0x9BADC4;
constexpr uint32_t C_SEP = 0xEADFE8;

// ---- 样式2（V94 首版，V95 按用户实拍反馈调过）----
// 参考图是按浏览器 CSS 排的（164px 时间 + 顶部装饰行 + 208 宽卡）。落到 376 高的面板上，
// 164 号字的墨迹连一半高度都不到、四周全空，所以只保留它的配色和结构，
// 尺寸按我们字库的实际墨迹重算：时间 230px、顶部装饰行删掉、留言用纯文字（无卡片框无爱心）。
// V95 的反馈：冒号/分/秒整体往左、秒大一点、卡片往右放大一点、
// 日期与留言用**同一个字号**（全量 36px）并贴到屏幕底。
constexpr int B_CLOCK_X = 16;
constexpr int B_CLOCK_Y = 60;     // V96 再往下一点：墨迹 61..241（离日期行墨迹还有 45）
// V95（用户要求"冒号往左、分和秒也往左"）：空档从 84 收到 56，
// 冒号墨迹中心 350→328，MM 392→356，秒跟着往左。
constexpr int B_COLON_SLOT = 56;
constexpr int B_SEC_GAP = 2;
constexpr int B_DATE_X = 16;
constexpr int B_MSG_X = 16;
// V95：留言和日期改成**同一个字号**（新出的全量 36px 库），并且两块一起往下贴屏幕底。
// 和样式1 的日期行同一个道理：label 顶必须由字库实测反推，不能按字号猜。
constexpr int B_MSG_BOTTOM_GAP = 12;  // 留言墨迹下沿 ↔ 屏幕下边框
constexpr int B_DATE_MSG_GAP = 14;    // 日期墨迹下沿 ↔ 留言墨迹上沿
constexpr int B_MSG_MAXW = 700;       // 超了直接裁（右边留给天气卡）
// V95：卡片往右放大（右沿 926→940，离屏幕右边留 20），宽度 176→204
constexpr int B_WX_X = 736;
constexpr int B_WX_Y = 18;
constexpr int B_WX_W = 204;
constexpr int B_WX_H = 340;

constexpr uint32_t B_BG = 0xF3F7FB;    // 兜底纯色（真正的底色是 kGradBlueImg 平铺）
constexpr uint32_t B_BLOB = 0xE4EEF8;  // 左上那团光斑
constexpr uint32_t B_INK = 0x17365C;
constexpr uint32_t B_ACC = 0xE75C8E;  // 冒号，每秒闪一下
constexpr uint32_t B_SEC = 0x7890AA;
constexpr uint32_t B_DATE = 0x536D89;
constexpr uint32_t B_PILL_BG = 0xE7EFF7;
constexpr uint32_t B_PILL_TX = 0x42617F;
constexpr uint32_t B_DAYS = 0x8295A9;
constexpr uint32_t B_MSG = 0x8C6A7C;
// 参考图卡片是 180° 竖直两段渐变。LVGL 的背景图和子对象都不会被父对象的圆角裁掉，
// 平铺上去就是"圆角卡片配直角图"，所以直接取渐变中值平铺（肉眼分不出来）。
constexpr uint32_t B_CARD = 0xDDECF3;
constexpr uint32_t B_CARD_BD = 0xD2E4EC;
constexpr uint32_t B_CITY = 0x607E97;
constexpr uint32_t B_COND = 0x54738C;
constexpr uint32_t B_SEP = 0xC6DCE7;
constexpr uint32_t B_HILO = 0x718BA0;
constexpr uint32_t B_STAT = 0x41637C;
constexpr uint32_t B_UPD = 0x8AA0B1;

// 样式1 的日期串是 "…星期%s…"（36px 子集里只有单个汉字），样式2 的胶囊用整词
const char* const kWeek[7] = {"日", "一", "二", "三", "四", "五", "六"};
const char* const kWeekFull[7] = {"星期日", "星期一", "星期二", "星期三", "星期四", "星期五",
                                  "星期六"};

lv_obj_t* s_scr = nullptr;
lv_obj_t* s_hh = nullptr;
lv_obj_t* s_mm = nullptr;
lv_obj_t* s_colon = nullptr;  // 两种样式都有；只有样式2 每秒改它的透明度
lv_obj_t* s_sec = nullptr;
lv_obj_t* s_date = nullptr;
lv_obj_t* s_wk = nullptr;  // 下面三块只样式2 有，样式1 恒为 nullptr
lv_obj_t* s_days = nullptr;
lv_obj_t* s_msg = nullptr;
lv_obj_t* s_city = nullptr;
lv_obj_t* s_icon = nullptr;
lv_obj_t* s_temp = nullptr;
lv_obj_t* s_cond = nullptr;
lv_obj_t* s_hilo = nullptr;
lv_obj_t* s_hum = nullptr;
lv_obj_t* s_wind = nullptr;
lv_obj_t* s_upd = nullptr;

int s_style = kStyleClassic;
bool s_colon_on = true;

int s_last_min = -1;
int s_last_sec = -1;
int s_last_yday = -1;
uint32_t s_last_wx_seq = 0;
const void* s_last_icon_src = nullptr;
char c_date[64] = "";
char c_wk[16] = "";
char c_days[24] = "";
char c_msg[128] = "";
char c_city[32] = "";
char c_temp[8] = "";
char c_cond[24] = "";
char c_hilo[24] = "";
char c_hum[16] = "";
char c_wind[16] = "";
char c_upd[16] = "";

lv_obj_t* mk_label(lv_obj_t* parent, const lv_font_t* font, uint32_t color) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  return l;
}

void set_text(char* cache, size_t n, lv_obj_t* lbl, const char* txt) {
  if (lbl == nullptr) return;  // 样式1 没有的那几块，直接跳过
  if (strcmp(cache, txt) != 0) {
    strlcpy(cache, txt, n);
    lv_label_set_text(lbl, txt);
  }
}

// 同一行文字里换字号时，只有基线对齐才自然：返回"label 顶部到基线"的距离
int baseline_off(const lv_font_t* f) { return (int)(lv_font_get_line_height(f) - f->base_line); }

// LVGL 9 的盒顶 = 基线 − box_h − ofs_y（draw/lv_draw_label.c:587），于是
//   墨迹上沿离 label 顶 = baseline_off − box_h − ofs_y
//   墨迹下沿离 label 顶 = baseline_off − ofs_y
// '日' 这类汉字的 ofs_y 是负的（比基线再往下探几 px），所以任何"贴边 / 对齐"都得实测，
// 按字号猜就会差那几像素（V93 就栽过一次）。
struct Ink {
  int top_off;
  int bot_off;
  int box_h;
};

void measure(const lv_font_t* f, uint32_t letter, Ink* out) {
  lv_font_glyph_dsc_t d = {};
  lv_font_get_glyph_dsc(f, &d, letter, 0);
  const int bo = baseline_off(f);
  out->top_off = bo - (int)d.box_h - (int)d.ofs_y;
  out->bot_off = bo - (int)d.ofs_y;
  out->box_h = (int)d.box_h;
}

// 纪念日：和 time_page 同一来源、同一算法，两页的"在一起 N 天"必须一致
int32_t ann_days() {
  const int64_t ann = web_admin::couple_ann_epoch();
  return (int32_t)(ann > 0 ? ann / 86400 : 1716163200LL / 86400);
}

void refresh_weather(const weather::Snapshot& w) {
  set_text(c_city, sizeof(c_city), s_city, w.city[0] ? w.city : "未设置城市");
  const void* src = page4::icon68(w.has_data ? w.now_text : "");
  if (src != s_last_icon_src) {
    s_last_icon_src = src;
    lv_image_set_src(s_icon, src);
  }
  char buf[24];
  if (w.has_data) snprintf(buf, sizeof(buf), "%d°", w.now_temp);
  else strlcpy(buf, "--°", sizeof(buf));
  set_text(c_temp, sizeof(c_temp), s_temp, buf);
  set_text(c_cond, sizeof(c_cond), s_cond,
           w.has_data && w.now_text[0] ? w.now_text : (w.key_set ? "等待数据" : "未配置密钥"));
  if (w.has_data) snprintf(buf, sizeof(buf), "高%d° 低%d°", w.today_high, w.today_low);
  else strlcpy(buf, "今日 --", sizeof(buf));
  set_text(c_hilo, sizeof(c_hilo), s_hilo, buf);
  if (w.has_data && w.humidity >= 0) snprintf(buf, sizeof(buf), "湿度%d%%", w.humidity);
  else strlcpy(buf, "湿度 --", sizeof(buf));
  set_text(c_hum, sizeof(c_hum), s_hum, buf);
  if (w.has_data && w.wind >= 0) snprintf(buf, sizeof(buf), "风%d级", w.wind);
  else strlcpy(buf, "风 --", sizeof(buf));
  set_text(c_wind, sizeof(c_wind), s_wind, buf);
  if (w.upd_hh >= 0) snprintf(buf, sizeof(buf), "更新 %02d:%02d", w.upd_hh, w.upd_mm);
  else strlcpy(buf, "尚未更新", sizeof(buf));
  set_text(c_upd, sizeof(c_upd), s_upd, buf);
}

// 重建后每个 label 上都是占位符，这些缓存必须一起清掉，否则 set_text 会以为"文字没变"跳过
void reset_caches() {
  s_last_min = -1;
  s_last_sec = -1;
  s_last_yday = -1;
  s_last_wx_seq = 0;
  s_last_icon_src = nullptr;
  s_colon_on = true;
  c_date[0] = c_wk[0] = c_days[0] = c_msg[0] = 0;
  c_city[0] = c_temp[0] = c_cond[0] = 0;
  c_hilo[0] = c_hum[0] = c_wind[0] = c_upd[0] = 0;
}

void make_bg(const lv_image_dsc_t* grad, uint32_t flat) {
  s_scr = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(s_scr, lv_color_hex(flat), 0);
  lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(s_scr, 0, 0);
  lv_obj_set_style_radius(s_scr, 0, 0);
  lv_obj_set_style_pad_all(s_scr, 0, 0);
  lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
  // 底色 = 960x1 三段渐变图 TILE 平铺（和第 1 页同一套路子）。只设纯色会比第一页白一截、
  // 卡片和背景分不开（用户实拍反馈）；多段 lv_grad_dsc_t 在这套 LVGL 配置下会渲染成竖条纹。
  lv_obj_t* bg = lv_image_create(s_scr);
  lv_image_set_src(bg, grad);
  lv_image_set_inner_align(bg, LV_IMAGE_ALIGN_TILE);
  lv_obj_set_pos(bg, 0, 0);
  lv_obj_set_size(bg, 960, SCREEN_H);
  lv_obj_move_background(bg);
}

// 大字时间：HH / 冒号 / MM 三个 label + 尾巴上的秒。两种样式只差常量和配色，算法共用一份。
// 雅黑是比例字体：冒号的墨迹只有几十 px 宽，却带着自己的推进位。之前按"等宽位减一点"摆，
// 结果就是实拍里那样——点贴着 6，离 04 一大坑。所以横向把冒号墨迹中心摆到空档正中，
// 纵向让冒号墨迹中心对齐数字墨迹中心（冒号用单独 200px 字库，跨字号还要补两份字库的基线差）：
//   colon_y = y + bo(数字) − bo(冒号) + colon_mid − digit_mid
void build_time(int x, int y, int colon_slot, int sec_gap, const lv_font_t* sec_font,
                uint32_t ink, uint32_t accent, uint32_t sec_col, int wx_x) {
  const uint32_t adv = lv_font_get_glyph_width(&font_bc_230, '0', 0);
  lv_font_glyph_dsc_t gd = {};
  lv_font_glyph_dsc_t cd = {};
  lv_font_get_glyph_dsc(&font_bc_230, &gd, '0', 0);
  lv_font_get_glyph_dsc(&font_bc_colon, &cd, ':', 0);
  const int digit_mid = (int)gd.ofs_y + (int)gd.box_h / 2;
  const int colon_mid = (int)cd.ofs_y + (int)cd.box_h / 2;
  const int colon_ink_c = (int)cd.ofs_x + (int)cd.box_w / 2;
  const int row_w = (int)(4 * adv) + colon_slot;
  const int mm_x = x + (int)(2 * adv) + colon_slot;
  s_hh = mk_label(s_scr, &font_bc_230, ink);
  lv_label_set_text(s_hh, "--");
  lv_obj_set_pos(s_hh, x, y);
  s_colon = mk_label(s_scr, &font_bc_colon, accent);
  lv_label_set_text(s_colon, ":");
  lv_obj_set_pos(s_colon, x + (int)(2 * adv) + colon_slot / 2 - colon_ink_c,
                 y + baseline_off(&font_bc_230) - baseline_off(&font_bc_colon) + colon_mid -
                     digit_mid);
  s_mm = mk_label(s_scr, &font_bc_230, ink);
  lv_label_set_text(s_mm, "--");
  lv_obj_set_pos(s_mm, mm_x, y);

  // 秒：46px，跟在时间整行后面，基线和数字对齐（不同字号的 label 顶部对不齐，只有基线对齐才自然）
  s_sec = mk_label(s_scr, sec_font, sec_col);
  lv_label_set_text(s_sec, "--");
  lv_obj_set_pos(s_sec, x + row_w + sec_gap, y + baseline_off(&font_bc_230) - baseline_off(sec_font));

  // 这几行日志核对"有没有压到一起 / 冒号居中没有 / 数字落在哪一段"：
  // 秒的右边界必须 < 天气栏的 x，数字墨迹上下沿要和下面几行留出距离
  const int sec_adv = (int)lv_font_get_glyph_width(sec_font, '0', 0);
  const int sec_x = x + row_w + sec_gap;
  const int base_y = y + baseline_off(&font_bc_230);
  const int d_top = base_y - (int)gd.box_h - (int)gd.ofs_y;
  const int d_bot = base_y - (int)gd.ofs_y;
  const int lift = digit_mid - colon_mid;  // 正数 = 冒号往上抬这么多
  const int c_top = base_y - (int)cd.box_h - (int)cd.ofs_y - lift;
  const int c_bot = base_y - (int)cd.ofs_y - lift;
  printf(
      "bigclock S%d: adv=%u 行宽=%d HH末=%d MM=%d..%d 冒号中心=%d | 秒 x=%d..%d y=%d | 天气栏 x=%d\n",
      s_style + 1, (unsigned)adv, row_w, x + (int)(2 * adv), mm_x, mm_x + (int)(2 * adv),
      x + (int)(2 * adv) + colon_slot / 2, sec_x, sec_x + 2 * sec_adv,
      y + baseline_off(&font_bc_230) - baseline_off(sec_font), wx_x);
  printf("bigclock S%d: 数字墨迹 y=%d..%d(中心%d) 冒号墨迹 y=%d..%d(中心%d) 上抬%d\n", s_style + 1,
         d_top, d_bot, (d_top + d_bot) / 2, c_top, c_bot, (c_top + c_bot) / 2, lift);
}

// 天气竖条里的内容行。样式1 的湿度/风各占一行；样式2 卡片有 176 宽，两个并排成一行。
void build_wx_rows(lv_obj_t* card, uint32_t c_city, uint32_t c_temp, uint32_t c_cond,
                   uint32_t c_sep, uint32_t c_hilo, uint32_t c_stat, uint32_t c_upd,
                   bool stats_row) {
  // 城市名是用户在网页里随便填的中文，固定小字集盖不住 → 用全量字库（和天气页同做法）
  s_city = mk_label(card, &font_msg_22, c_city);
  lv_label_set_text(s_city, "--");
  s_icon = lv_image_create(card);
  lv_image_set_src(s_icon, page4::icon68(""));
  s_temp = mk_label(card, &font_bc_70, c_temp);
  lv_label_set_text(s_temp, "--°");
  s_cond = mk_label(card, &font_bc_22, c_cond);
  lv_label_set_text(s_cond, "--");
  lv_obj_t* sep = lv_obj_create(card);
  lv_obj_remove_style_all(sep);
  lv_obj_set_size(sep, stats_row ? 110 : 96, 1);
  lv_obj_set_style_bg_color(sep, lv_color_hex(c_sep), 0);
  lv_obj_set_style_bg_opa(sep, LV_OPA_COVER, 0);
  s_hilo = mk_label(card, &font_bc_20, c_hilo);
  lv_label_set_text(s_hilo, "--");
  lv_obj_t* stat_parent = card;
  if (stats_row) {
    lv_obj_t* row = lv_obj_create(card);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 12, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    stat_parent = row;
  }
  s_hum = mk_label(stat_parent, &font_bc_20, c_stat);
  lv_label_set_text(s_hum, "--");
  s_wind = mk_label(stat_parent, &font_bc_20, c_stat);
  lv_label_set_text(s_wind, "--");
  s_upd = mk_label(card, &font_bc_20, c_upd);
  lv_label_set_text(s_upd, "--");
  s_last_icon_src = nullptr;
}

// 天气卡：样式1 = 白卡(247 不透明) + 粉色投影、无边框；样式2 = 淡蓝实底 + 1px 描边、无投影。
lv_obj_t* make_card(int x, int y, int w, int h, int radius, uint32_t bg, int bg_opa, uint32_t border,
                    uint32_t shadow) {
  lv_obj_t* c = lv_obj_create(s_scr);
  lv_obj_set_size(c, w, h);
  lv_obj_set_pos(c, x, y);
  lv_obj_set_style_radius(c, radius, 0);
  lv_obj_set_style_bg_color(c, lv_color_hex(bg), 0);
  lv_obj_set_style_bg_opa(c, bg_opa, 0);
  lv_obj_set_style_border_width(c, border ? 1 : 0, 0);
  lv_obj_set_style_border_color(c, lv_color_hex(border), 0);
  lv_obj_set_style_border_opa(c, border ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_style_shadow_width(c, shadow ? 10 : 0, 0);
  lv_obj_set_style_shadow_ofs_y(c, 3, 0);
  lv_obj_set_style_shadow_color(c, lv_color_hex(0xD78EAF), 0);
  lv_obj_set_style_shadow_opa(c, 51, 0);
  lv_obj_set_style_pad_all(c, 0, 0);
  lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  // flex 列 + 上下匀开（用户要求"下面别空着"）
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  return c;
}

// ---------- 样式1：经典粉底（V84~V93 定稿） ----------
void build_classic() {
  make_bg(&kGradBgImg, C_BG);
  build_time(CLOCK_X, CLOCK_Y, COLON_SLOT, SEC_GAP, &font_bc_46, C_TEXT, C_ACC, C_WEAK, WX_X);

  // 日期行贴屏幕底边（V93 用户要求）：label 顶 = 屏高 − 空隙 − "墨迹下沿离 label 顶"的距离
  Ink d36 = {};
  measure(&font_bc_36, 0x65E5 /*日*/, &d36);
  const int date_y = SCREEN_H - DATE_BOTTOM_GAP - d36.bot_off;
  s_date = mk_label(s_scr, &font_bc_36, C_MUT);
  lv_label_set_text(s_date, "--");
  lv_obj_set_pos(s_date, DATE_X, date_y);
  printf("bigclock S1: 日期 label y=%d 墨迹 y=%d..%d 离屏底%d 离时间行底%d | 底边空隙目标=%d\n",
         date_y, date_y + d36.top_off, date_y + d36.bot_off, SCREEN_H - (date_y + d36.bot_off),
         date_y + d36.top_off - (CLOCK_Y + 181), DATE_BOTTOM_GAP);

  // V92：签名条删掉了（用户要求），这页只剩 时间 / 日期 / 天气竖条三块。
  // 留言仍然只在第 1 页的留言卡上显示，NVS 键与网页入口都不变。
  lv_obj_t* card = make_card(WX_X, WX_Y, WX_W, WX_H, 20, 0xFFFFFF, 247, 0, 0xD78EAF);
  lv_obj_set_style_pad_ver(card, 12, 0);
  lv_obj_set_style_pad_hor(card, 8, 0);
  build_wx_rows(card, C_WEAK, C_TEXT, C_MUT, C_SEP, C_WEAK, C_WEAK, C_WEAK, false);
}

// ---------- 样式2：蓝白卡片（V94，按用户给的参考图重排） ----------
void build_blue() {
  make_bg(&kGradBlueImg, B_BG);

  // 左上光斑：参考图是 420x330 的椭圆，LVGL 的圆形半径做不出椭圆 → 用 360 正圆，位置照旧
  lv_obj_t* blob = lv_obj_create(s_scr);
  lv_obj_remove_style_all(blob);
  lv_obj_set_size(blob, 360, 360);
  lv_obj_set_pos(blob, -104, -152);
  lv_obj_set_style_radius(blob, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(blob, lv_color_hex(B_BLOB), 0);
  lv_obj_set_style_bg_opa(blob, 140, 0);  // CSS opacity .55
  lv_obj_clear_flag(blob, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));

  build_time(B_CLOCK_X, B_CLOCK_Y, B_COLON_SLOT, B_SEC_GAP, &font_bc_54, B_INK, B_ACC, B_SEC,
             B_WX_X);

  // 日期行：日期 + 星期胶囊 + 天数，flex 行排。胶囊/天数跟着日期的实际宽度走，
  // 不写死 x —— "1月1日" 比 "11月04日" 窄，写死中间就会露出一个洞。
  // 日期与留言用同一个全量 36px 字库（V95：用户要"用一样字号、大一点点、太小了"），
  // 并且两块一起往下贴屏幕底。两行的 label 顶都由字库度量反推，不写死。
  Ink m36 = {};
  measure(&font_msg_36, 0x65E5 /*日*/, &m36);
  const int msg_y = SCREEN_H - B_MSG_BOTTOM_GAP - m36.bot_off;
  const int date_y = msg_y + m36.top_off - B_DATE_MSG_GAP - m36.bot_off;

  lv_obj_t* row = lv_obj_create(s_scr);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_pos(row, B_DATE_X, date_y);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, 14, 0);
  lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
  s_date = mk_label(row, &font_msg_36, B_DATE);
  lv_label_set_text(s_date, "--");
  s_wk = mk_label(row, &font_msg_30, B_PILL_TX);   // V96：日期那一行整体大一点点（22→30，用现成库）
  lv_label_set_text(s_wk, "--");
  lv_obj_set_style_bg_color(s_wk, lv_color_hex(B_PILL_BG), 0);
  lv_obj_set_style_bg_opa(s_wk, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(s_wk, 15, 0);
  lv_obj_set_style_pad_ver(s_wk, 5, 0);
  lv_obj_set_style_pad_hor(s_wk, 12, 0);
  s_days = mk_label(row, &font_msg_30, B_DAYS);
  lv_label_set_text(s_days, "");

  // 留言：纯文字一行，没有卡片框、前面没有爱心（用户要求），字号跟日期一样
  s_msg = mk_label(s_scr, &font_msg_36, B_MSG);
  lv_label_set_text(s_msg, "--");
  lv_obj_set_width(s_msg, LV_SIZE_CONTENT);
  lv_obj_set_style_max_width(s_msg, B_MSG_MAXW, 0);
  lv_label_set_long_mode(s_msg, LV_LABEL_LONG_CLIP);
  lv_obj_set_pos(s_msg, B_MSG_X, msg_y);

  // 36px 全量库超过 LVGL 单份 1MB 上限，被拆成 font_msg_36 + font_msg_36b 两份、靠 .fallback 串起来
  // （见 tools/gen_msg_36.py）。这里量一个只在后一半里的字：box_h>0 才说明运行时的 fallback 真的走通了，
  // 否则留言里遇到那个字就会是豆腐块。
  Ink fb = {};
  measure(&font_msg_36, 0x6D1B /*落，只在后一半*/, &fb);
  printf("bigclock S2: fallback 量'落' box_h=%d adv/墨迹 %d..%d%s\n", fb.box_h, fb.top_off,
         fb.bot_off, fb.box_h ? "" " OK" : "  !! 没接到 font_msg_36b");

  printf("bigclock S2: 日期 label y=%d 墨迹 y=%d..%d | 留言 label y=%d 墨迹 y=%d..%d 离屏底%d"
         " 最宽%d | 卡片 x=%d..%d\n",
         date_y, date_y + m36.top_off, date_y + m36.bot_off, msg_y, msg_y + m36.top_off,
         msg_y + m36.bot_off, SCREEN_H - (msg_y + m36.bot_off), B_MSG_MAXW, B_WX_X,
         B_WX_X + B_WX_W);

  lv_obj_t* card = make_card(B_WX_X, B_WX_Y, B_WX_W, B_WX_H, 22, B_CARD, LV_OPA_COVER, B_CARD_BD, 0);
  lv_obj_set_style_pad_ver(card, 14, 0);
  lv_obj_set_style_pad_hor(card, 12, 0);
  build_wx_rows(card, B_CITY, B_INK, B_COND, B_SEP, B_HILO, B_STAT, B_UPD, true);
}

void build() {
  s_style = (web_admin::bigclock_style() == kStyleBlue) ? kStyleBlue : kStyleClassic;
  // 样式独有的对象先清空：样式1 没有胶囊/天数/留言，tick 里就按 nullptr 判断
  s_wk = nullptr;
  s_days = nullptr;
  s_msg = nullptr;
  if (s_style == kStyleBlue) build_blue();
  else build_classic();
  reset_caches();
  printf("bigclock: 样式%d（%s）\n", s_style + 1, s_style == kStyleBlue ? "蓝白卡片" : "经典粉底");
}

void do_tick() {
  if (s_scr == nullptr) return;
  struct tm lt;
  if (!app_time::local_now(&lt)) return;  // 没校时就不画离谱时间
  const int64_t now = app_time::epoch_sec_now();

  if (lt.tm_min != s_last_min) {
    s_last_min = lt.tm_min;
    char buf[4];
    snprintf(buf, sizeof(buf), "%02d", lt.tm_hour);
    lv_label_set_text(s_hh, buf);
    snprintf(buf, sizeof(buf), "%02d", lt.tm_min);
    lv_label_set_text(s_mm, buf);
  }
  if (lt.tm_sec != s_last_sec) {
    s_last_sec = lt.tm_sec;
    char buf[4];
    snprintf(buf, sizeof(buf), ":%02d", lt.tm_sec);
    lv_label_set_text(s_sec, buf);
    // 样式2 的冒号每秒闪一下：参考图是 CSS steps(2) 的 1s 闪烁，这里直接搭现成的 1Hz 节拍
    if (s_style == kStyleBlue && s_colon != nullptr) {
      s_colon_on = !s_colon_on;
      lv_obj_set_style_text_opa(s_colon, s_colon_on ? LV_OPA_COVER : LV_OPA_30, 0);
    }
  }

  if (lt.tm_yday != s_last_yday) {
    s_last_yday = lt.tm_yday;
    char num[12] = "";
    char note[40] = "";
    char buf[64];
    const bool has_days =
        cards::format_days_from(ann_days(), now, num, sizeof(num), note, sizeof(note));
    if (s_style == kStyleBlue) {
      snprintf(buf, sizeof(buf), "%d月%02d日", lt.tm_mon + 1, lt.tm_mday);
      set_text(c_date, sizeof(c_date), s_date, buf);
      set_text(c_wk, sizeof(c_wk), s_wk, kWeekFull[lt.tm_wday]);
      if (has_days) snprintf(buf, sizeof(buf), "· 在一起 %s 天", num);
      else buf[0] = 0;
      set_text(c_days, sizeof(c_days), s_days, buf);
    } else if (has_days) {
      snprintf(buf, sizeof(buf), "%d月%02d日 星期%s · 在一起 %s 天", lt.tm_mon + 1, lt.tm_mday,
               kWeek[lt.tm_wday], num);
      set_text(c_date, sizeof(c_date), s_date, buf);
    } else {
      snprintf(buf, sizeof(buf), "%d月%02d日 星期%s", lt.tm_mon + 1, lt.tm_mday,
               kWeek[lt.tm_wday]);
      set_text(c_date, sizeof(c_date), s_date, buf);
    }
  }

  const weather::Snapshot w = weather::snapshot();
  if (w.seq != s_last_wx_seq) {
    s_last_wx_seq = w.seq;
    refresh_weather(w);
  }
  if (s_style == kStyleBlue) set_text(c_msg, sizeof(c_msg), s_msg, web_admin::couple_msg());
}

}  // namespace

void begin() {
  build();
  do_tick();
}

void tick() { do_tick(); }

// 网页改了样式就在 LVGL 上下文里重建本页。删屏/建屏只有 LVGL 线程能做，
// httpd 线程只负责"把值写进 NVS"那一半（和协议开关同一个套路）。
void check_style() {
  if (s_scr == nullptr) return;
  const int want = (web_admin::bigclock_style() == kStyleBlue) ? kStyleBlue : kStyleClassic;
  if (want == s_style) return;
  const bool was_active = (lv_screen_active() == s_scr);
  printf("bigclock: 样式 %d -> %d，重建本页%s\n", s_style + 1, want + 1,
         was_active ? "（正在显示，立刻重载）" : "");
  lv_obj_del(s_scr);
  s_scr = nullptr;
  build();
  do_tick();
  if (was_active) lv_screen_load(s_scr);
}

lv_obj_t* screen() { return s_scr; }

}  // namespace big_clock
