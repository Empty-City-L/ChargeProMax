// web_admin.h — WiFi 热点 + Web 后台（NVS 配置 / NTP 对时 / 背光设置）
#pragma once

#include <stdint.h>

namespace web_admin {

bool begin();               // APSTA + HTTP 服务（NVS 已初始化则跳过重复初始化）
bool nvs_init();            // 只做 NVS + 时间初始化：协议开关/卡片配置必须在它之后读
const char* ap_ssid();      // 热点名，如 "CPM-1A2B3C"
const char* wifi_state();   // "OFF" / "CONNECTING" / "CONNECTED" / "RETRY" / "FAIL"
const char* sta_ip();       // 连接后 IP，未连为 "-"
bool sntp_synced();
int saved_bl_pct();         // NVS 保存的背光百分比（5..100），无记录 -1

// V77：屏幕数据刷新间隔（100/500/1000ms），NVS 持久化；网页 /api/refresh 可改。
int refresh_ms();
void set_refresh_cb(void (*cb)(int));  // 网页改了间隔后回调（主循环更新 LVGL 定时器）

// V94：大屏时间页样式。0=经典粉底（V84~V93 那版，默认），1=蓝白卡片。NVS "bcstyle"，/api/bcstyle 可改。
// 网页线程只落值，重建屏幕由 LVGL 定时器里的 big_clock::check_style() 做。
int bigclock_style();

// 五页显示顺序（逻辑 ID，见 page_order.h）。默认 时间/天气/四路/八口/大屏。
void page_order(uint8_t out[5]);
bool set_page_order(const uint8_t in[5]);  // 校验为 0..4 排列后写 NVS

// V80：快充协议开关。GET /api/proto 读四路掩码，POST /api/proto 改（实现见 proto.cpp）

// 留言与纪念日（时间页数据，POST /api/couple 更新，NVS 持久化）
const char* couple_msg();          // 留言文本（默认"今天也要一起吃饭"）
const char* couple_msg_time();     // 留言设置时间 "HH:MM"
int couple_msg_px();               // 留言字号（0=默认 30）
int64_t couple_ann_epoch();        // 纪念日 UTC epoch 秒（0=未设置，用占位 2024-05-20）

}  // namespace web_admin