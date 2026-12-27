// time_page.h — 时间页 UI（规格 esp32-time-page-ui-spec.md，横屏 960×376，浅色主题 A）
#pragma once

#include <stdint.h>

namespace time_page {

// 创建 UI（lvgl_port_init + display 之后调用一次）
void begin();

}  // namespace time_page
