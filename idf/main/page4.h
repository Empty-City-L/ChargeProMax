// page4.h — 第 4 页：时间 + 当前天气 + 三天预报
#pragma once

#include "lvgl.h"

namespace page4 {

void begin();
void tick();
lv_obj_t* screen();
void set_dot_active(int pos);

}  // namespace page4