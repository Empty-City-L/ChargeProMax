// weather.cpp — 心知天气拉取（免费版能力：now 三字段 + daily 3 天）
//
// 取数：设备直连 api.seniverse.com。优先 HTTPS（证书包），失败自动回落 HTTP。
// 密钥/城市存 NVS（网页后台 POST /api/weather 写入）。
// 刷新：任务启动先拉一次，之后 30 分钟一次；网页保存时立即唤醒。
// 失败：保留上一次成功的数据与更新时间，只记录错误（界面显示旧数据，不清空）。
#include "weather.h"

#include "panel_lcd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "nvs.h"

#include "app_time.h"
#include "web_admin.h"

namespace weather {
namespace {

constexpr const char* kNvs = "cpm";
constexpr uint32_t kDefaultRefreshMs = 30u * 60u * 1000u;
volatile uint32_t s_refresh_ms = kDefaultRefreshMs;  // 网页可调，5..720 分钟
constexpr int kRxCap = 4096;

portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
Snapshot s_snap = {};
uint32_t s_seq = 0;
uint32_t s_cfg_seq = 0;

char s_key[48] = "";
char s_city[32] = "邵阳";
TaskHandle_t s_task = nullptr;
char* s_rx = nullptr;  // PSRAM 接收缓冲（内部 RAM 只剩 ~67K，别放内部）
bool s_prefer_tls = true;

#define WXLOG(...) printf(__VA_ARGS__)

// ---------------- 配置 ----------------
void nvs_load() {
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READONLY, &h) != ESP_OK) return;
  size_t n = sizeof(s_key);
  if (nvs_get_str(h, "wxkey", s_key, &n) != ESP_OK) s_key[0] = 0;
  n = sizeof(s_city);
  if (nvs_get_str(h, "wxcity", s_city, &n) != ESP_OK || !s_city[0]) strlcpy(s_city, "邵阳", sizeof(s_city));
  uint16_t iv = 0;
  if (nvs_get_u16(h, "wxint", &iv) == ESP_OK && iv >= 5 && iv <= 720) {
    s_refresh_ms = (uint32_t)iv * 60u * 1000u;
  }
  nvs_close(h);
}

void nvs_save() {
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_str(h, "wxkey", s_key);
  nvs_set_str(h, "wxcity", s_city);
  nvs_set_u16(h, "wxint", (uint16_t)(s_refresh_ms / 60000u));
  nvs_commit(h);
  nvs_close(h);
}

void publish(const Snapshot& s) {
  taskENTER_CRITICAL(&s_mux);
  s_snap = s;
  s_snap.seq = ++s_seq;
  taskEXIT_CRITICAL(&s_mux);
}

// ---------------- HTTP ----------------
void url_encode(const char* s, char* out, size_t n) {
  static const char* hex = "0123456789ABCDEF";
  size_t j = 0;
  for (const unsigned char* p = (const unsigned char*)s; *p && j + 4 < n; ++p) {
    const unsigned char c = *p;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
        c == '-' || c == '_' || c == '.' || c == '~') {
      out[j++] = (char)c;
    } else {
      out[j++] = '%';
      out[j++] = hex[c >> 4];
      out[j++] = hex[c & 0x0F];
    }
  }
  out[j] = 0;
}

bool http_get(const char* url, bool tls, int* status) {
  esp_http_client_config_t cfg = {};
  cfg.url = url;
  cfg.timeout_ms = 12000;
  cfg.buffer_size = 1024;
  cfg.buffer_size_tx = 512;
  cfg.user_agent = "CPM-DeskUI/1.0";
  if (tls) cfg.crt_bundle_attach = esp_crt_bundle_attach;

  esp_http_client_handle_t c = esp_http_client_init(&cfg);
  if (!c) return false;
  bool ok = false;
  if (esp_http_client_open(c, 0) == ESP_OK) {
    esp_http_client_fetch_headers(c);
    *status = esp_http_client_get_status_code(c);
    int total = 0;
    while (total < kRxCap - 1) {
      const int r = esp_http_client_read(c, s_rx + total, kRxCap - 1 - total);
      if (r <= 0) break;
      total += r;
    }
    s_rx[total] = 0;
    ok = total > 0;
    WXLOG("[wx] %s -> %d, %d B\n", tls ? "https" : "http", *status, total);
  } else {
    WXLOG("[wx] %s open failed\n", tls ? "https" : "http");
  }
  esp_http_client_close(c);
  esp_http_client_cleanup(c);
  return ok;
}

void api_error(const char* body, char* err, size_t n) {
  if (strstr(body, "AP010003") || strstr(body, "API key is invalid")) {
    snprintf(err, n, "密钥无效");
  } else if (strstr(body, "AP010010")) {
    snprintf(err, n, "城市未找到");
  } else if (strstr(body, "AP010002")) {
    snprintf(err, n, "接口无权限");
  } else {
    snprintf(err, n, "接口返回错误");
  }
}

// 拉一个接口：先 https，传输失败才回落 http（HTTP 403/业务错误不回落）
bool fetch_api(const char* path, const char* key, const char* city_enc, int* status_out,
               char* err, size_t errn) {
  const char* scheme = s_prefer_tls ? "https" : "http";
  char url[320];
  const char sep = strchr(path, '?') ? '&' : '?';
  snprintf(url, sizeof(url), "%s://api.seniverse.com/v3/weather/%s%ckey=%s&location=%s&language=zh-Hans&unit=c",
           scheme, path, sep, key, city_enc);

  int st = 0;
  bool ok = http_get(url, s_prefer_tls, &st);
  if (!ok && s_prefer_tls) {
    WXLOG("[wx] https unavailable, fallback to http\n");
    s_prefer_tls = false;
    snprintf(url, sizeof(url), "http://api.seniverse.com/v3/weather/%s%ckey=%s&location=%s&language=zh-Hans&unit=c",
             path, sep, key, city_enc);
    ok = http_get(url, false, &st);
  }
  *status_out = st;
  if (!ok) {
    snprintf(err, errn, "网络连接失败");
    return false;
  }
  if (st >= 400 || st == 0) {
    api_error(s_rx, err, errn);
    return false;
  }
  return true;
}

// ---------------- 解析（字段固定，做定向提取，不引入 JSON 库）----------------
const char* find_val(const char* obj, const char* obj_end, const char* key, bool* is_str) {
  char pat[32];
  snprintf(pat, sizeof(pat), "\"%s\":", key);
  const char* p = strstr(obj, pat);
  if (!p || (obj_end && p >= obj_end)) return nullptr;
  p += strlen(pat);
  while (*p == ' ') ++p;
  *is_str = (*p == '"');
  if (*is_str) ++p;
  return p;
}

bool get_str(const char* obj, const char* obj_end, const char* key, char* out, size_t n) {
  bool is_str = false;
  const char* p = find_val(obj, obj_end, key, &is_str);
  if (!p) return false;
  size_t i = 0;
  while (*p && *p != '"' && i + 1 < n) out[i++] = *p++;
  out[i] = 0;
  return i > 0;
}

bool get_int(const char* obj, const char* obj_end, const char* key, int* out) {
  bool is_str = false;
  const char* p = find_val(obj, obj_end, key, &is_str);
  if (!p) return false;
  *out = (int)strtol(p, nullptr, 10);
  return true;
}

bool parse_now(char* text, size_t n, int* temp) {
  const char* now = strstr(s_rx, "\"now\":{");
  if (!now) return false;
  const char* end = strchr(now, '}');
  return get_str(now, end, "text", text, n) && get_int(now, end, "temperature", temp);
}

bool parse_daily(Day days[3], int* high, int* low, int* hum, int* wind) {
  const char* arr = strstr(s_rx, "\"daily\":[");
  if (!arr) return false;
  const char* p = arr + 9;
  int n = 0;
  while (n < 3 && (p = strchr(p, '{')) != nullptr) {
    const char* end = strchr(p, '}');
    if (!end) break;
    char date[16] = "";
    Day d = {};
    if (!get_str(p, end, "date", date, sizeof(date)) ||
        !get_str(p, end, "text_day", d.text, sizeof(d.text)) ||
        !get_int(p, end, "high", &d.high) || !get_int(p, end, "low", &d.low)) {
      break;
    }
    if (strlen(date) >= 10) {
      snprintf(d.date, sizeof(d.date), "%c%c/%c%c", date[5], date[6], date[8], date[9]);
    }
    days[n++] = d;
    p = end + 1;
  }
  if (n < 3) return false;

  const char* first = strstr(arr, "\"date\":");
  const char* fend = first ? strchr(first, '}') : nullptr;
  int h = -1, w = -1;
  if (first && fend) {
    get_int(first, fend, "humidity", &h);
    get_int(first, fend, "wind_scale", &w);
  }
  *high = days[0].high;
  *low = days[0].low;
  *hum = h;
  *wind = w;  // 读不到保持 -1，界面显示 --，不用 0 冒充
  return true;
}

// ---------------- 拉取流程 ----------------
void fail(Snapshot s, const char* err) {
  s.busy = false;
  s.ok = false;
  strlcpy(s.err, err, sizeof(s.err));
  publish(s);
}

void do_fetch() {
  Snapshot s = snapshot();
  char key[48], city[32];
  uint32_t cfg = 0;
  taskENTER_CRITICAL(&s_mux);
  strlcpy(key, s_key, sizeof(key));
  strlcpy(city, s_city, sizeof(city));
  cfg = s_cfg_seq;
  taskEXIT_CRITICAL(&s_mux);

  s.key_set = key[0] != 0;
  strlcpy(s.city, city, sizeof(s.city));
  if (key[0]) s.err[0] = 0;
  s.busy = true;
  publish(s);

  if (!key[0]) {
    s.busy = false;
    s.ok = false;
    s.key_set = false;
    s.has_data = false;
    s.upd_hh = s.upd_mm = -1;
    strlcpy(s.err, "未设置密钥", sizeof(s.err));
    publish(s);
    return;
  }

  if (!s_rx) s_rx = (char*)heap_caps_malloc(kRxCap, MALLOC_CAP_SPIRAM);
  if (!s_rx) return fail(s, "内存不足");

  char city_enc[96];
  url_encode(city, city_enc, sizeof(city_enc));

  char err[40] = "";
  int st = 0;
  char text[24] = "";
  int temp = 0;
  Day days[3] = {};
  int high = 0, low = 0, hum = 0, wind = 0;

  if (!fetch_api("now.json", key, city_enc, &st, err, sizeof(err))) return fail(s, err);
  if (!parse_now(text, sizeof(text), &temp)) return fail(s, "响应格式异常");
  int uh = -1, um = -1;
  {
    const char* lu = strstr(s_rx, "\"last_update\":\"");
    if (lu) {
      const char* tp = lu + 15;  // "last_update":" 之后是 2026-10-25T11:46:00+08:00
      if (strlen(tp) >= 16 && tp[10] == 'T') {
        uh = atoi(tp + 11);
        um = atoi(tp + 14);
      }
    }
  }
  if (!fetch_api("daily.json?start=0&days=3", key, city_enc, &st, err, sizeof(err))) return fail(s, err);
  if (!parse_daily(days, &high, &low, &hum, &wind)) return fail(s, "预报数据不完整");

  taskENTER_CRITICAL(&s_mux);
  const bool changed = (s_cfg_seq != cfg);
  taskEXIT_CRITICAL(&s_mux);
  if (changed) return;  // 拉取途中网页改了密钥/城市，丢弃本次结果

  int hh = uh, mm = um;
  if (hh < 0) {
    struct tm lt;
    if (app_time::local_now(&lt)) { hh = lt.tm_hour; mm = lt.tm_min; }
  }

  s = snapshot();
  s.busy = false;
  s.ok = true;
  // 每次天气 HTTPS 拉取成功都做一次 DMA 重同步：网页“保存并立即刷新”
  // 或定时刷新都会产生 TLS/网络突发，屏幕可能偏，拉完立即拉正。
  printf("weather: fetch resync\n");
  panel_restart();
  s.key_set = true;
  s.has_data = true;
  s.err[0] = 0;
  s.upd_hh = hh;
  s.upd_mm = mm;
  strlcpy(s.city, city, sizeof(s.city));
  strlcpy(s.now_text, text, sizeof(s.now_text));
  s.now_temp = temp;
  for (int i = 0; i < 3; ++i) s.day[i] = days[i];
  s.today_high = high;
  s.today_low = low;
  s.humidity = hum;
  s.wind = wind;
  publish(s);
  WXLOG("[wx] ok: %s %dC / today %d~%d hum=%d wind=%d upd=%02d:%02d\n",
        s.now_text, s.now_temp, s.today_low, s.today_high, s.humidity, s.wind, hh, mm);
}

void weather_task(void*) {
  for (;;) {
    Snapshot s = snapshot();
    if (!s.key_set) {
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(s_refresh_ms));
      continue;
    }
    // 等 STA 拿到 IP 再拉：开机时 WiFi 未连上会白白失败一次（还会把 HTTPS 误降级成 HTTP）
    if (strcmp(web_admin::wifi_state(), "CONNECTED") != 0) {
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));
      continue;
    }
    do_fetch();
    s = snapshot();
    uint32_t wait = s_refresh_ms;
    if (!s.has_data) wait = 20000;  // 失败：尽快补拉，别等 30 分钟
    else if (!s.ok) {
      if (strstr(s.err, "密钥无效") || strstr(s.err, "城市未找到")) wait = 600000;
      else wait = 60000;
    }
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait));
  }
}

}  // namespace

void begin() {
  nvs_load();
  Snapshot s = {};
  s.key_set = s_key[0] != 0;
  strlcpy(s.city, s_city, sizeof(s.city));
  s.upd_hh = s.upd_mm = -1;
  if (!s.key_set) strlcpy(s.err, "未设置密钥", sizeof(s.err));
  publish(s);


  if (xTaskCreateWithCaps(weather_task, "weather", 12288, nullptr, 2, &s_task,
                          MALLOC_CAP_SPIRAM) != pdPASS) {
    xTaskCreate(weather_task, "weather", 12288, nullptr, 2, &s_task);
  }
  printf("weather: task started (key %s, city %s)\n", s_key[0] ? "set" : "none", s_city);
}

Snapshot snapshot() {
  Snapshot s;
  taskENTER_CRITICAL(&s_mux);
  s = s_snap;
  taskEXIT_CRITICAL(&s_mux);
  return s;
}

void set_config(const char* key, const char* city) {
  Snapshot s = snapshot();
  taskENTER_CRITICAL(&s_mux);
  if (key != nullptr) strlcpy(s_key, key, sizeof(s_key));  // nullptr = 只改城市，保留密钥
  if (city && city[0]) strlcpy(s_city, city, sizeof(s_city));
  ++s_cfg_seq;
  const bool has = s_key[0] != 0;
  s.key_set = has;
  strlcpy(s.city, s_city, sizeof(s.city));
  if (!has) {
    s.has_data = false;
    s.ok = false;
    s.now_text[0] = 0;
    s.now_temp = 0;
    s.upd_hh = s.upd_mm = -1;
    for (int i = 0; i < 3; ++i) s.day[i] = Day{};
    strlcpy(s.err, "未设置密钥", sizeof(s.err));
  }
  taskEXIT_CRITICAL(&s_mux);
  publish(s);
  nvs_save();
  printf("weather: config saved (key %s, city %s)\n", has ? "set" : "none", s_city);
  if (s_task) xTaskNotifyGive(s_task);
}

void request_refresh() {
  if (s_task) xTaskNotifyGive(s_task);
}

void set_interval_min(int minutes) {
  if (minutes < 5) minutes = 5;
  if (minutes > 720) minutes = 720;
  s_refresh_ms = (uint32_t)minutes * 60000u;
  nvs_save();
  // 不再额外 notify：saveWeather 已经走 set_config（会唤醒任务拉一次），
  // 两次 notify 会让任务连续拉两次，增加一次 TLS/网络突发。
  printf("weather: interval %d min\n", minutes);
}

int interval_min() { return (int)(s_refresh_ms / 60000u); }

}  // namespace weather