// weather.h — 心知天气（免费版 now + daily 3 天），密钥/城市由网页后台配置
#pragma once

#include <stdint.h>

namespace weather {

struct Day {
  char date[8];    // "10/25"
  char text[24];   // 白天状况
  int high, low;
};

struct Snapshot {
  bool key_set;
  bool has_data;   // 至少成功过一次（失败时保留旧数据）
  bool busy;
  bool ok;         // 最近一次拉取是否成功
  char err[40];    // 失败原因（中文，给网页显示）
  char city[32];
  char now_text[24];
  int now_temp;
  int today_high, today_low, humidity, wind;
  Day day[3];
  int upd_hh, upd_mm;  // 最近一次成功拉取的本地时间（-1 = 无）
  uint32_t seq;
};

void begin();        // 读 NVS + 启动拉取任务（web_admin::begin 之后调用）
Snapshot snapshot();
void set_config(const char* key, const char* city);  // key=nullptr 只改城市；key="" 清除密钥
void request_refresh();
void set_interval_min(int minutes);  // 5..720 分钟；写 NVS 并唤醒任务
int  interval_min();

}  // namespace weather