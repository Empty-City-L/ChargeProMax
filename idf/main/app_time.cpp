#include "app_time.h"

#include <string.h>
#include <sys/time.h>

#include "esp_log.h"
#include "nvs_flash.h"

namespace app_time {
namespace {
bool s_valid = false;
bool s_from_ntp = false;
int s_tz_min = 8 * 60;  // 默认 UTC+8
const char* kNvs = "cpm";
}  // namespace

void init() {
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READONLY, &h) == ESP_OK) {
    int32_t tz = 0;
    if (nvs_get_i32(h, "tz", &tz) == ESP_OK) s_tz_min = (int)tz;
    nvs_close(h);
  }
}

int tz_min() { return s_tz_min; }

void set_tz_min(int m) {
  s_tz_min = m;
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READWRITE, &h) == ESP_OK) {
    nvs_set_i32(h, "tz", (int32_t)m);
    nvs_commit(h);
    nvs_close(h);
  }
}

bool valid() { return s_valid; }
const char* source() { return s_valid ? (s_from_ntp ? "ntp" : "manual") : "-"; }

void set_manual(int64_t sec) {
  struct timeval tv = {.tv_sec = (time_t)sec, .tv_usec = 0};
  settimeofday(&tv, nullptr);
  s_valid = true;
  s_from_ntp = false;
}

void mark_ntp_synced() {
  s_valid = true;
  s_from_ntp = true;
}

int64_t epoch_sec_now() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return (int64_t)tv.tv_sec;
}

bool local_now(struct tm* out) {
  if (!s_valid || out == nullptr) return false;
  const time_t local = (time_t)(epoch_sec_now() + (int64_t)s_tz_min * 60);
  gmtime_r(&local, out);
  return true;
}

}  // namespace app_time
