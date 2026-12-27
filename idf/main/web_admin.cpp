// web_admin.cpp — 见 web_admin.h
// 热点 CPM-xxxxxx（开放），后台 http://192.168.4.1 ；STA+NTP 按配置自动启用。
#include "web_admin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_time.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_spiffs.h"
#include "esp_vfs.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/ip4_addr.h"
#include "nvs_flash.h"

#include "meas.h"
#include "page_order.h"
#include "panel_lcd.h"
#include "weather.h"

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");

namespace web_admin {
namespace {

constexpr const char* kNvs = "cpm";
char s_ap_ssid[20] = "CPM-??????";
char s_sta_ip[18] = "-";
char s_ssid[33] = "";
char s_pass[65] = "";
int s_state = 0;  // 0 OFF 1 CONNECTING 2 CONNECTED 3 RETRY 4 FAIL
int s_retry = 0;
bool s_sntp_started = false;
bool s_sntp_ok = false;
int s_bl_pct = -1;
int s_refresh_ms = 1000;  // V77：屏幕数据刷新间隔 100/500/1000ms（网页可选）
void (*s_refresh_cb)(int) = nullptr;
char s_msg[128] = "今天也要一起吃饭";
char s_msg_time[8] = "--:--";
int64_t s_ann = 0;  // 0 = 未设置（用占位 2024-05-20）
// 四页显示顺序（逻辑 ID，默认 时间/天气/四路/八口）
uint8_t s_order[PG_COUNT] = {PG_TIME, PG_WEATHER, PG_ROUTE, PG_PORTS};
volatile bool s_scan_done = false;  // SCAN_DONE 事件闸门（get_ap_records 在扫描未完成时会阻塞 httpd 线程）
bool s_scan_resync = false;         // 本次扫描完成后做一次 DMA 重同步
httpd_handle_t s_httpd = nullptr;
esp_timer_handle_t s_ip_rs = nullptr;  // 兼容保留：V71 起只记录，不再重启 DMA
esp_timer_handle_t s_wifi_retry = nullptr;  // 30s 周期兜底重连（路由器慢启动/偶发连不上）

const char* state_str() {
  switch (s_state) {
    case 1: return "CONNECTING";
    case 2: return "CONNECTED";
    case 3: return "RETRY";
    case 4: return "FAIL";
    default: return "OFF";
  }
}

void json_escape(const char* s, char* out, size_t n);  // 定义在扫描段落

// ---------------- NVS ----------------
void nvs_load() {
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READONLY, &h) != ESP_OK) return;
  size_t n = sizeof(s_ssid);
  if (nvs_get_str(h, "ssid", s_ssid, &n) != ESP_OK) s_ssid[0] = 0;
  n = sizeof(s_pass);
  if (nvs_get_str(h, "pass", s_pass, &n) != ESP_OK) s_pass[0] = 0;
  uint8_t bl = 0;
  if (nvs_get_u8(h, "bl", &bl) == ESP_OK) s_bl_pct = bl;
  int32_t rms = 0;
  if (nvs_get_i32(h, "refms", &rms) == ESP_OK &&
      (rms == 100 || rms == 500 || rms == 1000)) {
    s_refresh_ms = (int)rms;
  }
  n = sizeof(s_msg);
  if (nvs_get_str(h, "msg", s_msg, &n) != ESP_OK) strlcpy(s_msg, "今天也要一起吃饭", sizeof(s_msg));
  n = sizeof(s_msg_time);
  if (nvs_get_str(h, "msgt", s_msg_time, &n) != ESP_OK) strlcpy(s_msg_time, "--:--", sizeof(s_msg_time));
  int32_t ann_days = 0;
  if (nvs_get_i32(h, "ann", &ann_days) == ESP_OK && ann_days > 0) {
    s_ann = (int64_t)ann_days * 86400;  // 存"自 1970 起的天数"，避免 2038 截断
  }
  uint32_t packed = 0;
  if (nvs_get_u32(h, "order", &packed) == ESP_OK) {
    const uint8_t o[PG_COUNT] = {(uint8_t)(packed >> 24), (uint8_t)(packed >> 16),
                                 (uint8_t)(packed >> 8), (uint8_t)packed};
    if (page_order_valid(o)) memcpy(s_order, o, sizeof(s_order));
  }
  nvs_close(h);
}

void nvs_save_order() {
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READWRITE, &h) != ESP_OK) return;
  const uint32_t packed = ((uint32_t)s_order[0] << 24) | ((uint32_t)s_order[1] << 16) |
                          ((uint32_t)s_order[2] << 8) | (uint32_t)s_order[3];
  nvs_set_u32(h, "order", packed);
  nvs_commit(h);
  nvs_close(h);
}

void nvs_save_wifi(const char* ssid, const char* pass) {
  strlcpy(s_ssid, ssid, sizeof(s_ssid));
  strlcpy(s_pass, pass, sizeof(s_pass));
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_str(h, "ssid", s_ssid);
  nvs_set_str(h, "pass", s_pass);
  nvs_commit(h);
  nvs_close(h);
}

// ---------------- SNTP ----------------
void sntp_cb(struct timeval*) {
  s_sntp_ok = true;
  app_time::mark_ntp_synced();
  time_t now = 0;
  time(&now);
  printf("web: sntp synced (epoch %lld)\n", (long long)now);
}

void sntp_start() {
  if (s_sntp_started) return;
  s_sntp_started = true;
  // v6.1 API：esp_sntp_config_t（esp_netif 组件，头文件 esp_netif_sntp.h）
  // 坑：零初始化时 start=false，只初始化不轮询（官方宏会置 true）——必须显式 start
  esp_sntp_config_t cfg = {};
  cfg.start = true;
  cfg.sync_cb = sntp_cb;
  cfg.num_of_servers = 3;
  cfg.servers[0] = "ntp.aliyun.com";
  cfg.servers[1] = "pool.ntp.org";
  cfg.servers[2] = "time.windows.com";
  esp_netif_sntp_init(&cfg);
  printf("web: sntp started\n");
}

void ip_rs_cb(void*) {
  // V71：只记录，不重启 DMA（重启可能造成整幅偏移；bounce 已吸收网络毛刺）
  printf("web: post-wifi resync skipped\n");
}

void wifi_retry_cb(void*) {
  if (!s_ssid[0] || s_state == 2) return;
  printf("web: wifi retry (state=%d)\n", s_state);
  s_retry = 0;
  s_state = 3;
  esp_wifi_set_max_tx_power(20 * 4);  // 重连用 20dBm，连上后再降 10
  esp_wifi_connect();
}

// ---------------- 事件 ----------------
void on_event(void*, esp_event_base_t base, int32_t id, void* event_data) {
  if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
    s_scan_done = true;
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    esp_wifi_set_max_tx_power(20 * 4);  // 关联/重连阶段用 20dBm
    if (s_retry < 20) {
      ++s_retry;
      s_state = 3;
      esp_wifi_connect();
    } else {
      s_state = 4;
    }
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    const ip_event_got_ip_t* ev = (const ip_event_got_ip_t*)event_data;
    snprintf(s_sta_ip, sizeof(s_sta_ip), IPSTR, IP2STR(&ev->ip_info.ip));
    s_state = 2;
    s_retry = 0;
    printf("web: wifi connected, ip=%s\n", s_sta_ip);
    esp_wifi_set_max_tx_power(10 * 4);  // 连上后降到 10dBm，减少 RF 对屏的干扰
    printf("web: wifi tx -> 10dBm (connected)\n");
    if (s_ip_rs) esp_timer_start_once(s_ip_rs, 3000000);  // V71：仅日志，不重启
    sntp_start();
  }
}

// ---------------- HTTP 辅助 ----------------
bool body_of(httpd_req_t* req, char* out, size_t n) {
  const int len = req->content_len;
  if (len <= 0 || (size_t)len >= n) return false;
  const int got = httpd_req_recv(req, out, len);
  if (got != len) return false;
  out[got] = 0;
  return true;
}

bool jstr(const char* body, const char* key, char* out, size_t n) {
  char pat[24];
  snprintf(pat, sizeof(pat), "\"%s\":\"", key);
  const char* p = strstr(body, pat);
  if (!p) return false;
  p += strlen(pat);
  size_t i = 0;
  while (*p && *p != '"' && i + 1 < n) out[i++] = *p++;
  out[i] = 0;
  return true;
}

bool jint(const char* body, const char* key, long* out) {
  char pat[24];
  snprintf(pat, sizeof(pat), "\"%s\":", key);
  const char* p = strstr(body, pat);
  if (!p) return false;
  *out = strtol(p + strlen(pat), nullptr, 10);
  return true;
}

// ---------------- 处理器（一律无捕获，可转函数指针）----------------
esp_err_t index_get(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html");
  httpd_resp_send(req, index_html_start, index_html_end - index_html_start);
  return ESP_OK;
}

// epoch 天数 -> Y-M-D（civil_from_days，days-from-civil 的逆运算）
void civil_from_days(int64_t z, int& y, int& m, int& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const int64_t doe = z - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t yy = yoe + era * 400;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  d = (int)(doy - (153 * mp + 2) / 5 + 1);
  m = (int)(mp + (mp < 10 ? 3 : -9));
  y = (int)(yy + (m <= 2));
}

esp_err_t status_get(httpd_req_t* req) {
  struct tm lt;
  const bool ok = app_time::local_now(&lt);
  char timebuf[24] = "--:--:--";
  if (ok) strftime(timebuf, sizeof(timebuf), "%Y-%m-%d %H:%M:%S", &lt);
  // 信号强度（仅 STA 已连时有意义）
  static wifi_ap_record_t apinfo;  // ~1.8KB，避免压 4K+ 栈
  int rssi = 0;
  if (s_state == 2 && esp_wifi_sta_get_ap_info(&apinfo) == ESP_OK) rssi = apinfo.rssi;
  const uint32_t up_s = (uint32_t)(esp_timer_get_time() / 1000000LL);
  const uint32_t heap_int = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  const uint32_t heap_ps = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  // 用户数据存储空间：挂载 spiffs 数据分区（1.5MB），报已用/总量
  static bool s_fs = false;
  if (!s_fs) {
    esp_vfs_spiffs_conf_t c = {.base_path = "/data", .partition_label = "spiffs",
                               .max_files = 2, .format_if_mount_failed = true};
    if (esp_vfs_spiffs_register(&c) == ESP_OK) s_fs = true;
  }
  size_t sto_total = 0, sto_used = 0;
  if (s_fs) esp_spiffs_info("spiffs", &sto_total, &sto_used);
  int ay = 2024, am = 5, ad = 20;  // 占位默认（与屏幕一致）
  if (s_ann > 0) civil_from_days(s_ann / 86400, ay, am, ad);
  char msg_esc[256];
  json_escape(s_msg, msg_esc, sizeof(msg_esc));
  char buf[560];
  snprintf(buf, sizeof(buf),
           "{\"time\":\"%s\",\"time_ok\":%s,\"src\":\"%s\","
           "\"wifi\":\"%s\",\"ssid\":\"%s\",\"ip\":\"%s\",\"ap\":\"%s\","
           "\"tz_min\":%d,\"ntp\":%s,\"bl\":%d,"
           "\"rssi\":%d,\"up_s\":%lu,\"heap_int\":%lu,\"heap_ps\":%lu,"
           "\"sto_total\":%lu,\"sto_used\":%lu,"
           "\"ann\":\"%04d-%02d-%02d\",\"msg\":\"%s\"}",
           timebuf, ok ? "true" : "false", app_time::source(), state_str(),
           s_ssid, s_sta_ip, s_ap_ssid, app_time::tz_min(),
           s_sntp_ok ? "true" : "false", bl_get() * 100 / 255,
           rssi, (unsigned long)up_s, (unsigned long)heap_int, (unsigned long)heap_ps,
           (unsigned long)sto_total, (unsigned long)sto_used,
           ay, am, ad, msg_esc);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, buf, strlen(buf));
  return ESP_OK;
}

esp_err_t page_order_get(httpd_req_t* req) {
  char buf[72];
  snprintf(buf, sizeof(buf), "{\"order\":[%u,%u,%u,%u]}",
           (unsigned)s_order[0], (unsigned)s_order[1],
           (unsigned)s_order[2], (unsigned)s_order[3]);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, buf, strlen(buf));
  return ESP_OK;
}

esp_err_t page_order_post(httpd_req_t* req) {
  char body[128];
  if (!body_of(req, body, sizeof(body))) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
    return ESP_OK;
  }
  long p[4] = {0, 0, 0, 0};
  if (!jint(body, "p0", &p[0]) || !jint(body, "p1", &p[1]) ||
      !jint(body, "p2", &p[2]) || !jint(body, "p3", &p[3])) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
    return ESP_OK;
  }
  const uint8_t o[PG_COUNT] = {(uint8_t)p[0], (uint8_t)p[1], (uint8_t)p[2], (uint8_t)p[3]};
  if (!page_order_valid(o) || !set_page_order(o)) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
    return ESP_OK;
  }
  printf("web: page order -> %u,%u,%u,%u\n", o[0], o[1], o[2], o[3]);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, "{\"ok\":true}", 11);
  return ESP_OK;
}

esp_err_t meas_get(httpd_req_t* req) {
  const meas::Snapshot s = meas::snapshot();
  char buf[1024];
  int n = snprintf(buf, sizeof(buf),
                   "{\"ina_ok\":%s,\"tmp_ok\":%s,\"vin\":%.2f,\"iin\":%.2f,"
                   "\"pin\":%.2f,\"temp\":%.1f,\"ports\":[",
                   s.ina_ok ? "true" : "false", s.tmp_ok ? "true" : "false",
                   s.in_voltage, s.in_current, s.in_power, s.temperature);
  for (int i = 0; i < 8 && n > 0 && n < (int)sizeof(buf) - 128; ++i) {
    const meas::Port& p = s.ports[i];
    n += snprintf(buf + n, sizeof(buf) - (size_t)n,
                  "%s{\"v\":%.2f,\"i\":%.3f,\"p\":%.1f,\"on\":%s,\"present\":%s,\"proto\":%u}",
                  i ? "," : "", p.voltage, p.current, p.voltage * p.current,
                  p.active ? "true" : "false", p.present ? "true" : "false",
                  (unsigned)(i < 4 ? s.proto[i] : s.proto[i - 4]));
  }
  if (n > 0 && n < (int)sizeof(buf) - 4) {
    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "]}");
  }
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, buf, strlen(buf));
  return ESP_OK;
}

esp_err_t settings_post(httpd_req_t* req) {
  char body[512];
  if (!body_of(req, body, sizeof(body))) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
    return ESP_OK;
  }
  char ssid[33] = "", pass[65] = "";
  long tz = app_time::tz_min();
  jstr(body, "ssid", ssid, sizeof(ssid));
  jstr(body, "pass", pass, sizeof(pass));
  jint(body, "tz_min", &tz);
  nvs_save_wifi(ssid, pass);
  app_time::set_tz_min((int)tz);
  if (ssid[0]) {
    wifi_config_t sta = {};
    strlcpy((char*)sta.sta.ssid, ssid, sizeof(sta.sta.ssid));
    strlcpy((char*)sta.sta.password, pass, sizeof(sta.sta.password));
    esp_wifi_set_config(WIFI_IF_STA, &sta);
    s_retry = 0;
    s_state = 1;
    esp_wifi_disconnect();
    esp_wifi_connect();
    printf("web: wifi -> \"%s\"\n", ssid);
  }
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, "{\"ok\":true}", 11);
  return ESP_OK;
}

esp_err_t time_post(httpd_req_t* req) {
  char body[128];
  if (!body_of(req, body, sizeof(body))) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
    return ESP_OK;
  }
  // epoch 毫秒 ~1.7e12，**必须 long long**（32 位 long 溢出曾导致校时永远失败）
  long long ms = 0;
  if (sscanf(body, "{\"epoch_ms\":%lld", &ms) != 1 || ms <= 0) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
    return ESP_OK;
  }
  app_time::set_manual((int64_t)(ms / 1000));
  printf("web: manual time set (%lld)\n", ms);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, "{\"ok\":true}", 11);
  return ESP_OK;
}

esp_err_t bl_post(httpd_req_t* req) {
  char body[64];
  if (!body_of(req, body, sizeof(body))) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
    return ESP_OK;
  }
  long pct = 0;
  if (sscanf(body, "{\"bl\":%ld", &pct) != 1 || pct < 0 || pct > 100) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
    return ESP_OK;
  }
  bl_set((uint8_t)(pct * 255 / 100));
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READWRITE, &h) == ESP_OK) {
    nvs_set_u8(h, "bl", (uint8_t)pct);
    nvs_commit(h);
    nvs_close(h);
  }
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, "{\"ok\":true}", 11);
  return ESP_OK;
}

// V77：屏幕数据刷新间隔（100/500/1000ms），网页可选，NVS 持久化。
esp_err_t refresh_get(httpd_req_t* req) {
  char buf[40];
  snprintf(buf, sizeof(buf), "{\"ms\":%d}", s_refresh_ms);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_sendstr(req, buf);
  return ESP_OK;
}

esp_err_t refresh_post(httpd_req_t* req) {
  char body[64];
  if (!body_of(req, body, sizeof(body))) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
    return ESP_OK;
  }
  long ms = 0;
  if (sscanf(body, "{\"ms\":%ld", &ms) != 1 ||
      (ms != 100 && ms != 500 && ms != 1000)) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
    return ESP_OK;
  }
  s_refresh_ms = (int)ms;
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READWRITE, &h) == ESP_OK) {
    nvs_set_i32(h, "refms", (int32_t)ms);
    nvs_commit(h);
    nvs_close(h);
  }
  meas::set_period_ms((int)ms);
  if (s_refresh_cb) s_refresh_cb((int)ms);
  printf("web: refresh interval -> %ld ms\n", ms);
  char buf[40];
  snprintf(buf, sizeof(buf), "{\"ok\":true,\"ms\":%ld}", ms);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_sendstr(req, buf);
  return ESP_OK;
}

// "YYYY-MM-DD"（UTC）-> epoch 秒（days-from-civil 算法，无库依赖）
int64_t parse_date(const char* s) {
  int y = 0, m = 0, d = 0;
  if (sscanf(s, "%d-%d-%d", &y, &m, &d) != 3) return 0;
  if (y < 1970 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
  y -= (m <= 2);
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const int64_t days = era * 146097 + doe - 719468;
  return days * 86400;
}

esp_err_t couple_post(httpd_req_t* req) {
  char body[512];
  if (!body_of(req, body, sizeof(body))) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
    return ESP_OK;
  }
  char msg[128] = "", ann[16] = "";
  jstr(body, "msg", msg, sizeof(msg));
  jstr(body, "ann", ann, sizeof(ann));
  if (msg[0]) strlcpy(s_msg, msg, sizeof(s_msg));

  // 留言时间 = 当前北京时间 HH:MM
  time_t t8 = (time_t)(app_time::epoch_sec_now() + 8LL * 3600);
  struct tm lt;
  gmtime_r(&t8, &lt);
  snprintf(s_msg_time, sizeof(s_msg_time), "%02d:%02d", lt.tm_hour, lt.tm_min);

  int64_t ann_ep = ann[0] ? parse_date(ann) : s_ann;
  if (ann_ep > 0) s_ann = ann_ep;

  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READWRITE, &h) == ESP_OK) {
    nvs_set_str(h, "msg", s_msg);
    nvs_set_str(h, "msgt", s_msg_time);
    nvs_set_i32(h, "ann", (int32_t)(s_ann / 86400));
    nvs_commit(h);
    nvs_close(h);
  }
  printf("web: couple msg=\"%s\" ann=%lld\n", s_msg, (long long)s_ann);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, "{\"ok\":true}", 11);
  return ESP_OK;
}

// ---------------- 天气（心知）----------------
esp_err_t weather_get(httpd_req_t* req) {
  const weather::Snapshot w = weather::snapshot();
  char city[96], text[96], err[128], upd[16];
  json_escape(w.city, city, sizeof(city));
  json_escape(w.now_text, text, sizeof(text));
  json_escape(w.err, err, sizeof(err));
  if (w.upd_hh >= 0) snprintf(upd, sizeof(upd), "%02d:%02d", w.upd_hh, w.upd_mm);
  else strlcpy(upd, "-", sizeof(upd));
  char buf[640];
  snprintf(buf, sizeof(buf),
           "{\"key_set\":%s,\"busy\":%s,\"ok\":%s,\"has_data\":%s,\"err\":\"%s\","
           "\"city\":\"%s\",\"temp\":%d,\"text\":\"%s\",\"high\":%d,\"low\":%d,"
           "\"hum\":%d,\"wind\":%d,\"upd\":\"%s\",\"seq\":%lu,\"interval\":%d}",
           w.key_set ? "true" : "false", w.busy ? "true" : "false",
           w.ok ? "true" : "false", w.has_data ? "true" : "false", err,
           city, w.now_temp, text, w.today_high, w.today_low, w.humidity, w.wind,
           upd, (unsigned long)w.seq, weather::interval_min());
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, buf, strlen(buf));
  return ESP_OK;
}

esp_err_t weather_post(httpd_req_t* req) {
  char body[320];
  if (!body_of(req, body, sizeof(body))) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
    return ESP_OK;
  }
  char key[48] = "", city[32] = "";
  long iv = -1;
  jstr(body, "key", key, sizeof(key));
  jstr(body, "city", city, sizeof(city));
  const bool has_iv = jint(body, "interval", &iv);
  const bool clear = strstr(body, "\"clear\":true") != nullptr;
  if (clear) {
    weather::set_config("", city);
  } else if (key[0]) {
    weather::set_config(key, city);
  } else {
    weather::set_config(nullptr, city);  // 留空 = 保留原密钥，只改城市
  }
  if (has_iv) weather::set_interval_min((int)iv);
  printf("web: weather config updated (key %s, city \"%s\", interval %ld)\n",
         (clear || key[0]) ? (clear ? "cleared" : "set") : "kept", city, iv);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, "{\"ok\":true}", 11);
  return ESP_OK;
}

// ---------------- WiFi 扫描 ----------------
void json_escape(const char* s, char* out, size_t n) {
  size_t j = 0;
  for (size_t i = 0; s[i] && j + 2 < n; ++i) {
    const char c = s[i];
    if (c == '"' || c == '\\') out[j++] = '\\';
    if ((unsigned char)c < 0x20) continue;
    out[j++] = c;
  }
  out[j] = 0;
}

// 扫描必须异步：esp_wifi_scan_start(block=true) 期间设备跳信道搜网，AP 停发，
// TCP 连接在黑障期直接死掉（实测同步挂 HTTP 等 20s 超时）。标准做法=立即返回+前端轮询。
esp_err_t wifiscan_get(httpd_req_t* req) {
  wifi_scan_config_t sc = {};
  sc.show_hidden = false;
  sc.scan_time.active = {.min = 0, .max = 60};
  s_scan_done = false;
  s_scan_resync = true;
  const esp_err_t err = esp_wifi_scan_start(&sc, false);  // 非阻塞
  char buf[64];
  snprintf(buf, sizeof(buf), "{\"ok\":%s}", err == ESP_OK ? "true" : "false");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, buf, strlen(buf));
  return ESP_OK;
}

esp_err_t wifiscan_result_get(httpd_req_t* req) {
  if (s_scan_done && s_scan_resync) {
    s_scan_resync = false;
    printf("web: wifi scan done (no DMA restart)\n");
  }
  if (!s_scan_done) {  // 未完成绝不调 get_ap_records（会阻塞 httpd 唯一工作线程 -> 全站死锁）
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"done\":false}", 14);
    return ESP_OK;
  }
  // recs 必须静态：wifi_ap_record_t ~1.8KB/条，httpd 栈只有 4KB（曾栈溢出返回空 200）
  static wifi_ap_record_t recs[16];
  uint16_t n = 16;
  char buf[2400];
  int off;
  const esp_err_t err = esp_wifi_scan_get_ap_records(&n, recs);
  if (err != ESP_OK) {  // 已消费过/无结果
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"done\":true,\"aps\":[]}", 24);
    return ESP_OK;
  }
  if (err != ESP_OK) {
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"done\":true,\"aps\":[]}", 24);
    return ESP_OK;
  }
  off = snprintf(buf, sizeof(buf), "{\"done\":true,\"aps\":[");
  for (uint16_t i = 0; i < n; ++i) {
    char esc[40];
    json_escape((const char*)recs[i].ssid, esc, sizeof(esc));
    off += snprintf(buf + off, sizeof(buf) - off, "%s{\"ssid\":\"%s\",\"rssi\":%d,\"lock\":%s}",
                    i ? "," : "", esc, recs[i].rssi,
                    recs[i].authmode != WIFI_AUTH_OPEN ? "true" : "false");
    if (off > (int)sizeof(buf) - 80) break;
  }
  snprintf(buf + off, sizeof(buf) - off, "]}");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, buf, strlen(buf));
  return ESP_OK;
}

}  // namespace

// ---------------------------------------------------------------------------
bool begin() {
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  nvs_load();
  app_time::init();

  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr));
  ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr));

  wifi_init_config_t wic = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&wic));
  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));

  // AP：名字取 MAC 后 3 字节
  uint8_t mac[6] = {};
  esp_wifi_get_mac(WIFI_IF_AP, mac);
  snprintf(s_ap_ssid, sizeof(s_ap_ssid), "CPM-%02X%02X%02X", mac[3], mac[4], mac[5]);
  wifi_config_t ap = {};
  strlcpy((char*)ap.ap.ssid, s_ap_ssid, sizeof(ap.ap.ssid));
  ap.ap.channel = 1;
  ap.ap.max_connection = 2;
  ap.ap.authmode = WIFI_AUTH_OPEN;
  esp_netif_create_default_wifi_ap();  // v6 返回 esp_netif_t*，不能套 ESP_ERROR_CHECK
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));

  // STA：有存过配置就连
  esp_netif_create_default_wifi_sta();
  if (s_ssid[0]) {
    wifi_config_t sta = {};
    strlcpy((char*)sta.sta.ssid, s_ssid, sizeof(sta.sta.ssid));
    strlcpy((char*)sta.sta.password, s_pass, sizeof(sta.sta.password));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
    s_state = 1;
  }

  {
    esp_timer_create_args_t ta = {};
    ta.callback = ip_rs_cb;
    ta.name = "ip_rs";
    esp_timer_create(&ta, &s_ip_rs);

    esp_timer_create_args_t tr = {};
    tr.callback = wifi_retry_cb;
    tr.name = "wifi_retry";
    esp_timer_create(&tr, &s_wifi_retry);
  }
  ESP_ERROR_CHECK(esp_wifi_start());

  // 关联阶段用 20dBm（连不上网时优先保证连上）；拿到 IP 后降到 10dBm
  // 减少 RF 对 RGB 屏的干扰；断线重连再临时回 20dBm。
  {
    const esp_err_t txrc = esp_wifi_set_max_tx_power(20 * 4);
    int8_t txnow = 0;
    esp_wifi_get_max_tx_power(&txnow);
    printf("web: wifi tx 20dBm for association (rc=%d, now=%.2f dBm)\n",
           (int)txrc, (double)txnow * 0.25);
  }
  // 10s 周期兜底：路由器慢启动/20 次快速重试耗尽后也能自己连回来
  if (s_wifi_retry) esp_timer_start_periodic(s_wifi_retry, 10ULL * 1000000ULL);

  printf("web: AP \"%s\" -> http://192.168.4.1  (STA %s)\n",
         s_ap_ssid, s_ssid[0] ? s_ssid : "not configured");

  // HTTP 服务
  httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
  hc.stack_size = 6144;       // 默认 4K，扫描结果 JSON 组包余量
  hc.max_uri_handlers = 16;   // 默认 8：加天气/测量/页面顺序后必须扩，否则后注册的路由静默失败
  if (httpd_start(&s_httpd, &hc) != ESP_OK) {
    printf("web: httpd start failed\n");
    return false;
  }
  const httpd_uri_t u_index = {.uri = "/", .method = HTTP_GET, .handler = index_get, .user_ctx = nullptr};
  const httpd_uri_t u_status = {.uri = "/api/status", .method = HTTP_GET, .handler = status_get, .user_ctx = nullptr};
  const httpd_uri_t u_scan = {.uri = "/api/wifiscan", .method = HTTP_GET, .handler = wifiscan_get, .user_ctx = nullptr};
  const httpd_uri_t u_scanr = {.uri = "/api/wifiscan/result", .method = HTTP_GET, .handler = wifiscan_result_get, .user_ctx = nullptr};
  const httpd_uri_t u_settings = {.uri = "/api/settings", .method = HTTP_POST, .handler = settings_post, .user_ctx = nullptr};
  const httpd_uri_t u_time = {.uri = "/api/time", .method = HTTP_POST, .handler = time_post, .user_ctx = nullptr};
  const httpd_uri_t u_bl = {.uri = "/api/backlight", .method = HTTP_POST, .handler = bl_post, .user_ctx = nullptr};
  const httpd_uri_t u_couple = {.uri = "/api/couple", .method = HTTP_POST, .handler = couple_post, .user_ctx = nullptr};
  const httpd_uri_t u_wx = {.uri = "/api/weather", .method = HTTP_GET, .handler = weather_get, .user_ctx = nullptr};
  const httpd_uri_t u_wx_post = {.uri = "/api/weather", .method = HTTP_POST, .handler = weather_post, .user_ctx = nullptr};
  const httpd_uri_t u_order = {.uri = "/api/page_order", .method = HTTP_GET, .handler = page_order_get, .user_ctx = nullptr};
  const httpd_uri_t u_order_post = {.uri = "/api/page_order", .method = HTTP_POST, .handler = page_order_post, .user_ctx = nullptr};
  const httpd_uri_t u_meas = {.uri = "/api/meas", .method = HTTP_GET, .handler = meas_get, .user_ctx = nullptr};
  const httpd_uri_t u_refresh = {.uri = "/api/refresh", .method = HTTP_GET, .handler = refresh_get, .user_ctx = nullptr};
  const httpd_uri_t u_refresh_post = {.uri = "/api/refresh", .method = HTTP_POST, .handler = refresh_post, .user_ctx = nullptr};
  httpd_register_uri_handler(s_httpd, &u_index);
  httpd_register_uri_handler(s_httpd, &u_status);
  httpd_register_uri_handler(s_httpd, &u_scan);
  httpd_register_uri_handler(s_httpd, &u_scanr);
  httpd_register_uri_handler(s_httpd, &u_settings);
  httpd_register_uri_handler(s_httpd, &u_time);
  httpd_register_uri_handler(s_httpd, &u_bl);
  httpd_register_uri_handler(s_httpd, &u_refresh);
  httpd_register_uri_handler(s_httpd, &u_refresh_post);
  httpd_register_uri_handler(s_httpd, &u_couple);
  httpd_register_uri_handler(s_httpd, &u_wx);
  httpd_register_uri_handler(s_httpd, &u_wx_post);
  httpd_register_uri_handler(s_httpd, &u_order);
  httpd_register_uri_handler(s_httpd, &u_order_post);
  httpd_register_uri_handler(s_httpd, &u_meas);
  printf("web: httpd ready\n");
  return true;
}

const char* ap_ssid() { return s_ap_ssid; }
const char* wifi_state() { return state_str(); }
const char* sta_ip() { return s_sta_ip; }
bool sntp_synced() { return s_sntp_ok; }
int saved_bl_pct() { return s_bl_pct; }

int refresh_ms() { return s_refresh_ms; }
void set_refresh_cb(void (*cb)(int)) { s_refresh_cb = cb; }

void page_order(uint8_t out[4]) { memcpy(out, s_order, PG_COUNT); }

bool set_page_order(const uint8_t in[4]) {
  if (!page_order_valid(in)) return false;
  memcpy(s_order, in, PG_COUNT);
  nvs_save_order();
  return true;
}
const char* couple_msg() { return s_msg; }
const char* couple_msg_time() { return s_msg_time; }
int64_t couple_ann_epoch() { return s_ann; }

}  // namespace web_admin