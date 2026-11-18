// page2.h — 第2页：八口监测页（规格：交接包 20261025/规格/第2页_八口监测.md）
#pragma once

#include "lvgl.h"

namespace page2 {

void begin();              // 创建第2页 screen（lv_screen_load 切换；数据由 meas 提供）
void tick();               // 1Hz 调用：逐字段比对刷新
void set_visible(bool v);
void set_dot_active(int pos);  // 按当前页面顺序高亮第 pos 个点  // 切页时告知是否在显示（不可见时跳过刷新）
lv_obj_t* screen();        // 第2页 screen 对象

}  // namespace page2