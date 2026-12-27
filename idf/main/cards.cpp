// cards.cpp — 见 cards.h
#include "cards.h"

#include <stdio.h>
#include <string.h>

#include "nvs_flash.h"

#include "app_time.h"

namespace cards {
namespace {

constexpr const char* kNvsNs = "cpm";
constexpr int64_t kDaySec = 86400;

Cfg s_cfg = {{kDaysAnn, 0, {0}}, {kMessage, 0, {0}}, false, 60};
volatile uint32_t s_ver = 0;

// 标题是用户从网页输入的字符串：非法字节会让屏幕画出乱码，必须挡在落库之前。
// （实测踩过：GBK 终端 curl 进来的"生日倒计时"存成 0xC9 0xC7…，屏幕就是一串方块）
bool utf8_ok(const char* s) {
  const unsigned char* p = (const unsigned char*)s;
  while (*p) {
    const unsigned char c = *p;
    int extra = 0;
    if (c < 0x80) { ++p; continue; }
    if ((c & 0xE0) == 0xC0) extra = 1;
    else if ((c & 0xF0) == 0xE0) extra = 2;
    else if ((c & 0xF8) == 0xF0) extra = 3;
    else return false;
    for (int i = 1; i <= extra; ++i) {
      if (!p[i] || (p[i] & 0xC0) != 0x80) return false;
    }
    p += extra + 1;
  }
  return true;
}

void clamp_title(char* t) {
  t[kTitleLen - 1] = 0;
  if (!utf8_ok(t)) t[0] = 0;
}

int32_t beijing_days(int64_t epoch_s) { return (int32_t)((epoch_s + 8 * 3600) / kDaySec); }

bool type_ok(uint8_t t) { return t <= kMessage; }

}  // namespace

const char* title_for(uint8_t type) {
  switch (type) {
    case kDaysCustom: return "天数 · 自定义日期";
    case kMessage: return "留言";
    default: return "天数 · 纪念日";
  }
}

void begin() {
  nvs_handle_t h;
  if (nvs_open(kNvsNs, NVS_READONLY, &h) != ESP_OK) return;
  uint8_t u8 = 0;
  int32_t d = 0;
  uint16_t iv = 0;
  if (nvs_get_u8(h, "c1ty", &u8) == ESP_OK && type_ok(u8)) s_cfg.c1.type = u8;
  if (nvs_get_i32(h, "c1d", &d) == ESP_OK) s_cfg.c1.date_days = d > 0 ? d : 0;
  if (nvs_get_u8(h, "mgty", &u8) == ESP_OK && type_ok(u8)) s_cfg.mg.type = u8;
  if (nvs_get_i32(h, "mgd", &d) == ESP_OK) s_cfg.mg.date_days = d > 0 ? d : 0;
  size_t tn = sizeof(s_cfg.c1.title);
  if (nvs_get_str(h, "c1ti", s_cfg.c1.title, &tn) != ESP_OK) s_cfg.c1.title[0] = 0;
  tn = sizeof(s_cfg.mg.title);
  if (nvs_get_str(h, "mgti", s_cfg.mg.title, &tn) != ESP_OK) s_cfg.mg.title[0] = 0;
  clamp_title(s_cfg.c1.title);
  clamp_title(s_cfg.mg.title);
  if (nvs_get_u8(h, "msrot", &u8) == ESP_OK) s_cfg.rotating = u8 != 0;
  if (nvs_get_u16(h, "msiv", &iv) == ESP_OK && iv >= 5 && iv <= 3600) s_cfg.interval_s = iv;
  nvs_close(h);
  s_ver = s_ver + 1;
  printf("cards: c1=%s(%d) mg=%s(%d) rot=%d iv=%us\n", title_for(s_cfg.c1.type),
         (int)s_cfg.c1.date_days, title_for(s_cfg.mg.type), (int)s_cfg.mg.date_days,
         s_cfg.rotating ? 1 : 0, (unsigned)s_cfg.interval_s);
}

uint32_t version() { return s_ver; }
Cfg cfg() { return s_cfg; }

bool set_cfg(const Cfg& c) {
  Cfg n = c;
  if (!type_ok(n.c1.type)) n.c1.type = kDaysAnn;
  if (!type_ok(n.mg.type)) n.mg.type = kMessage;
  if (n.c1.date_days < 0) n.c1.date_days = 0;
  if (n.mg.date_days < 0) n.mg.date_days = 0;
  if (n.interval_s < 5) n.interval_s = 5;
  if (n.interval_s > 3600) n.interval_s = 3600;
  n.c1.title[kTitleLen - 1] = 0;
  n.mg.title[kTitleLen - 1] = 0;
  // 标题不是合法 UTF-8 就整次拒绝（400），不能把乱码存进 NVS 让屏幕画成方块
  if (!utf8_ok(n.c1.title) || !utf8_ok(n.mg.title)) {
    printf("cards: REJECT non-UTF8 title\n");
    return false;
  }

  nvs_handle_t h;
  if (nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) return false;
  nvs_set_u8(h, "c1ty", n.c1.type);
  nvs_set_i32(h, "c1d", n.c1.date_days);
  nvs_set_u8(h, "mgty", n.mg.type);
  nvs_set_i32(h, "mgd", n.mg.date_days);
  nvs_set_str(h, "c1ti", n.c1.title);
  nvs_set_str(h, "mgti", n.mg.title);
  nvs_set_u8(h, "msrot", n.rotating ? 1 : 0);
  nvs_set_u16(h, "msiv", n.interval_s);
  const esp_err_t e = nvs_commit(h);
  nvs_close(h);
  if (e != ESP_OK) return false;
  s_cfg = n;
  s_ver = s_ver + 1;
  printf("cards: saved c1=%s/%s mg=%s/%s rot=%d iv=%us\n", title_for(s_cfg.c1.type),
         s_cfg.c1.title[0] ? s_cfg.c1.title : "-", title_for(s_cfg.mg.type),
         s_cfg.mg.title[0] ? s_cfg.mg.title : "-", s_cfg.rotating ? 1 : 0,
         (unsigned)s_cfg.interval_s);
  return true;
}

bool format_days_from(int32_t target_date_days, int64_t now_epoch_s, char* num, size_t num_n,
                      char* note, size_t note_n) {
  if (!app_time::valid() || target_date_days <= 0) return false;
  const int32_t today = beijing_days(now_epoch_s);
  const long days = (long)(today - target_date_days + 1);  // 起始日算第 1 天
  if (days >= 1) {
    const long target = (days / 100 + 1) * 100;
    snprintf(num, num_n, "%ld", days);
    snprintf(note, note_n, "距%ld天还有%ld天", target, target - days);
    return true;
  }
  const long left = (long)(target_date_days - today);  // 还没到 → 倒数
  snprintf(num, num_n, "%ld", left);
  snprintf(note, note_n, "还有 %ld 天", left);
  return true;
}

bool days_text(const Panel& p, int64_t now_epoch_s, int32_t ann_date_days, char* num, size_t num_n,
               char* note, size_t note_n) {
  if (p.type == kMessage) return false;
  int32_t target = ann_date_days;
  if (p.type == kDaysCustom) {
    // 自定义日期没填 → 退回纪念日；纪念日也没有 → 不可用
    target = p.date_days > 0 ? p.date_days : ann_date_days;
  }
  return format_days_from(target, now_epoch_s, num, num_n, note, note_n);
}

void panel_title(const Panel& p, int64_t now_epoch_s, char* out, size_t n) {
  if (p.title[0]) {
    strlcpy(out, p.title, n);
    return;
  }
  if (p.type == kMessage) {
    strlcpy(out, "留言", n);
    return;
  }
  if (p.type == kDaysAnn) {
    strlcpy(out, "在一起", n);
    return;
  }
  // 自定义日期且没填标题：按方向给个中性词，不显示日期本身
  const int32_t target = p.date_days;
  if (target <= 0 || !app_time::valid()) {
    strlcpy(out, "在一起", n);  // 没日期 = 实际会回退纪念日，标题也跟着
    return;
  }
  strlcpy(out, beijing_days(now_epoch_s) < target ? "倒计时" : "正计时", n);
}

bool want_message(const Panel& p, int64_t now_epoch_s) {
  if (p.type != kMessage) return false;
  if (!s_cfg.rotating) return true;
  const uint16_t iv = s_cfg.interval_s ? s_cfg.interval_s : 60;
  return ((int64_t)(now_epoch_s / iv) % 2) == 0;  // 偶数拍=留言，奇数拍=纪念日天数
}

}  // namespace cards
