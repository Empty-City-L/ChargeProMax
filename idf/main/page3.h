// page3.h — 第3页：4 路监测（每路自动选口 A/C + 充电协议，交接包 20261025）
#pragma once

#include "lvgl.h"

namespace page3 {

void begin();              // 创建第3页 screen
void tick();               // 1Hz：数据刷新 + 自动选口（带滞回）
lv_obj_t* screen();
void set_dot_active(int pos);        // 第3页 screen 对象

}  // namespace page3