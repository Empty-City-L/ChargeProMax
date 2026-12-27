// lvgl_glue.h — LVGL 显示接入：任务/tick 用 esp_lvgl_port（实测稳定），
//   显示不用它的 RGB 路径（对竖屏面板只刷出部分画面），改用自己的 flush：
//   LVGL 逻辑横屏 960x376 -> 面板竖屏 fb[(959-x)*376+y] + 按行带 msync。
//   用法：lvgl_port_init() 之后调用 create_display()（在 port 锁内建 UI）
#pragma once

#include "lvgl.h"

namespace lvgl_glue {

void create_display();  // lv_display_create + 自写 flush + PSRAM 双缓冲
void dbg_report();      // 周期打印 flush 统计（诊断用）
void adjust_y(int delta);  // 整体 Y 偏移 ±1px（串口 yu/yd）
int y_shift();             // 当前 Y 偏移

}  // namespace lvgl_glue
