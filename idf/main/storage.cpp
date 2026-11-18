// storage.cpp — 见 storage.h
#include "storage.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "wear_levelling.h"

namespace storage {
namespace {

constexpr const char* kBase = "/data";
constexpr const char* kPart = "storage";
constexpr const char* kTmp = "/data/upload.tmp";  // 先写临时名再 rename，避免半个文件留在盘上
constexpr size_t kChunk = 4096;
constexpr size_t kMaxUpload = 8u * 1024u * 1024u;
constexpr int kMaxList = 40;
constexpr size_t kReplyCap = 4096;

wl_handle_t s_wl = WL_INVALID_HANDLE;
bool s_ready = false;
bool s_busy = false;
// flash 写期间 cache 会关，PSRAM 里的源数据读不到 —— 这块缓冲必须是内部 RAM。
uint8_t* s_buf = nullptr;

void reply_json(httpd_req_t* req, const char* s) {
  httpd_resp_set_hdr(req, "Connection", "close");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_sendstr(req, s);
}

esp_err_t reply_fail(httpd_req_t* req, const char* why) {
  char buf[224];
  snprintf(buf, sizeof(buf), "{\"ok\":false,\"err\":\"%s\"}", why);
  reply_json(req, buf);
  return ESP_OK;
}

esp_err_t reply_fail_n(httpd_req_t* req, const char* pre, unsigned n) {
  char buf[224];
  snprintf(buf, sizeof(buf), "{\"ok\":false,\"err\":\"%s%u 字节）\"}", pre, n);
  reply_json(req, buf);
  return ESP_OK;
}

// 只收 ASCII 文件名 + 白名单后缀：不许 '/'、不许前导 '.'，路径穿越在这一步就没了。
bool valid_name(const char* in, char* out, size_t outsz) {
  const size_t l = strlen(in);
  if (l < 4 || l > 31 || l + 1 > outsz || in[0] == '.') return false;
  for (size_t i = 0; i < l; ++i) {
    const char c = in[i];
    const bool okc = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                     c == '.' || c == '-' || c == '_';
    if (!okc) return false;
  }
  const char* dot = strrchr(in, '.');
  if (!dot || dot == in || dot[1] == '\0') return false;
  char sfx[12];
  const size_t sl = strlen(dot + 1);
  if (sl >= sizeof(sfx)) return false;
  for (size_t i = 0; i < sl; ++i) {
    const char c = dot[1 + i];
    sfx[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
  }
  sfx[sl] = '\0';
  static const char* kAllow[] = {"png", "jpg", "jpeg", "bmp", "rgb565", "bin"};
  bool allowed = false;
  for (const char* a : kAllow)
    if (strcmp(sfx, a) == 0) allowed = true;
  if (!allowed) return false;
  memcpy(out, in, l + 1);
  return true;
}

// 从 ?name=xxx 取值（httpd_query_key_value 已做百分号解码）
bool name_from_query(httpd_req_t* req, char* out, size_t outsz) {
  char q[128];
  if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK) return false;
  char raw[64];
  if (httpd_query_key_value(q, "name", raw, sizeof(raw)) != ESP_OK) return false;
  return valid_name(raw, out, outsz);
}

bool path_of(const char* name, char* out, size_t outsz) {
  return snprintf(out, outsz, "%s/%s", kBase, name) < (int)outsz;
}

}  // namespace

bool mount() {
  if (s_ready) return true;
  const esp_vfs_fat_mount_config_t cfg = {.format_if_mount_failed = true,
                                          .max_files = 4,
                                          .allocation_unit_size = 0,
                                          .disk_status_check_enable = false,
                                          .use_one_fat = false};
  const int64_t t0 = esp_timer_get_time();
  const esp_err_t e = esp_vfs_fat_spiflash_mount_rw_wl(kBase, kPart, &cfg, &s_wl);
  const long ms = (long)((esp_timer_get_time() - t0) / 1000);
  if (e != ESP_OK) {
    printf("fs: 挂载 /data(%s) 失败 %s (%ld ms)\n", kPart, esp_err_to_name(e), ms);
    return false;
  }
  s_buf = (uint8_t*)heap_caps_malloc(kChunk, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!s_buf) {
    esp_vfs_fat_spiflash_unmount_rw_wl(kBase, s_wl);
    s_wl = WL_INVALID_HANDLE;
    printf("fs: 没有 4K 内部 RAM 做写缓冲，/data 不启用\n");
    return false;
  }
  s_ready = true;
  uint64_t total = 0, used = 0;
  info(&total, &used);
  printf("fs: /data 挂载 OK (%s, %ld ms) total=%uKB used=%uKB\n", kPart, ms, (unsigned)(total / 1024),
         (unsigned)(used / 1024));
  return true;
}

bool ready() { return s_ready; }

// 上传成功后的回调（照片页用它重读 /data/photo.rgb565）
static UploadHook s_hook = nullptr;
void set_upload_hook(UploadHook cb) { s_hook = cb; }

void info(uint64_t* total, uint64_t* used) {
  uint64_t t = 0, f = 0;
  if (s_ready) esp_vfs_fat_info(kBase, &t, &f);
  *total = t;
  *used = t > f ? t - f : 0;
}

// 用 FNV-1a 64 而不是 SHA-256：IDF v6 这套 mbedtls 把 sha256 的公开头挪进了 private/，
// 为一个"字节有没有存对"的对数去引 PSA 不值当。本地用同样算法算一遍就能逐个比。
constexpr uint64_t kFnvBasis = 14695981039346656037ULL;
constexpr uint64_t kFnvPrime = 1099511628211ULL;

void check() {
  if (!s_ready) {
    printf("fh: /data 未挂载\n");
    return;
  }
  DIR* d = opendir(kBase);
  if (!d) {
    printf("fh: 打不开 /data\n");
    return;
  }
  uint8_t rb[512];
  int cnt = 0;
  struct dirent* de;
  while ((de = readdir(d)) != nullptr) {
    char nm[32];
    if (!valid_name(de->d_name, nm, sizeof(nm))) continue;
    char path[64];
    if (!path_of(nm, path, sizeof(path))) continue;
    FILE* f = fopen(path, "rb");
    if (!f) continue;
    uint64_t h = kFnvBasis;
    uint64_t bytes = 0;
    size_t n;
    while ((n = fread(rb, 1, sizeof(rb), f)) > 0) {
      for (size_t i = 0; i < n; ++i) {
        h ^= rb[i];
        h *= kFnvPrime;
      }
      bytes += n;
    }
    fclose(f);
    printf("fh: %-24s %llu 字节  fnv1a64=%016llx\n", nm, (unsigned long long)bytes,
           (unsigned long long)h);
    ++cnt;
  }
  closedir(d);
  printf("fh: 共 %d 个文件\n", cnt);
}

esp_err_t files_get(httpd_req_t* req) {
  char* buf = (char*)malloc(kReplyCap);
  if (!buf) return reply_fail(req, "内存不足");
  uint64_t total = 0, used = 0;
  info(&total, &used);
  int n = snprintf(buf, kReplyCap,
                   "{\"ok\":true,\"ready\":%s,\"total\":%llu,\"used\":%llu,\"files\":[",
                   s_ready ? "true" : "false", (unsigned long long)total, (unsigned long long)used);
  if (n < 0 || n >= (int)kReplyCap) n = (int)kReplyCap - 1;
  if (s_ready) {
    DIR* d = opendir(kBase);
    if (d) {
      struct dirent* de;
      int cnt = 0;
      while ((de = readdir(d)) != nullptr && cnt < kMaxList && (int)kReplyCap - n > 96) {
        char nm[32];
        if (!valid_name(de->d_name, nm, sizeof(nm))) continue;  // 只列我们自己写进去的合法名字
        char path[64];
        struct stat st = {};
        if (!path_of(nm, path, sizeof(path)) || stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        n += snprintf(buf + n, kReplyCap - n, "%s{\"n\":\"%s\",\"s\":%u}", cnt ? "," : "", nm,
                      (unsigned)st.st_size);
        ++cnt;
      }
      closedir(d);
    }
  }
  if ((int)kReplyCap - n > 4) snprintf(buf + n, kReplyCap - n, "]}");
  reply_json(req, buf);
  free(buf);
  return ESP_OK;
}

esp_err_t files_post(httpd_req_t* req) {
  if (!s_ready) return reply_fail(req, "存储未挂载");
  if (s_busy) return reply_fail(req, "已有上传在进行");
  char name[32];
  if (!name_from_query(req, name, sizeof(name)))
    return reply_fail(req, "文件名不合法：ASCII/数字/._-，4..31 字，后缀 png/jpg/jpeg/bmp/rgb565/bin");
  const size_t want = req->content_len;
  if (want == 0 || want > kMaxUpload) return reply_fail(req, "大小为空或超过 8MB");
  uint64_t total = 0, used = 0;
  info(&total, &used);
  if (total - used < want + 64u * 1024u) return reply_fail(req, "剩余空间不够");

  s_busy = true;
  // 分块收：每块 4KB，靠 web_admin 里放宽后的 recv_wait_timeout 撑住整段上传（IDF v6 没有每请求超时接口）
  FILE* f = fopen(kTmp, "wb");
  size_t got = 0;
  bool ok = (f != nullptr);
  while (ok && got < want) {
    const int chunk = (int)((want - got) > kChunk ? kChunk : (want - got));
    const int n = httpd_req_recv(req, (char*)s_buf, chunk);
    if (n <= 0) break;
    if (fwrite(s_buf, 1, (size_t)n, f) != (size_t)n) {
      ok = false;
      break;
    }
    got += (size_t)n;
    vTaskDelay(1);  // 10ms：把 SPI 总线还给帧缓冲，不然屏幕会花
  }
  if (f) fclose(f);
  char path[64];
  if (ok && got == want && path_of(name, path, sizeof(path))) {
    remove(path);
    ok = (rename(kTmp, path) == 0);
  } else {
    ok = false;
  }
  remove(kTmp);
  s_busy = false;
  if (!ok) return reply_fail_n(req, "写入不完整（只收到 ", (unsigned)got);
  char buf[128];
  snprintf(buf, sizeof(buf), "{\"ok\":true,\"name\":\"%s\",\"size\":%u}", name, (unsigned)got);
  printf("fs: 上传 %s %u 字节\n", name, (unsigned)got);
  if (s_hook) s_hook(name);  // 只是置个标记，别在这里做重活（跑在 httpd 任务里）
  reply_json(req, buf);
  return ESP_OK;
}

esp_err_t files_del(httpd_req_t* req) {
  if (!s_ready) return reply_fail(req, "存储未挂载");
  char body[160];
  size_t got = 0;
  while (got + 1 < sizeof(body) && (int)got < (int)req->content_len) {
    const int n = httpd_req_recv(req, body + got, (int)(sizeof(body) - 1 - got));
    if (n <= 0) break;
    got += (size_t)n;
  }
  body[got] = '\0';
  const char* p = strstr(body, "\"name\"");
  p = p ? strchr(p + 6, '"') : nullptr;
  const char* e = p ? strchr(p + 1, '"') : nullptr;
  char raw[64];
  if (!e || (size_t)(e - p - 1) >= sizeof(raw)) return reply_fail(req, "缺 name");
  memcpy(raw, p + 1, (size_t)(e - p - 1));
  raw[e - p - 1] = '\0';
  char name[32], path[64];
  if (!valid_name(raw, name, sizeof(name)) || !path_of(name, path, sizeof(path)))
    return reply_fail(req, "文件名不合法");
  if (remove(path) != 0) return reply_fail(req, "删除失败");
  printf("fs: 删除 %s\n", name);
  reply_json(req, "{\"ok\":true}");
  return ESP_OK;
}

// GET /api/file?name=x —— 原样吐字节。目前只有网页拿它做「照片背景」的预览。
// 一次 4KB 分块发，块间让一拍总线（和上传同一个理由：flash 读会挤帧缓冲的带宽）。
esp_err_t file_get(httpd_req_t* req) {
  if (!s_ready) return reply_fail(req, "存储未挂载");
  char name[32], path[64];
  if (!name_from_query(req, name, sizeof(name)) || !path_of(name, path, sizeof(path)))
    return reply_fail(req, "文件名不合法");
  FILE* f = fopen(path, "rb");
  if (!f) return reply_fail(req, "文件不存在");

  static char s_tx[kChunk];  // 4KB，放静态区，别压栈
  httpd_resp_set_type(req, "application/octet-stream");
  size_t sent = 0;
  for (;;) {
    const size_t n = fread(s_tx, 1, sizeof(s_tx), f);
    if (n == 0) break;
    if (httpd_resp_send_chunk(req, s_tx, n) != ESP_OK) {
      fclose(f);
      return ESP_FAIL;
    }
    sent += n;
    vTaskDelay(1);
  }
  fclose(f);
  httpd_resp_send_chunk(req, nullptr, 0);  // 结束分块
  printf("fs: 下载 %s %u 字节\n", name, (unsigned)sent);
  return ESP_OK;
}

}  // namespace storage
