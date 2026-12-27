// fw_version.h — 固件版本号
//
// 不用 Vxx 递增序号（容易忘改、也没法从屏幕上看出新旧），直接用**编译日期**：
//   2026.11.11  ← 哪天编的就是哪天的版本，重新编译自动变
// 再配一个编译时刻（09:41），同一天多次编译也能分清是哪一版。
// 全部在编译期从 __DATE__/__TIME__ 取，不需要人工维护。
#pragma once

#include <stdio.h>
#include <string.h>

namespace fw {

// "Nov 11 2026" -> "2026.11.11"
inline const char* date() {
  static char s[24] = "";
  if (!s[0]) {
    char mon[8] = {};
    int day = 1, year = 2026;
    if (sscanf(__DATE__, "%3s %d %d", mon, &day, &year) != 3) {
      snprintf(s, sizeof(s), "0.0.0");
      return s;
    }
    static const char kMon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char* p = strstr(kMon, mon);
    const int mi = p ? (int)((p - kMon) / 3) + 1 : 1;
    snprintf(s, sizeof(s), "%04d.%02d.%02d", year, mi, day);
  }
  return s;
}

// "09:41:23" -> "09:41"
inline const char* hhmm() {
  static char t[6] = "";
  if (!t[0]) {
    const char* p = __TIME__;  // 一定形如 hh:mm:ss
    t[0] = p[0]; t[1] = p[1]; t[2] = p[2]; t[3] = p[3]; t[4] = p[4]; t[5] = 0;
  }
  return t;
}

}  // namespace fw
