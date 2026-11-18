// boot_splash.cpp — 开机启动页：品牌字 + 270° 仪表环 + 阶段文案
//
// 设计上只做三件事，避免开机时和 WiFi/测量抢总线：
//   1. 背景复用首屏那条渐变（kGradBgImg），不额外画图；
//   2. 仪表环只有 140px，重绘面积小，动画跑得动；
//   3. 文案切换用透明度交叉淡入，不做位移，省得整块重绘。
#include "boot_splash.h"

#include <stdio.h>
#include <string.h>

#include "grad_bg.h"
#include "lvgl.h"

LV_FONT_DECLARE(font_msg_30)
LV_FONT_DECLARE(font_msg_22)
LV_FONT_DECLARE(font_big_52)

namespace boot_splash {
namespace {

constexpr int kW = 960, kH = 376;

constexpr uint32_t C_INK = 0x4A2C38;
constexpr uint32_t C_MUT = 0xA88393;
constexpr uint32_t C_TRACK = 0xF6DDE6;   // 环的背景轨
constexpr uint32_t C_ACC = 0xFF5D98;     // 环的进度色
constexpr uint32_t C_ACC2 = 0xB06BFF;    // 渐变色环尾端（装饰用细线）

constexpr int kRing = 140;
constexpr int kRingY = 194;              // 环中心 y
constexpr int kArcW = 11;
constexpr int kAngStart = 135;           // 左下
constexpr int kAngSweep = 270;           // 顺时针 270°

lv_obj_t* s_scr = nullptr;
lv_obj_t* s_arc = nullptr;
lv_obj_t* s_pct = nullptr;   // 环内百分比
lv_obj_t* s_state = nullptr; // 底部状态文案
lv_obj_t* s_phase = nullptr; // 环下短语
lv_obj_t* s_brand = nullptr;
lv_obj_t* s_sub = nullptr;
lv_obj_t* s_tag = nullptr;

int s_pct_val = 0;
int s_stage = -1;

void anim_opa(void* obj, int32_t v) { lv_obj_set_style_opa((lv_obj_t*)obj, (lv_opa_t)v, 0); }
void anim_y(void* obj, int32_t v) { lv_obj_set_y((lv_obj_t*)obj, (lv_coord_t)v); }

void fade_in(lv_obj_t* obj, uint32_t delay, uint32_t dur) {
  lv_obj_set_style_opa(obj, LV_OPA_TRANSP, 0);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, obj);
  lv_anim_set_values(&a, 0, 255);
  lv_anim_set_time(&a, dur);
  lv_anim_set_delay(&a, delay);
  lv_anim_set_exec_cb(&a, anim_opa);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);
}

// 环 + 百分比一起动：value 变了就重设角度和文字
void anim_pct(void* var, int32_t v) {
  (void)var;
  s_pct_val = (int)v;
  if (s_arc) {
    lv_arc_set_angles(s_arc, kAngStart, kAngStart + kAngSweep * s_pct_val / 100);
  }
  if (s_pct) {
    char b[8];
    snprintf(b, sizeof(b), "%d", s_pct_val);
    lv_label_set_text(s_pct, b);
  }
}

void to_pct(int target, uint32_t dur) {
  if (target <= s_pct_val) return;
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, nullptr);
  lv_anim_set_values(&a, s_pct_val, target);
  lv_anim_set_time(&a, dur);
  lv_anim_set_exec_cb(&a, anim_pct);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
  lv_anim_start(&a);
}

// 文案交叉淡入：先淡出，换字，再淡入（只重绘这一小块）
void swap_text(lv_obj_t* lbl, const char* txt) {
  if (!lbl) return;
  if (strcmp(lv_label_get_text(lbl), txt) == 0) return;
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, lbl);
  lv_anim_set_values(&a, 0, 255);
  lv_anim_set_time(&a, 260);
  lv_anim_set_exec_cb(&a, anim_opa);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_label_set_text(lbl, txt);
  lv_obj_set_style_opa(lbl, LV_OPA_TRANSP, 0);
  lv_anim_start(&a);
}

}  // namespace

void begin() {
  s_scr = lv_obj_create(nullptr);
  lv_obj_remove_style_all(s_scr);
  lv_obj_set_style_bg_color(s_scr, lv_color_hex(0xFFF6F9), 0);
  lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
  lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

  // 底色：和首屏同一条三段渐变
  lv_obj_t* bg = lv_image_create(s_scr);
  lv_image_set_src(bg, &kGradBgImg);
  lv_image_set_inner_align(bg, LV_IMAGE_ALIGN_TILE);
  lv_obj_set_size(bg, kW, kH);
  lv_obj_set_pos(bg, 0, 0);
  lv_obj_move_background(bg);
  // ---- 品牌字 ----
  s_brand = lv_label_create(s_scr);
  lv_obj_set_style_text_font(s_brand, &font_msg_30, 0);
  lv_obj_set_style_text_color(s_brand, lv_color_hex(C_INK), 0);
  lv_obj_set_style_text_letter_space(s_brand, 7, 0);
  lv_label_set_text(s_brand, "ChargeProMax");
  lv_obj_align(s_brand, LV_ALIGN_TOP_MID, 4, 48);  // +4 抵消字间距造成的整体右偏

  s_sub = lv_label_create(s_scr);
  lv_obj_set_style_text_font(s_sub, &font_msg_22, 0);
  lv_obj_set_style_text_color(s_sub, lv_color_hex(C_MUT), 0);
  lv_obj_set_style_text_letter_space(s_sub, 3, 0);
  lv_label_set_text(s_sub, "四路快充 · 桌面管家");
  lv_obj_align(s_sub, LV_ALIGN_TOP_MID, 2, 88);

  // ---- 仪表环 ----
  s_arc = lv_arc_create(s_scr);
  lv_obj_set_size(s_arc, kRing, kRing);
  lv_obj_align(s_arc, LV_ALIGN_TOP_MID, 0, kRingY - kRing / 2);
  lv_arc_set_bg_angles(s_arc, kAngStart, kAngStart + kAngSweep);
  lv_arc_set_angles(s_arc, kAngStart, kAngStart);
  lv_arc_set_rotation(s_arc, 0);
  lv_obj_remove_style(s_arc, nullptr, LV_PART_KNOB);      // 去掉拖动把手
  lv_obj_clear_flag(s_arc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(s_arc, kArcW, LV_PART_MAIN);
  lv_obj_set_style_arc_width(s_arc, kArcW, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(s_arc, lv_color_hex(C_TRACK), LV_PART_MAIN);
  lv_obj_set_style_arc_color(s_arc, lv_color_hex(C_ACC), LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(s_arc, true, LV_PART_MAIN);
  lv_obj_set_style_arc_rounded(s_arc, true, LV_PART_INDICATOR);

  // 环内百分比
  s_pct = lv_label_create(s_scr);
  lv_obj_set_style_text_font(s_pct, &font_big_52, 0);
  lv_obj_set_style_text_color(s_pct, lv_color_hex(C_INK), 0);
  lv_label_set_text(s_pct, "0");
  lv_obj_align_to(s_pct, s_arc, LV_ALIGN_CENTER, 0, 0);

  // 环正下方一个短语（初始化/联网/同步/就绪），详细句子在最底部
  s_phase = lv_label_create(s_scr);
  lv_obj_set_style_text_font(s_phase, &font_msg_22, 0);
  lv_obj_set_style_text_color(s_phase, lv_color_hex(C_INK), 0);
  lv_obj_set_style_text_letter_space(s_phase, 2, 0);
  lv_label_set_text(s_phase, "初始化");
  lv_obj_align_to(s_phase, s_arc, LV_ALIGN_OUT_BOTTOM_MID, 0, 8);

  s_state = lv_label_create(s_scr);
  lv_obj_set_style_text_font(s_state, &font_msg_22, 0);
  lv_obj_set_style_text_color(s_state, lv_color_hex(C_MUT), 0);
  lv_obj_set_style_text_align(s_state, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(s_state, 760);
  lv_label_set_text(s_state, "正在初始化系统…");
  lv_obj_align(s_state, LV_ALIGN_BOTTOM_MID, 0, -30);

  // 右下角版本角标
  s_tag = lv_label_create(s_scr);
  lv_obj_set_style_text_font(s_tag, &font_msg_22, 0);
  lv_obj_set_style_text_color(s_tag, lv_color_hex(0xC7A8B6), 0);
  lv_label_set_text(s_tag, "V1.4");
  lv_obj_align(s_tag, LV_ALIGN_BOTTOM_RIGHT, -20, -10);

  lv_screen_load(s_scr);

  // ---- 进场动画 ----
  fade_in(s_brand, 0, 520);
  fade_in(s_sub, 120, 520);
  fade_in(s_arc, 220, 420);
  fade_in(s_pct, 220, 420);
  fade_in(s_phase, 300, 420);
  fade_in(s_state, 360, 420);
  fade_in(s_tag, 500, 420);

  // 品牌字轻微上浮
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, s_brand);
  lv_anim_set_values(&a, 60, 48);
  lv_anim_set_time(&a, 620);
  lv_anim_set_exec_cb(&a, anim_y);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);

  s_pct_val = 0;
  s_stage = 0;
  to_pct(10, 700);
  printf("[boot] splash begin\n");
}

void stage(int idx) {
  if (!s_scr || idx <= s_stage) return;
  s_stage = idx;
  switch (idx) {
    case 1:
      swap_text(s_state, "正在连接网络…");
      swap_text(s_phase, "联网");
      to_pct(48, 700);
      break;
    case 2:
      swap_text(s_state, "正在同步天气与设备…");
      swap_text(s_phase, "同步");
      to_pct(82, 900);
      break;
    case 3:
      swap_text(s_state, "准备就绪");
      swap_text(s_phase, "就绪");
      to_pct(100, 420);
      break;
    default:
      break;
  }
}

void end() {
  if (!s_scr) return;
  lv_obj_del(s_scr);
  s_scr = nullptr;
  s_arc = nullptr;
  s_pct = nullptr;
  s_state = nullptr;
  s_phase = nullptr;
  s_brand = nullptr;
  s_sub = nullptr;
  s_tag = nullptr;
  s_pct_val = 0;
  s_stage = -1;
  printf("[boot] splash end\n");
}

}  // namespace boot_splash
