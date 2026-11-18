// page_order.h — 七个页面内容的逻辑 ID（与显示顺序解耦）
//
// 顺序由 NVS/web 后台配置；默认：时间 -> 天气 -> 四路 -> 八口 -> 大屏时间 -> 照片 -> 自定义
#pragma once

#include <stdint.h>

enum PageId : uint8_t {
  PG_TIME = 0,       // 时间页（time_page）
  PG_WEATHER = 1,    // 天气页（page4）
  PG_ROUTE = 2,      // 四路自动选口（page3）
  PG_PORTS = 3,      // 八口监测（page2）
  PG_BIGCLOCK = 4,   // V84：大屏时间页（big_clock，时间+天气+签名）
  PG_PHOTO = 5,      // 2026.11.11：照片页（photo_page，网页上传的单张 960x376 图）
  PG_CUSTOM = 6,     // V1.4：自定义页（custom_page，网页挑组件/背景）
  PG_COUNT = 7,
};

// 默认顺序：时间、天气、四路、八口、大屏、照片、自定义
static const uint8_t kDefaultPageOrder[PG_COUNT] = {
    PG_TIME, PG_WEATHER, PG_ROUTE, PG_PORTS, PG_BIGCLOCK, PG_PHOTO, PG_CUSTOM,
};

inline bool page_order_valid(const uint8_t o[PG_COUNT]) {
  uint8_t seen = 0;
  for (int i = 0; i < PG_COUNT; ++i) {
    if (o[i] >= PG_COUNT) return false;
    const uint8_t bit = (uint8_t)(1u << o[i]);
    if (seen & bit) return false;
    seen |= bit;
  }
  return seen == ((1u << PG_COUNT) - 1u);
}
