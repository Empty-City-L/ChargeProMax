// web_admin.cpp — 见 web_admin.h
// 热点 CPM-xxxxxx（开放），后台 http://192.168.4.1 ；STA+NTP 按配置自动启用。
// V99：STA 连上后热点保留 10 分钟自动关闭（只留 STA），STA 掉线立刻重开，
//      换路由器/改密码导致连不上时不会失联——兜底靠 10s 的 wifi_retry_cb。
#include "web_admin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_time.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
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
#include "cards.h"
#include "custom_cfg.h"
#include "photo_page.h"
#include "fan.h"
#include "fw_version.h"
#include "page_order.h"
#include "storage.h"
#include "panel_lcd.h"
#include "proto.h"
#include "weather.h"

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");
extern const char index_html_gz_start[] asm("_binary_index_html_gz_start");
extern const char index_html_gz_end[] asm("_binary_index_html_gz_end");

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
int s_bc_style = 0;       // V94：大屏时间页样式，0=经典粉底（原来那版）1=蓝白卡片；NVS "bcstyle"
void (*s_refresh_cb)(int) = nullptr;
char s_msg[128] = "今天也要一起吃饭";
char s_msg_time[8] = "--:--";
int64_t s_ann = 0;  // 0 = 未设置（用占位 2024-05-20）
int s_msg_px = 0;   // 首页留言字号，0=默认(30)，可选 22/26/30/36
// 四页显示顺序（逻辑 ID，默认 时间/天气/四路/八口）
uint8_t s_order[PG_COUNT] = {PG_TIME, PG_WEATHER, PG_ROUTE, PG_PORTS, PG_BIGCLOCK,
                             PG_PHOTO, PG_CUSTOM};
volatile bool s_scan_done = false;  // SCAN_DONE 事件闸门（get_ap_records 在扫描未完成时会阻塞 httpd 线程）
bool s_scan_resync = false;         // 本次扫描完成后做一次 DMA 重同步
httpd_handle_t s_httpd = nullptr;
esp_timer_handle_t s_ip_rs = nullptr;  // 兼容保留：V71 起只记录，不再重启 DMA
esp_timer_handle_t s_wifi_retry = nullptr;  // 30s 周期兜底重连（路由器慢启动/偶发连不上）

// V99：热点空闲回收。常开 AP 有两笔代价——开放热点等于一个无密码后门（同楼谁都能进
// 192.168.4.1 改参数/传文件），且 2.4G beacon 每 102ms 一直抢射频。所以连上 LAN 后
// 再留 10 分钟给人调参数，然后停掉 AP 只走 STA；STA 一掉线立刻把 AP 开回来。
constexpr int64_t kApKeepUs = 10LL * 60LL * 1000000LL;   // 连上后保留 10 分钟
constexpr int64_t kApGuardUs = 30LL * 1000000LL;         // 切 STA 后的观察窗，等 STA 重新关联
bool s_ap_on = true;
int64_t s_ap_off_at = 0;      // 0 = 未排期；否则到点关 AP
int64_t s_ap_guard_until = 0; // 刚关掉 AP 的观察窗截止时间
wifi_config_t s_ap_cfg = {};  // 关掉再开回来时重套一次，防止驱动丢 AP 配置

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
  uint8_t bs = 0;
  if (nvs_get_u8(h, "bcstyle", &bs) == ESP_OK && bs <= 1) s_bc_style = bs;
  int32_t mpx = 0;
  if (nvs_get_i32(h, "msgpx", &mpx) == ESP_OK) s_msg_px = (int)mpx;

  n = sizeof(s_msg);
  if (nvs_get_str(h, "msg", s_msg, &n) != ESP_OK) strlcpy(s_msg, "今天也要一起吃饭", sizeof(s_msg));
  n = sizeof(s_msg_time);
  if (nvs_get_str(h, "msgt", s_msg_time, &n) != ESP_OK) strlcpy(s_msg_time, "--:--", sizeof(s_msg_time));
  int32_t ann_days = 0;
  if (nvs_get_i32(h, "ann", &ann_days) == ESP_OK && ann_days > 0) {
    s_ann = (int64_t)ann_days * 86400;  // 存"自 1970 起的天数"，避免 2038 截断
  }
  // 6 页顺序塞进一个 u32 的 6 个 4-bit 槽（页 ID 只有 0..5）。
  // 兼容链：ord6（6 页）→ ord5（5 页，末尾补 PG_PHOTO）→ order（4 页老格式）。
  // 升级到 6 页时不能直接把老 ord5 当 ord6 读：老值第 6 槽是 0，会和时间页撞 ID，
  // 校验不过就会掉回默认顺序，用户自己调的顺序白丢。
  uint32_t packed = 0;
  if (nvs_get_u32(h, "ord7", &packed) == ESP_OK) {
    uint8_t o[PG_COUNT] = {};
    for (int i = 0; i < PG_COUNT; ++i) o[i] = (uint8_t)((packed >> (4 * i)) & 0xF);
    if (page_order_valid(o)) memcpy(s_order, o, sizeof(s_order));
  } else if (nvs_get_u32(h, "ord6", &packed) == ESP_OK) {
    uint8_t o6[6] = {(uint8_t)(packed & 0xF),         (uint8_t)((packed >> 4) & 0xF),
                     (uint8_t)((packed >> 8) & 0xF),  (uint8_t)((packed >> 12) & 0xF),
                     (uint8_t)((packed >> 16) & 0xF), (uint8_t)((packed >> 20) & 0xF)};
    uint8_t seen = 0;
    bool ok6 = true;
    for (int i = 0; i < 6; ++i) {
      if (o6[i] >= PG_CUSTOM || (seen & (1u << o6[i]))) ok6 = false;
      seen |= (uint8_t)(1u << o6[i]);
    }
    if (ok6 && seen == 0x3F) {
      memcpy(s_order, o6, 6);
      s_order[6] = PG_CUSTOM;  // V1.4 新页追加到末尾
    }
  } else if (nvs_get_u32(h, "ord5", &packed) == ESP_OK) {
    uint8_t o5[5] = {(uint8_t)(packed & 0xF), (uint8_t)((packed >> 4) & 0xF),
                     (uint8_t)((packed >> 8) & 0xF), (uint8_t)((packed >> 12) & 0xF),
                     (uint8_t)((packed >> 16) & 0xF)};
    uint8_t seen = 0;
    bool ok5 = true;
    for (int i = 0; i < 5; ++i) {
      if (o5[i] >= PG_PHOTO || (seen & (1u << o5[i]))) ok5 = false;
      seen |= (uint8_t)(1u << o5[i]);
    }
    if (ok5 && seen == 0x1F) {
      memcpy(s_order, o5, 5);
      s_order[5] = PG_PHOTO;   // 新页一律追加到末尾
      s_order[6] = PG_CUSTOM;
    }
  } else if (nvs_get_u32(h, "order", &packed) == ESP_OK) {
    const uint8_t o4[4] = {(uint8_t)(packed >> 24), (uint8_t)(packed >> 16),
                           (uint8_t)(packed >> 8), (uint8_t)packed};
    uint8_t seen = 0;
    bool ok4 = true;
    for (int i = 0; i < 4; ++i) {
      if (o4[i] >= PG_BIGCLOCK || (seen & (1u << o4[i]))) ok4 = false;  // 老格式是 0..3
      seen |= (uint8_t)(1u << o4[i]);
    }
    if (ok4 && seen == 0x0F) {
      memcpy(s_order, o4, 4);
      s_order[4] = PG_BIGCLOCK;  // 老机器只会是 4 页，新页按顺序追加
      s_order[5] = PG_PHOTO;
      s_order[6] = PG_CUSTOM;
    }
  }
  nvs_close(h);
}

void nvs_save_order() {
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READWRITE, &h) != ESP_OK) return;
  uint32_t packed = 0;
  for (int i = 0; i < PG_COUNT; ++i) packed |= (uint32_t)(s_order[i] & 0xF) << (4 * i);
  nvs_set_u32(h, "ord7", packed);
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

// ---------------- V99：热点开关 ----------------
bool ap_client_attached() {
  wifi_sta_list_t list = {};
  if (esp_wifi_ap_get_sta_list(&list) != ESP_OK) return false;
  return list.num > 0;
}

void ap_enable(const char* why) {
  if (s_ap_on) return;
  esp_wifi_set_config(WIFI_IF_AP, &s_ap_cfg);  // 模式重启后重套 SSID/信道/开放认证
  const esp_err_t rc = esp_wifi_set_mode(WIFI_MODE_APSTA);
  s_ap_on = true;
  s_ap_off_at = 0;
  s_ap_guard_until = 0;
  printf("web: softAP back on (%s, rc=%d)\n", why, (int)rc);
}

void ap_disable() {
  if (!s_ap_on) return;
  s_ap_on = false;
  s_ap_off_at = 0;
  s_ap_guard_until = esp_timer_get_time() + kApGuardUs;
  const esp_err_t rc = esp_wifi_set_mode(WIFI_MODE_STA);  // 停播 192.168.4.1，只留 STA
  printf("web: softAP off (ip=%s, rc=%d)\n", s_sta_ip, (int)rc);
}

// 10s 节拍调用：到点关热点；关掉期间一旦 STA 掉了就立刻开回来
void ap_tick() {
  const int64_t now = esp_timer_get_time();
  if (s_ap_on) {
    if (s_state != 2 || s_ap_off_at == 0) return;  // 没连上/没排期，不动
    if (now < s_ap_off_at) return;
    if (ap_client_attached()) {  // 有人正连着热点改配置，别把他踢下去
      s_ap_off_at = now + kApKeepUs;
      printf("web: softAP kept (client attached)\n");
      return;
    }
    ap_disable();
  } else {
    if (s_state == 2) return;            // 还连着，继续只走 STA
    if (now < s_ap_guard_until) return;  // 刚切模式，给 STA 30s 重新关联
    ap_enable("sta lost");               // 真掉线了：宁可多开热点，也不能失联
  }
}

void wifi_retry_cb(void*) {
  ap_tick();  // 热点回收挂在 10s 节拍上，必须放在提前 return 之前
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
    s_ap_off_at = 0;                    // V99：掉线清计时，重连成功后重新给满 10 分钟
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
    // V99：每次拿到 IP 重新排一次"10 分钟后关热点"（AP 已经是关的就别排）
    if (s_ap_on && s_ap_off_at == 0) s_ap_off_at = esp_timer_get_time() + kApKeepUs;
    printf("web: wifi connected, ip=%s\n", s_sta_ip);
    // 连上后降到 10dBm，减少 RF 对屏的干扰。
    // （今晚试过 18dBm：大块传输掉到 1~2KB/s——高功率下屏幕噪声淹掉了 ACK 的接收，
    //   TCP 全靠超时重传。这条功率设置不是可选项，别再动它。）
    esp_wifi_set_max_tx_power(10 * 4);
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

// \uXXXX 解码支持：python/部分客户端的 JSON.stringify 会把中文写成 "\u751f"，
// 不还原就会把字面量存进 NVS，屏幕上就是一串乱码。
bool hex4(const char* p, unsigned* out) {
  unsigned v = 0;
  for (int i = 0; i < 4; ++i) {
    const char c = p[i];
    unsigned d;
    if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
    else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
    else return false;
    v = (v << 4) | d;
  }
  *out = v;
  return true;
}

void utf8_append(char* out, size_t n, size_t* i, unsigned cp) {
  char b[4];
  int len = 0;
  if (cp < 0x80) {
    b[len++] = (char)cp;
  } else if (cp < 0x800) {
    b[len++] = (char)(0xC0 | (cp >> 6));
    b[len++] = (char)(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    b[len++] = (char)(0xE0 | (cp >> 12));
    b[len++] = (char)(0x80 | ((cp >> 6) & 0x3F));
    b[len++] = (char)(0x80 | (cp & 0x3F));
  } else {
    b[len++] = (char)(0xF0 | (cp >> 18));
    b[len++] = (char)(0x80 | ((cp >> 12) & 0x3F));
    b[len++] = (char)(0x80 | ((cp >> 6) & 0x3F));
    b[len++] = (char)(0x80 | (cp & 0x3F));
  }
  for (int k = 0; k < len && *i + 1 < n; ++k) out[(*i)++] = b[k];
}

bool jstr(const char* body, const char* key, char* out, size_t n) {
  char pat[24];
  snprintf(pat, sizeof(pat), "\"%s\":", key);
  const char* p = strstr(body, pat);
  if (!p) return false;
  p += strlen(pat);
  // 容忍冒号后的空白：只认 "key":"v" 会让 {"t": "标题"} 这种合法 JSON 被静忽略
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
  if (*p != '"') return false;
  ++p;
  size_t i = 0;
  while (*p && *p != '"' && i + 1 < n) {
    if (p[0] == '\\') {
      const char e = p[1];
      if (e == 'u') {
        unsigned cp = 0;
        if (!hex4(p + 2, &cp)) break;  // 非法转义：就此截断，不写入垃圾
        p += 6;
        if (cp >= 0xD800 && cp <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {
          unsigned lo = 0;
          if (hex4(p + 2, &lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
            cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
            p += 6;
          }
        }
        utf8_append(out, n, &i, cp);
        continue;
      }
      if (e == 'n') { out[i++] = '\n'; p += 2; continue; }
      if (e == 't') { out[i++] = '\t'; p += 2; continue; }
      if (!e || i + 1 >= n) break;
      out[i++] = e;  // \" \\ \/ 以及未知转义：取转义字符本身
      p += 2;
      continue;
    }
    out[i++] = *p++;
  }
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

// 浮点字段：风扇曲线的温度网页直接发 "40.5" 这种，内部再折算成 0.1℃ 整数。
// 冒号后不是数字（"start":  这种写法）算解析失败，由调用方决定。
bool jfloat(const char* body, const char* key, double* out) {
  char pat[24];
  snprintf(pat, sizeof(pat), "\"%s\":", key);
  const char* p = strstr(body, pat);
  if (!p) return false;
  const char* s = p + strlen(pat);
  char* end = nullptr;
  const double v = strtod(s, &end);
  if (end == s) return false;
  *out = v;
  return true;
}

// 布尔值解析必须容忍冒号后的空格：手写/其它语言的客户端会发 {"on": true}，
// 只认 "on":true 会把"开"静默当成"关"（V80 压力测试实测到）。缺字段一律当解析失败，
// 由调用方回 400 —— 协议开关不能靠默认值猜用户意图。
bool jbool(const char* body, const char* key, bool* out) {
  char pat[24];
  snprintf(pat, sizeof(pat), "\"%s\":", key);
  const char* p = strstr(body, pat);
  if (!p) return false;
  p += strlen(pat);
  while (*p == ' ' || *p == '\t') ++p;
  if (strncmp(p, "true", 4) == 0) { *out = true; return true; }
  if (strncmp(p, "false", 5) == 0) { *out = false; return true; }
  if (p[0] == '1') { *out = true; return true; }
  if (p[0] == '0') { *out = false; return true; }
  return false;
}

// 一律带 Connection: close —— 这台设备 LWIP 只有 10 个 socket、httpd 默认 7 个，
// 浏览器 keep-alive 挂住两个就把整个后台饿死（实测：第 3 个请求就再也不回包，
// 关掉连接才恢复）。轮询型 UI 必须每次请求都释放连接。
void reply_json(httpd_req_t* req, const char* s) {
  httpd_resp_set_hdr(req, "Connection", "close");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_sendstr(req, s);
}

void reply_ok(httpd_req_t* req) { reply_json(req, "{\"ok\":true}"); }

void reply_err(httpd_req_t* req) {
  httpd_resp_set_hdr(req, "Connection", "close");
  httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, nullptr);
}

// ---------------- 处理器（一律无捕获，可转函数指针）----------------
esp_err_t index_get(httpd_req_t* req) {
  httpd_resp_set_hdr(req, "Connection", "close");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  // 内部 RAM 紧张：大块发送与其它连接并发会触发 TCP 重传风暴。浏览器支持 gzip 时
  // 下发 28KB 压缩页（原 92KB），发送窗口缩短 3 倍以上，首屏并发不再堵死。
  char ae[64] = "";
  if (httpd_req_get_hdr_value_str(req, "Accept-Encoding", ae, sizeof(ae)) == ESP_OK
      && strstr(ae, "gzip")) {
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, index_html_gz_start, index_html_gz_end - index_html_gz_start);
    return ESP_OK;
  }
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
  // 用户数据存储空间：V98 起是 0x810000 的 FAT 分区（7.7MB，网页上传的图片存这里），
  // 挂载在 storage::mount() 里完成（开机早期），这里只报已用/总量。
  uint64_t sto_total = 0, sto_used = 0;
  storage::info(&sto_total, &sto_used);
  int ay = 2024, am = 5, ad = 20;  // 占位默认（与屏幕一致）
  if (s_ann > 0) civil_from_days(s_ann / 86400, ay, am, ad);
  char msg_esc[256];
  json_escape(s_msg, msg_esc, sizeof(msg_esc));
  char buf[720];
  snprintf(buf, sizeof(buf),
           "{\"ver\":\"%s\",\"built\":\"%s\","
           "\"time\":\"%s\",\"time_ok\":%s,\"src\":\"%s\","
           "\"wifi\":\"%s\",\"ssid\":\"%s\",\"ip\":\"%s\",\"ap\":\"%s\",\"ap_on\":%s,"
           "\"tz_min\":%d,\"ntp\":%s,\"bl\":%d,"
           "\"rssi\":%d,\"up_s\":%lu,\"heap_int\":%lu,\"heap_ps\":%lu,"
           "\"sto_total\":%lu,\"sto_used\":%lu,"
           "\"ann\":\"%04d-%02d-%02d\",\"msg\":\"%s\"}",
           fw::date(), fw::hhmm(),
           timebuf, ok ? "true" : "false", app_time::source(), state_str(),
           s_ssid, s_sta_ip, s_ap_ssid, s_ap_on ? "true" : "false", app_time::tz_min(),
           s_sntp_ok ? "true" : "false", bl_get() * 100 / 255,
           rssi, (unsigned long)up_s, (unsigned long)heap_int, (unsigned long)heap_ps,
           (unsigned long)sto_total, (unsigned long)sto_used,
           ay, am, ad, msg_esc);
  reply_json(req, buf);
  return ESP_OK;
}

// ---------------- 照片缩略图（网页预览用）----------------
// 预览只要"看得清"不要"像素级"：从 FAT 按行 seek 采样，直接吐 320×125（80KB）。
// 完全不碰 LVGL / photo_page；行缓冲放 PSRAM（内部 RAM 只剩 20KB）。
esp_err_t photo_thumb(httpd_req_t* req) {
  constexpr int TW = 320, TH = 125, STEP = 3, ROWS = 8;
  constexpr size_t kRowBytes = 960 * 2;
  static uint16_t* block = nullptr;
  static uint8_t row[kRowBytes];
  if (!block) block = (uint16_t*)heap_caps_malloc(TW * ROWS * 2, MALLOC_CAP_SPIRAM);
  if (!block) {
    reply_err(req);
    return ESP_OK;
  }
  FILE* f = fopen("/data/photo.rgb565", "rb");
  if (!f) {
    reply_err(req);
    return ESP_OK;
  }
  bool ok = false;
  if (fseek(f, 0, SEEK_END) == 0) ok = (ftell(f) == (long)(960 * 376 * 2));
  if (!ok) {
    fclose(f);
    reply_err(req);
    return ESP_OK;
  }
  httpd_resp_set_type(req, "application/octet-stream");
  httpd_resp_set_hdr(req, "Cache-Control", "max-age=120");
  for (int y = 0; y < TH; y += ROWS) {
    const int rows = (TH - y) < ROWS ? (TH - y) : ROWS;
    for (int r = 0; r < rows; ++r) {
      if (fseek(f, (long)(y + r) * STEP * (long)kRowBytes, SEEK_SET) != 0 ||
          fread(row, 1, kRowBytes, f) != kRowBytes) {
        fclose(f);
        return ESP_FAIL;
      }
      const uint16_t* src = (const uint16_t*)row;
      uint16_t* dst = block + r * TW;
      for (int x = 0; x < TW; ++x) dst[x] = src[x * STEP];
    }
    if (httpd_resp_send_chunk(req, (const char*)block, rows * TW * 2) != ESP_OK) {
      fclose(f);
      return ESP_FAIL;
    }
  }
  fclose(f);
  httpd_resp_send_chunk(req, nullptr, 0);
  return ESP_OK;
}

// ---------------- 自定义页（V1.4）----------------
// 配置模型在 custom_cfg（NVS），这里只做 HTTP 编解码。
// 布局用一条紧凑串传：items = "id,size,x,y;id,size,x,y;…"，比 40 个 JSON 键好解析也好读日志。
esp_err_t custom_get(httpd_req_t* req) {
  const custom_cfg::Cfg c = custom_cfg::get();
  char items[custom_cfg::kMaxItems * 24 + 8] = "";
  int n = 0;
  for (int i = 0; i < c.count && n < (int)sizeof(items); ++i) {
    n += snprintf(items + n, sizeof(items) - (size_t)n, "%s%u,%u,%d,%d,%d,%d,%u,%u",
                  i ? ";" : "", (unsigned)c.it[i].id, (unsigned)c.it[i].size, (int)c.it[i].x,
                  (int)c.it[i].y, (int)c.it[i].w, (int)c.it[i].h,
                  (unsigned)(c.it[i].show_cap ? 1 : 0), (unsigned)c.it[i].fpx);
  }
  char buf[384];
  snprintf(buf, sizeof(buf),
           "{\"bg\":%u,\"bg_idx\":%u,\"card\":%u,\"tint\":%u,\"opa\":%u,\"fga\":%u,"
           "\"fg\":%u,\"n\":%u,\"items\":\"%s\","
           "\"widgets\":%u,\"wcolors\":%u,\"tints\":%u}",
           c.bg, c.bg_idx, c.card_mode, c.card_tint, c.card_opa, c.fg_auto,
           (unsigned)c.fg_rgb, c.count, items,
           (unsigned)custom_cfg::W_COUNT, (unsigned)custom_cfg::kBgColors,
           (unsigned)custom_cfg::kCardTints);
  reply_json(req, buf);
  return ESP_OK;
}

esp_err_t custom_post(httpd_req_t* req) {
  char body[640];
  if (!body_of(req, body, sizeof(body))) {
    reply_err(req);
    return ESP_OK;
  }
  custom_cfg::Cfg c = custom_cfg::get();  // 没出现在请求里的字段保持原值
  long v = 0;
  if (jint(body, "bg", &v)) c.bg = (uint8_t)v;
  if (jint(body, "bg_idx", &v)) c.bg_idx = (uint8_t)v;
  if (jint(body, "card", &v)) c.card_mode = (uint8_t)v;
  if (jint(body, "tint", &v)) c.card_tint = (uint8_t)v;
  if (jint(body, "opa", &v)) c.card_opa = (uint8_t)v;
  if (jint(body, "fga", &v)) c.fg_auto = (uint8_t)v;
  if (jint(body, "fg", &v)) c.fg_rgb = (uint32_t)v & 0xFFFFFFu;

  const char* p = strstr(body, "\"items\":\"");
  if (p) {
    p += 9;  // 跳过 "items":"
    c.count = 0;
    while (*p && *p != '"' && c.count < custom_cfg::kMaxItems) {
      int id = 0, sz = 0, x = 0, y = 0, w = 0, h = 0, cap = 1, fpx = 0;
      const int got = sscanf(p, "%d,%d,%d,%d,%d,%d,%d,%d", &id, &sz, &x, &y, &w, &h, &cap, &fpx);
      if (got < 4) break;
      custom_cfg::Item& t = c.it[c.count++];
      t.id = (uint8_t)id;
      t.size = (uint8_t)sz;
      t.x = (int16_t)x;
      t.y = (int16_t)y;
      t.w = (int16_t)(got >= 6 ? w : 0);   // 老格式没有宽高，交给 cfg 用默认值补齐
      t.h = (int16_t)(got >= 6 ? h : 0);
      t.show_cap = (uint8_t)(got >= 7 ? (cap ? 1 : 0) : 1);
      t.fpx = (uint8_t)(got >= 8 ? (fpx > 0 ? fpx : 0) : 0);
      const char* semi = strchr(p, ';');
      if (!semi) break;
      p = semi + 1;
    }
  }
  custom_cfg::set(c);
  reply_ok(req);
  return ESP_OK;
}

esp_err_t page_order_get(httpd_req_t* req) {
  char buf[72];
  int n = snprintf(buf, sizeof(buf), "{\"order\":[");
  for (int i = 0; i < PG_COUNT; ++i)
    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "%s%u", i ? "," : "", (unsigned)s_order[i]);
  snprintf(buf + n, sizeof(buf) - (size_t)n, "]}");
  reply_json(req, buf);
  return ESP_OK;
}
esp_err_t page_order_post(httpd_req_t* req) {
  char body[128];
  if (!body_of(req, body, sizeof(body))) {
    reply_err(req);
    return ESP_OK;
  }
  long p[PG_COUNT] = {};
  bool ok = true;
  for (int i = 0; i < PG_COUNT && ok; ++i) {
    char key[4];
    snprintf(key, sizeof(key), "p%d", i);
    ok = jint(body, key, &p[i]);
  }
  if (!ok) {
    reply_err(req);
    return ESP_OK;
  }
  uint8_t o[PG_COUNT];
  for (int i = 0; i < PG_COUNT; ++i) o[i] = (uint8_t)p[i];
  if (!page_order_valid(o) || !set_page_order(o)) {
    reply_err(req);
    return ESP_OK;
  }
  printf("web: page order -> %u,%u,%u,%u,%u,%u,%u\n", o[0], o[1], o[2], o[3], o[4], o[5], o[6]);
  reply_ok(req);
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
    const int ch = i < 4 ? i : i - 4;
    const uint8_t pr = s.proto[ch];
    n += snprintf(buf + n, sizeof(buf) - (size_t)n,
                  "%s{\"v\":%.2f,\"i\":%.3f,\"p\":%.1f,\"on\":%s,\"present\":%s,\"proto\":%u,"
                  "\"pallow\":%s}",
                  i ? "," : "", p.voltage, p.current, p.voltage * p.current,
                  p.active ? "true" : "false", p.present ? "true" : "false", (unsigned)pr,
                  proto::neg_allowed(ch, pr) ? "true" : "false");
  }
  if (n > 0 && n < (int)sizeof(buf) - 4) {
    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "]}");
  }
  reply_json(req, buf);
  return ESP_OK;
}

// V82：口位电压/电流校准（详见 meas.h）。系数是千分比（1000=不变），
// 电压偏移单位 mV、电流偏移单位 mA。
esp_err_t cal_get(httpd_req_t* req) {
  char buf[256];
  int n = snprintf(buf, sizeof(buf), "{\"cal\":[");
  for (int ch = 0; ch < 4 && n > 0; ++ch) {
    const meas::Cal c = meas::cal(ch);
    n += snprintf(buf + n, sizeof(buf) - (size_t)n,
                  "%s{\"vg\":%d,\"vo\":%d,\"ig\":%d,\"io\":%d}", ch ? "," : "", (int)c.vg,
                  (int)c.vo, (int)c.ig, (int)c.io);
  }
  snprintf(buf + n, sizeof(buf) - (size_t)n, "]}");
  reply_json(req, buf);
  return ESP_OK;
}

// POST /api/cal
//   改某一路：{"ch":0,"vg":1000,"vo":0,"ig":967,"io":0}  字段全部可选，缺省=不改
//   全部回默认：{"reset":1}
esp_err_t cal_post(httpd_req_t* req) {
  char body[160];
  if (!body_of(req, body, sizeof(body))) {
    reply_err(req);
    return ESP_OK;
  }
  long v = 0;
  if (jint(body, "reset", &v) && v != 0) {
    for (int ch = 0; ch < 4; ++ch) meas::set_cal(ch, {1000, 0, 1000, 0});
    if (!meas::save_cal()) {
      reply_json(req, "{\"ok\":false,\"err\":\"保存失败（NVS）\"}");
      return ESP_OK;
    }
    printf("web: cal reset CH1..4 -> 1000/0/1000/0\n");
    reply_ok(req);
    return ESP_OK;
  }
  long ch = -1;
  if (!jint(body, "ch", &ch) || ch < 0 || ch > 3) {
    reply_err(req);
    return ESP_OK;
  }
  meas::Cal c = meas::cal((int)ch);
  struct Field {
    const char* key;
    int32_t* val;
    long lo, hi;
  } fields[] = {{"vg", &c.vg, 500, 1500},   {"vo", &c.vo, -5000, 5000},
                {"ig", &c.ig, 500, 1500},   {"io", &c.io, -10000, 10000}};
  bool touched = false;
  for (Field& f : fields) {
    if (jint(body, f.key, &v)) {
      if (v < f.lo || v > f.hi) {
        reply_err(req);
        return ESP_OK;
      }
      *f.val = (int32_t)v;
      touched = true;
    }
  }
  if (!touched) {
    reply_err(req);
    return ESP_OK;
  }
  meas::set_cal((int)ch, c);  // 再钳一次，保证存进去的就是生效值
  if (!meas::save_cal()) {
    reply_json(req, "{\"ok\":false,\"err\":\"保存失败（NVS）\"}");
    return ESP_OK;
  }
  const meas::Cal now = meas::cal((int)ch);
  printf("web: cal CH%d vg=%d vo=%d ig=%d io=%d\n", (int)ch, (int)now.vg, (int)now.vo,
         (int)now.ig, (int)now.io);
  char buf[96];
  snprintf(buf, sizeof(buf), "{\"ok\":true,\"ch\":%d,\"vg\":%d,\"vo\":%d,\"ig\":%d,\"io\":%d}",
           (int)ch, (int)now.vg, (int)now.vo, (int)now.ig, (int)now.io);
  reply_json(req, buf);
  return ESP_OK;
}

// V83：风扇。GET 回配置 + 当前板温/实际占空比/是否被过温强制顶着。
esp_err_t fan_get(httpd_req_t* req) {
  char buf[384];
  fan::status_json(buf, sizeof(buf));
  reply_json(req, buf);
  return ESP_OK;
}

// POST /api/fan  字段全部可选，缺省=不改：
//   {"mode":0,"manual":60,"start":40.0,"minp":30,"full":65.0,"max":100,"floor":70.0}
// mode：0=自动（按温度曲线）1=手动固定占空比 2=关闭（过温强制线仍然有效）
esp_err_t fan_post(httpd_req_t* req) {
  char body[256];
  if (!body_of(req, body, sizeof(body))) {
    reply_err(req);
    return ESP_OK;
  }
  fan::Cfg c = fan::cfg();
  long v = 0;
  double d = 0;
  bool touched = false;
  if (jint(body, "mode", &v)) {
    if (v < 0 || v > 2) {
      reply_err(req);
      return ESP_OK;
    }
    c.mode = (uint8_t)v;
    touched = true;
  }
  struct Num {
    const char* key;
    uint8_t* dst;
  } nums[] = {{"manual", &c.manual_pct}, {"minp", &c.min_pct}, {"max", &c.max_pct}};
  for (Num& f : nums) {
    if (jint(body, f.key, &v)) {
      if (v < 0 || v > 100) {
        reply_err(req);
        return ESP_OK;
      }
      *f.dst = (uint8_t)v;
      touched = true;
    }
  }
  struct Temp {
    const char* key;
    int16_t* dst;
    double lo, hi;
  } temps[] = {{"start", &c.start_dc, 0.0, 120.0},
               {"full", &c.full_dc, 0.1, 150.0},
               {"floor", &c.floor_dc, 45.0, 90.0}};
  for (Temp& f : temps) {
    if (jfloat(body, f.key, &d)) {
      if (d < f.lo || d > f.hi) {
        reply_err(req);
        return ESP_OK;
      }
      *f.dst = (int16_t)(d * 10.0 + (d >= 0 ? 0.5 : -0.5));
      touched = true;
    }
  }
  if (!touched) {
    reply_err(req);
    return ESP_OK;
  }
  if (c.max_pct < c.min_pct || c.full_dc <= c.start_dc) {
    reply_err(req);  // 全速温度必须高于起始温度、上限不低于下限
    return ESP_OK;
  }
  if (!fan::set_cfg(c)) {
    reply_json(req, "{\"ok\":false,\"err\":\"保存失败（NVS）\"}");
    return ESP_OK;
  }
  printf("web: fan mode=%u manual=%u%% curve %.1f..%.1fC %u..%u%% floor %.1fC\n",
         (unsigned)c.mode, (unsigned)c.manual_pct, (float)c.start_dc / 10.0f,
         (float)c.full_dc / 10.0f, (unsigned)c.min_pct, (unsigned)c.max_pct,
         (float)c.floor_dc / 10.0f);
  char buf[384];
  fan::status_json(buf, sizeof(buf));
  reply_json(req, buf);
  return ESP_OK;
}

esp_err_t settings_post(httpd_req_t* req) {
  char body[512];
  if (!body_of(req, body, sizeof(body))) {
    reply_err(req);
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
  reply_ok(req);
  return ESP_OK;
}

esp_err_t time_post(httpd_req_t* req) {
  char body[128];
  if (!body_of(req, body, sizeof(body))) {
    reply_err(req);
    return ESP_OK;
  }
  // epoch 毫秒 ~1.7e12，**必须 long long**（32 位 long 溢出曾导致校时永远失败）
  long long ms = 0;
  if (sscanf(body, "{\"epoch_ms\":%lld", &ms) != 1 || ms <= 0) {
    reply_err(req);
    return ESP_OK;
  }
  app_time::set_manual((int64_t)(ms / 1000));
  printf("web: manual time set (%lld)\n", ms);
  reply_ok(req);
  return ESP_OK;
}

esp_err_t bl_post(httpd_req_t* req) {
  char body[64];
  if (!body_of(req, body, sizeof(body))) {
    reply_err(req);
    return ESP_OK;
  }
  long pct = 0;
  if (sscanf(body, "{\"bl\":%ld", &pct) != 1 || pct < 0 || pct > 100) {
    reply_err(req);
    return ESP_OK;
  }
  bl_set((uint8_t)(pct * 255 / 100));
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READWRITE, &h) == ESP_OK) {
    nvs_set_u8(h, "bl", (uint8_t)pct);
    nvs_commit(h);
    nvs_close(h);
  }
  reply_ok(req);
  return ESP_OK;
}

// V77：屏幕数据刷新间隔（100/500/1000ms），网页可选，NVS 持久化。
esp_err_t refresh_get(httpd_req_t* req) {
  char buf[40];
  snprintf(buf, sizeof(buf), "{\"ms\":%d}", s_refresh_ms);
  reply_json(req, buf);
  return ESP_OK;
}

esp_err_t refresh_post(httpd_req_t* req) {
  char body[64];
  if (!body_of(req, body, sizeof(body))) {
    reply_err(req);
    return ESP_OK;
  }
  long ms = 0;
  if (sscanf(body, "{\"ms\":%ld", &ms) != 1 ||
      (ms != 100 && ms != 500 && ms != 1000)) {
    reply_err(req);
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
  reply_json(req, buf);
  return ESP_OK;
}

// ---------------- V94：大屏时间页样式（0=经典粉底 / 1=蓝白卡片） ----------------
// httpd 线程只写"值 + NVS"，真正的重建由 LVGL 定时器里的 big_clock::check_style() 做：
// 删屏/建屏都属于 LVGL 上下文，网页线程碰它会崩（和协议开关"网页只落意图"是同一个理由）。
esp_err_t bcstyle_get(httpd_req_t* req) {
  char buf[24];
  snprintf(buf, sizeof(buf), "{\"style\":%d}", s_bc_style);
  reply_json(req, buf);
  return ESP_OK;
}

esp_err_t bcstyle_post(httpd_req_t* req) {
  char body[48];
  if (!body_of(req, body, sizeof(body))) {
    reply_err(req);
    return ESP_OK;
  }
  long v = -1;
  if (sscanf(body, "{\"style\":%ld", &v) != 1 || (v != 0 && v != 1)) {
    reply_err(req);
    return ESP_OK;
  }
  s_bc_style = (int)v;
  nvs_handle_t h;
  if (nvs_open(kNvs, NVS_READWRITE, &h) == ESP_OK) {
    nvs_set_u8(h, "bcstyle", (uint8_t)v);
    nvs_commit(h);
    nvs_close(h);
  }
  printf("web: bigclock style -> %ld\n", v);
  char buf[40];
  snprintf(buf, sizeof(buf), "{\"ok\":true,\"style\":%ld}", v);
  reply_json(req, buf);
  return ESP_OK;
}

// ---------------- V81：快充协议开关（手册 RG108_3 v1.2 的 21 个使能位） ----------------
// 开关本身在 proto.cpp；这里只做 JSON 渲染 + 前端意图解析。
// cfg/chip 用 8 位十六进制串（u32，位序 = proto::kSw 下标）。
// allow=false 表示"芯片报出的协商协议已经被开关关掉"——历史值，展示层要屏蔽。
void proto_json(char* buf, size_t n, const char* lead) {
  const meas::Snapshot s = meas::snapshot();
  int off = snprintf(buf, n, "{%s\"ch\":[", lead);
  if (off < 0 || off >= (int)n) return;
  for (int ch = 0; ch < proto::kCh && off < (int)n - 170; ++ch) {
    char err[64];
    json_escape(proto::last_error(ch), err, sizeof(err));
    const uint8_t neg = s.proto[ch];
    off += snprintf(buf + off, n - (size_t)off,
                    "%s{\"cfg\":\"%08X\",\"chip\":\"%08X\",\"ok\":%s,\"pend\":%s,"
                    "\"neg\":%u,\"allow\":%s,\"viol\":%lu,\"err\":\"%s\"}",
                    ch ? "," : "", (unsigned)proto::cfg_bits(ch),
                    (unsigned)proto::chip_bits(ch), proto::chip_ok(ch) ? "true" : "false",
                    proto::pending(ch) ? "true" : "false", (unsigned)neg,
                    proto::neg_allowed(ch, neg) ? "true" : "false",
                    (unsigned long)proto::violations(ch), err);
  }
  if (off > 0 && off < (int)n - 4) snprintf(buf + off, n - (size_t)off, "]}");
}

esp_err_t proto_get(httpd_req_t* req) {
  static char buf[900];  // 8 字段 ×4 通道，放静态避免吃 httpd 的 6K 栈
  proto_json(buf, sizeof(buf), "");
  reply_json(req, buf);
  return ESP_OK;
}

// POST 三种粒度。V81 起本处理只做两件事：写意图 + 落 NVS，然后立刻返回；
// 真正的 I2C 下发由设备主循环执行 —— httpd 只有一个工作线程，绝不能在请求里等总线
// （台架实测：总线不稳时一次读-改-写能耗十几秒，整个后台就再也不回包了）。
//   {"ch":1,"sw":18,"on":false}      单路关一个开关（18 = PPS 档位）
//   {"ch":-1,"sw":18,"on":false}     四路统一关同一个开关
//   {"ch":-1,"mask":2097151}         整组覆盖（0 = 全关，2097151 = 全开）
//   {"ch":-1,"preset":"pps_off"}     预设：pps_off / pps_on / all_on
// 响应里 pend=true 表示"已保存、还没落到芯片"，前端会快速回读确认。
esp_err_t proto_post(httpd_req_t* req) {
  char body[128];
  if (!body_of(req, body, sizeof(body))) {
    reply_err(req);
    return ESP_OK;
  }
  long ch = -1, sw = -1, mask = -1;
  bool on = false;
  char preset[16] = "";
  const bool has_ch = jint(body, "ch", &ch);
  const bool has_mask = jint(body, "mask", &mask);
  const bool has_sw = jint(body, "sw", &sw);
  const bool has_preset = !has_mask && !has_sw && jstr(body, "preset", preset, sizeof(preset));
  if (!has_ch || ch >= proto::kCh ||
      (has_sw && !has_mask && !jbool(body, "on", &on))) {
    reply_err(req);
    return ESP_OK;
  }
  const int first = ch < 0 ? 0 : (int)ch;
  const int last = ch < 0 ? proto::kCh - 1 : (int)ch;
  if (has_mask && (mask < 0 || (uint32_t)mask > proto::all_mask())) {
    reply_err(req);
    return ESP_OK;
  }
  if (has_sw && (sw < 0 || sw >= proto::kSwCount)) {
    reply_err(req);
    return ESP_OK;
  }
  if (has_preset && strcmp(preset, "all_on") && strcmp(preset, "pps_on") &&
      strcmp(preset, "pps_off")) {
    reply_err(req);
    return ESP_OK;
  }
  // 三种粒度都没给：不能猜成"关 PPS"，直接拒
  if (!has_mask && !has_sw && !has_preset) {
    reply_err(req);
    return ESP_OK;
  }

  bool ok = true;
  for (int i = first; i <= last; ++i) {
    bool r = false;
    if (has_mask) {
      r = proto::set_mask(i, (uint32_t)mask);
    } else if (has_sw) {
      r = proto::set_switch(i, (int)sw, on);
    } else if (strcmp(preset, "all_on") == 0) {
      r = proto::enable_all(i);
    } else {
      const uint32_t b = (uint32_t)(1u << proto::kSwPps);
      const bool want = (strcmp(preset, "pps_on") == 0);
      r = proto::set_mask(i, want ? (proto::cfg_bits(i) | b) : (proto::cfg_bits(i) & ~b));
    }
    if (!r) ok = false;
  }
  printf("web: proto %s ch=%ld sw=%ld mask=%ld preset=%s on=%d -> %s\n",
         has_mask ? "mask" : (has_sw ? "sw" : "preset"), ch, sw, mask, preset, (int)on,
         ok ? "ok" : "PENDING/FAILED");
  static char buf[900];
  proto_json(buf, sizeof(buf), ok ? "\"ok\":true," : "\"ok\":false,");
  reply_json(req, buf);
  return ESP_OK;
}

// ---------------- V81：两张面板显示什么（只选类型 + 目标日期） ----------------
int64_t parse_date(const char* s);  // 定义在本段之后，这里先声明

// GET /api/cards
//   {"c1":{"ty":0,"d":""},"mg":{"ty":2,"d":"2026-11-07"},"rot":true,"iv":10,
//    "pv":{"c1":{"kind":"days","title":"在一起","num":"110","note":"距200天还有90天"},
//          "mg":{"kind":"days","title":"2026-11-07","num":"5","note":"还有 5 天"}}}
// ty：0 天数·纪念日 / 1 天数·自定义日期 / 2 留言。
// pv 是固件用和屏幕同一套渲染函数算出来的预览 —— 网页看到的就是屏幕上会显示的。
void panel_pv(char* out, size_t n, const cards::Panel& p, int64_t now, int32_t annd) {
  static char num[24], note[64], title[40], esc_num[48], esc_note[128], esc_title[80];
  static char msg[128], meta[48], esc_msg[256], esc_meta[96];
  cards::panel_title(p, now, title, sizeof(title));
  if (!cards::want_message(p, now)) {
    if (!cards::days_text(p, now, annd, num, sizeof(num), note, sizeof(note)) &&
        !cards::format_days_from(annd, now, num, sizeof(num), note, sizeof(note))) {
      strlcpy(num, "0", sizeof(num));
      strlcpy(note, "时间未校准", sizeof(note));
    }
    json_escape(title, esc_title, sizeof(esc_title));
    json_escape(num, esc_num, sizeof(esc_num));
    json_escape(note, esc_note, sizeof(esc_note));
    snprintf(out, n, "{\"kind\":\"days\",\"title\":\"%s\",\"num\":\"%s\",\"note\":\"%s\"}",
             esc_title, esc_num, esc_note);
    return;
  }
  const char* m = couple_msg();
  strlcpy(msg, (m && m[0]) ? m : "今天也要一起吃饭", sizeof(msg));
  snprintf(meta, sizeof(meta), "来自手机 · %s", couple_msg_time());
  json_escape(msg, esc_msg, sizeof(esc_msg));
  json_escape(meta, esc_meta, sizeof(esc_meta));
  json_escape(title, esc_title, sizeof(esc_title));
  snprintf(out, n, "{\"kind\":\"msg\",\"title\":\"%s\",\"text\":\"%s\",\"meta\":\"%s\"}",
           esc_title, esc_msg, esc_meta);
}

void cards_json(char* buf, size_t n) {
  const int64_t now = app_time::epoch_sec_now();
  const int32_t annd = s_ann > 0 ? (int32_t)(s_ann / 86400) : 19863;  // 19863 = 2024-05-20 占位
  const cards::Cfg c = cards::cfg();
  // httpd 只有一个工作线程，拼串缓冲一律放静态（V81 曾摆栈上 ~1.8KB，保存一次就再不回包）
  static char c1ds[16], mgds[16], pv1[320], pv2[320], c1ti[64], mgti[64];
  c1ds[0] = 0;
  mgds[0] = 0;
  json_escape(c.c1.title, c1ti, sizeof(c1ti));
  json_escape(c.mg.title, mgti, sizeof(mgti));
  if (c.c1.date_days > 0) {
    int y = 0, m = 0, d = 0;
    civil_from_days(c.c1.date_days, y, m, d);
    snprintf(c1ds, sizeof(c1ds), "%04d-%02d-%02d", y, m, d);
  }
  if (c.mg.date_days > 0) {
    int y = 0, m = 0, d = 0;
    civil_from_days(c.mg.date_days, y, m, d);
    snprintf(mgds, sizeof(mgds), "%04d-%02d-%02d", y, m, d);
  }
  panel_pv(pv1, sizeof(pv1), c.c1, now, annd);
  panel_pv(pv2, sizeof(pv2), c.mg, now, annd);
  snprintf(buf, n,
           "{\"c1\":{\"ty\":%u,\"d\":\"%s\",\"ti\":\"%s\"},\"mg\":{\"ty\":%u,\"d\":\"%s\","
           "\"ti\":\"%s\"},\"rot\":%s,\"iv\":%u,\"pv\":{\"c1\":%s,\"mg\":%s}}",
           (unsigned)c.c1.type, c1ds, c1ti, (unsigned)c.mg.type, mgds, mgti,
           c.rotating ? "true" : "false", (unsigned)c.interval_s, pv1, pv2);
}

esp_err_t cards_get(httpd_req_t* req) {
  static char buf[1100];
  cards_json(buf, sizeof(buf));
  reply_json(req, buf);
  return ESP_OK;
}

// POST /api/cards 字段全部可选，缺省 = 不改：
//   {"c1ty":1,"c1d":"2027-01-01","mgty":2,"mgd":"","rot":1,"iv":60}
// ty：0 天数·纪念日 / 1 天数·自定义日期 / 2 留言。日期空串 = 用纪念日兜底。
esp_err_t cards_post(httpd_req_t* req) {
  char body[256];
  if (!body_of(req, body, sizeof(body))) {
    reply_err(req);
    return ESP_OK;
  }
  cards::Cfg c = cards::cfg();
  long ty = -1, rot = -1, iv = -1;
  char ds[24], ts[cards::kTitleLen];
  bool touched = false;
  if (jint(body, "c1ty", &ty)) {
    if (ty < 0 || ty > 2) {
      reply_err(req);
      return ESP_OK;
    }
    c.c1.type = (uint8_t)ty;
    touched = true;
  }
  if (jstr(body, "c1d", ds, sizeof(ds))) {
    c.c1.date_days = ds[0] ? (int32_t)(parse_date(ds) / 86400) : 0;
    touched = true;
  }
  if (jstr(body, "c1ti", ts, sizeof(ts))) {
    strlcpy(c.c1.title, ts, sizeof(c.c1.title));
    touched = true;
  }
  if (jint(body, "mgty", &ty)) {
    if (ty < 0 || ty > 2) {
      reply_err(req);
      return ESP_OK;
    }
    c.mg.type = (uint8_t)ty;
    touched = true;
  }
  if (jstr(body, "mgd", ds, sizeof(ds))) {
    c.mg.date_days = ds[0] ? (int32_t)(parse_date(ds) / 86400) : 0;
    touched = true;
  }
  if (jstr(body, "mgti", ts, sizeof(ts))) {
    strlcpy(c.mg.title, ts, sizeof(c.mg.title));
    touched = true;
  }
  if (jint(body, "rot", &rot)) {
    c.rotating = rot != 0;
    touched = true;
  }
  if (jint(body, "iv", &iv)) {
    if (iv < 5 || iv > 3600) {
      reply_err(req);
      return ESP_OK;
    }
    c.interval_s = (uint16_t)iv;
    touched = true;
  }
  if (!touched) {
    reply_err(req);
    return ESP_OK;
  }
  if (!cards::set_cfg(c)) {
    reply_json(req, "{\"ok\":false,\"err\":\"保存失败：标题编码不合法或 NVS 写入失败\"}");
    return ESP_OK;
  }
  printf("web: cards updated c1ty=%d mgty=%d rot=%ld iv=%ld\n", (int)c.c1.type, (int)c.mg.type,
         rot, iv);
  static char buf[1100];
  cards_json(buf, sizeof(buf));
  reply_json(req, buf);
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
    reply_err(req);
    return ESP_OK;
  }
  char msg[128] = "", ann[16] = "";
  jstr(body, "msg", msg, sizeof(msg));
  jstr(body, "ann", ann, sizeof(ann));
  if (msg[0]) strlcpy(s_msg, msg, sizeof(s_msg));

  long vpx = -1;
  if (jint(body, "msgpx", &vpx)) {
    if (vpx == 0 || vpx == 22 || vpx == 26 || vpx == 30 || vpx == 36) s_msg_px = (int)vpx;
  }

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
    nvs_set_i32(h, "msgpx", s_msg_px);
    nvs_commit(h);
    nvs_close(h);
  }
  printf("web: couple msg=\"%s\" ann=%lld\n", s_msg, (long long)s_ann);
  reply_ok(req);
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
  reply_json(req, buf);
  return ESP_OK;
}

esp_err_t weather_post(httpd_req_t* req) {
  char body[320];
  if (!body_of(req, body, sizeof(body))) {
    reply_err(req);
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
  reply_ok(req);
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
  reply_json(req, buf);
  return ESP_OK;
}

esp_err_t wifiscan_result_get(httpd_req_t* req) {
  if (s_scan_done && s_scan_resync) {
    s_scan_resync = false;
    printf("web: wifi scan done (no DMA restart)\n");
  }
  if (!s_scan_done) {  // 未完成绝不调 get_ap_records（会阻塞 httpd 唯一工作线程 -> 全站死锁）
    reply_json(req, "{\"done\":false}");
    return ESP_OK;
  }
  // recs 必须静态：wifi_ap_record_t ~1.8KB/条，httpd 栈只有 4KB（曾栈溢出返回空 200）
  static wifi_ap_record_t recs[16];
  uint16_t n = 16;
  char buf[2400];
  int off;
  const esp_err_t err = esp_wifi_scan_get_ap_records(&n, recs);
  if (err != ESP_OK) {  // 已消费过/无结果
    reply_json(req, "{\"done\":true,\"aps\":[]}");
    return ESP_OK;
  }
  if (err != ESP_OK) {
    reply_json(req, "{\"done\":true,\"aps\":[]}");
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
  reply_json(req, buf);
  return ESP_OK;
}

}  // namespace

// ---------------------------------------------------------------------------
// NVS / 时间初始化：必须早于 proto::begin() 和 cards::begin()，
// 否则开机时网页能在"配置还没恢复"的状态就被访问到（读到的是未初始化值）。
static bool s_nvs_ready = false;

bool nvs_init() {
  if (s_nvs_ready) return true;
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  nvs_load();
  meas::load_cal();
  fan::load_nvs();
  app_time::init();
  s_nvs_ready = true;
  return true;
}

bool begin() {
  nvs_init();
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
  s_ap_cfg = ap;  // V99：关掉/开回热点时用它重套配置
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
  // 关掉 modem sleep：默认的省电会在空闲后睡一会儿，大文件传输期间表现为
  // "先卡十几秒再突然跑满"（TCP 反复超时重传）。板子是 USB 供电，不差这点电。
  esp_wifi_set_ps(WIFI_PS_NONE);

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
  hc.stack_size = 8192;       // 默认 4K；协议/卡片两个 JSON 接口都要拼长串
  hc.max_open_sockets = 10;   // 默认 6 太小：浏览器首屏会同时开 7+ 连接，超出的要等 SYN 重传（~3s）才被接受
  hc.backlog_conn = 8;        // 监听队列默认 5，同步调大
  hc.recv_wait_timeout = 8;   // 空闲/半死连接 8s 回收；V98 上传要连续收几百个 4KB 块，2s 太紧会中断
  hc.max_uri_handlers = 36;   // 默认 8：天气/测量/页面顺序/协议开关/卡片/校准/风扇累加后必须扩，否则后注册的路由静默失败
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
  const httpd_uri_t u_file_get = {.uri = "/api/file", .method = HTTP_GET, .handler = storage::file_get, .user_ctx = nullptr};
  const httpd_uri_t u_thumb = {.uri = "/api/photo/thumb", .method = HTTP_GET, .handler = photo_thumb, .user_ctx = nullptr};
  const httpd_uri_t u_cust = {.uri = "/api/custom", .method = HTTP_GET, .handler = custom_get, .user_ctx = nullptr};
  const httpd_uri_t u_cust_post = {.uri = "/api/custom", .method = HTTP_POST, .handler = custom_post, .user_ctx = nullptr};
  const httpd_uri_t u_order = {.uri = "/api/page_order", .method = HTTP_GET, .handler = page_order_get, .user_ctx = nullptr};
  const httpd_uri_t u_order_post = {.uri = "/api/page_order", .method = HTTP_POST, .handler = page_order_post, .user_ctx = nullptr};
  const httpd_uri_t u_meas = {.uri = "/api/meas", .method = HTTP_GET, .handler = meas_get, .user_ctx = nullptr};
  const httpd_uri_t u_cal = {.uri = "/api/cal", .method = HTTP_GET, .handler = cal_get, .user_ctx = nullptr};
  const httpd_uri_t u_cal_post = {.uri = "/api/cal", .method = HTTP_POST, .handler = cal_post, .user_ctx = nullptr};
  const httpd_uri_t u_fan = {.uri = "/api/fan", .method = HTTP_GET, .handler = fan_get, .user_ctx = nullptr};
  const httpd_uri_t u_fan_post = {.uri = "/api/fan", .method = HTTP_POST, .handler = fan_post, .user_ctx = nullptr};
  const httpd_uri_t u_refresh = {.uri = "/api/refresh", .method = HTTP_GET, .handler = refresh_get, .user_ctx = nullptr};
  const httpd_uri_t u_refresh_post = {.uri = "/api/refresh", .method = HTTP_POST, .handler = refresh_post, .user_ctx = nullptr};
  const httpd_uri_t u_bcs = {.uri = "/api/bcstyle", .method = HTTP_GET, .handler = bcstyle_get, .user_ctx = nullptr};
  const httpd_uri_t u_bcs_post = {.uri = "/api/bcstyle", .method = HTTP_POST, .handler = bcstyle_post, .user_ctx = nullptr};
  const httpd_uri_t u_proto = {.uri = "/api/proto", .method = HTTP_GET, .handler = proto_get, .user_ctx = nullptr};
  const httpd_uri_t u_proto_post = {.uri = "/api/proto", .method = HTTP_POST, .handler = proto_post, .user_ctx = nullptr};
  const httpd_uri_t u_cards = {.uri = "/api/cards", .method = HTTP_GET, .handler = cards_get, .user_ctx = nullptr};
  const httpd_uri_t u_cards_post = {.uri = "/api/cards", .method = HTTP_POST, .handler = cards_post, .user_ctx = nullptr};
  const httpd_uri_t u_files = {.uri = "/api/files", .method = HTTP_GET, .handler = storage::files_get, .user_ctx = nullptr};
  const httpd_uri_t u_files_post = {.uri = "/api/files", .method = HTTP_POST, .handler = storage::files_post, .user_ctx = nullptr};
  const httpd_uri_t u_files_del = {.uri = "/api/files/del", .method = HTTP_POST, .handler = storage::files_del, .user_ctx = nullptr};
  httpd_register_uri_handler(s_httpd, &u_index);
  httpd_register_uri_handler(s_httpd, &u_status);
  httpd_register_uri_handler(s_httpd, &u_scan);
  httpd_register_uri_handler(s_httpd, &u_scanr);
  httpd_register_uri_handler(s_httpd, &u_settings);
  httpd_register_uri_handler(s_httpd, &u_time);
  httpd_register_uri_handler(s_httpd, &u_bl);
  httpd_register_uri_handler(s_httpd, &u_refresh);
  httpd_register_uri_handler(s_httpd, &u_refresh_post);
  httpd_register_uri_handler(s_httpd, &u_bcs);
  httpd_register_uri_handler(s_httpd, &u_bcs_post);
  httpd_register_uri_handler(s_httpd, &u_couple);
  httpd_register_uri_handler(s_httpd, &u_wx);
  httpd_register_uri_handler(s_httpd, &u_wx_post);
  httpd_register_uri_handler(s_httpd, &u_order);
  httpd_register_uri_handler(s_httpd, &u_file_get);
  httpd_register_uri_handler(s_httpd, &u_thumb);
  httpd_register_uri_handler(s_httpd, &u_cust);
  httpd_register_uri_handler(s_httpd, &u_cust_post);
  httpd_register_uri_handler(s_httpd, &u_order_post);
  httpd_register_uri_handler(s_httpd, &u_meas);
  httpd_register_uri_handler(s_httpd, &u_cal);
  httpd_register_uri_handler(s_httpd, &u_cal_post);
  httpd_register_uri_handler(s_httpd, &u_fan);
  httpd_register_uri_handler(s_httpd, &u_fan_post);
  httpd_register_uri_handler(s_httpd, &u_proto);
  httpd_register_uri_handler(s_httpd, &u_proto_post);
  httpd_register_uri_handler(s_httpd, &u_cards);
  httpd_register_uri_handler(s_httpd, &u_cards_post);
  httpd_register_uri_handler(s_httpd, &u_files);
  httpd_register_uri_handler(s_httpd, &u_files_post);
  httpd_register_uri_handler(s_httpd, &u_files_del);
  printf("web: httpd ready\n");
  return true;
}

const char* ap_ssid() { return s_ap_ssid; }
const char* wifi_state() { return state_str(); }
const char* sta_ip() { return s_sta_ip; }
bool sntp_synced() { return s_sntp_ok; }
int saved_bl_pct() { return s_bl_pct; }

int refresh_ms() { return s_refresh_ms; }
int bigclock_style() { return s_bc_style; }
void set_refresh_cb(void (*cb)(int)) { s_refresh_cb = cb; }

void page_order(uint8_t out[PG_COUNT]) { memcpy(out, s_order, PG_COUNT); }

bool set_page_order(const uint8_t in[PG_COUNT]) {
  if (!page_order_valid(in)) return false;
  memcpy(s_order, in, PG_COUNT);
  nvs_save_order();
  return true;
}
const char* couple_msg() { return s_msg; }
const char* couple_msg_time() { return s_msg_time; }

int couple_msg_px() { return s_msg_px; }
int64_t couple_ann_epoch() { return s_ann; }

}  // namespace web_admin