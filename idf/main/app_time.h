// app_time.h — 时间状态：来源（手动/NTP）、时区、本地时间换算
#pragma once

#include <stdint.h>
#include <time.h>

namespace app_time {

void init();                 // 读 NVS 时区
int tz_min();                // 时区偏移（分钟）
void set_tz_min(int m);      // 写运行态 + NVS
bool valid();                // 时间已设置
const char* source();        // "manual" / "ntp" / "-"
void set_manual(int64_t epoch_sec);  // 手动校时（写系统时间）
void mark_ntp_synced();      // SNTP 回调（系统时间已被 SNTP 更新）
bool local_now(struct tm* out);      // UTC+时区 -> 本地 tm
int64_t epoch_sec_now();

}  // namespace app_time
