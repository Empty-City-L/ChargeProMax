// web_admin.h — WiFi 热点 + Web 后台（NVS 配置 / NTP 对时 / 背光设置）
#pragma once

#include <stdint.h>

namespace web_admin {

bool begin();               // NVS + APSTA + HTTP 服务（阻塞约 1s 内）
const char* ap_ssid();      // 热点名，如 "CPM-1A2B3C"
const char* wifi_state();   // "OFF" / "CONNECTING" / "CONNECTED" / "RETRY" / "FAIL"
const char* sta_ip();       // 连接后 IP，未连为 "-"
bool sntp_synced();
int saved_bl_pct();         // NVS 保存的背光百分比（5..100），无记录 -1

// V77：屏幕数据刷新间隔（100/500/1000ms），NVS 持久化；网页 /api/refresh 可改。
int refresh_ms();
void set_refresh_cb(void (*cb)(int));  // 网页改了间隔后回调（主循环更新 LVGL 定时器）

// 四页显示顺序（逻辑 ID，见 page_order.h）。默认 时间/天气/四路/八口。
void page_order(uint8_t out[4]);
bool set_page_order(const uint8_t in[4]);  // 校验为 0..3 排列后写 NVS

// 留言与纪念日（时间页数据，POST /api/couple 更新，NVS 持久化）
const char* couple_msg();          // 留言文本（默认"今天也要一起吃饭"）
const char* couple_msg_time();     // 留言设置时间 "HH:MM"
int64_t couple_ann_epoch();        // 纪念日 UTC epoch 秒（0=未设置，用占位 2024-05-20）

}  // namespace web_admin