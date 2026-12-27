// page4.h — 第 4 页：时间 + 当前天气 + 三天预报
#pragma once

#include "lvgl.h"

namespace page4 {

void begin();
void tick();
lv_obj_t* screen();
void set_dot_active(int pos);

// V84：大屏时间页共用同一套天气图标。按状况文案（心知返回的中文）取 68px 图标描述符。
const void* icon68(const char* text);

}  // namespace page4