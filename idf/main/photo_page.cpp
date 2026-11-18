// photo_page.cpp — 第 6 页：网页上传的单张照片
//
// 为什么设备端不做 JPG 解码：
//   · 要额外开 LV_USE_TJPGD（+几十 KB flash）并申请解码工作区；
//   · 这块板子 LVGL 到面板全程 16 位，反正最后都要转 RGB565；
//   · 浏览器有现成的 canvas，缩放/裁剪/转 565 一次做完，设备只负责把 721,920 字节
//     原样写进 /data 再读回来当位图用。
//
// 读盘时机：只在「本页可见 + 脏了」时才读（721 KB，约 0.2s），不在切页动画里做，
// 避免和整屏 wipe 抢总线。切到本页最多等一个数据节拍（默认 1s）出图。
//
// 2026.11.11 备注：这一页还试过「逐帧动图」（/data/anim.rgb565，直写面板 fb 的方式）。
// 满屏 960×376 一帧 721KB，FAT 读要 175ms，加上面板扫描/回写，实测只有 5fps，
// 而且能看到一块一块地刷，观感不达标 —— 网页入口已撤、代码已清理。
// 结论和实测数据记在 `20261111-热点自动关与版本号-120M.md` 第九节，要重做先看那节。
#include "photo_page.h"

#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

LV_FONT_DECLARE(font_msg_30)

namespace photo_page {
namespace {

constexpr int kPhotoW = 960;
constexpr int kPhotoH = 376;
constexpr size_t kBytes = (size_t)kPhotoW * kPhotoH * 2;  // RGB565 = 721,920 B
constexpr const char* kPath = "/data/photo.rgb565";
constexpr size_t kChunk = 64u * 1024u;

lv_obj_t* s_scr = nullptr;
lv_obj_t* s_img = nullptr;
lv_obj_t* s_hint = nullptr;
lv_image_dsc_t s_dsc = {};
uint16_t* s_buf = nullptr;   // PSRAM，常驻一份（721 KB）
bool s_dirty = true;
bool s_loaded = false;

void hint_set(const char* text) {
  if (!s_hint) return;
  if (text) {
    lv_label_set_text(s_hint, text);
    lv_obj_remove_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
  }
}

bool read_exact(FILE* f, void* dst, size_t n) {
  size_t got = 0;
  while (got < n) {
    const size_t want = (n - got) > kChunk ? kChunk : (n - got);
    const size_t r = fread((uint8_t*)dst + got, 1, want, f);
    if (r == 0) return false;
    got += r;
    vTaskDelay(1);  // 让一拍总线：flash 读 + PSRAM 写会和帧缓冲抢带宽
  }
  return true;
}

bool read_file() {
  if (!s_buf) return false;
  FILE* f = fopen(kPath, "rb");
  if (!f) return false;
  bool ok = false;
  if (fseek(f, 0, SEEK_END) == 0) {
    const long sz = ftell(f);
    if (sz == (long)kBytes && fseek(f, 0, SEEK_SET) == 0) ok = read_exact(f, s_buf, kBytes);
  }
  fclose(f);
  return ok;
}

void reload() {
  s_dirty = false;
  if (!s_buf) {
    hint_set("内存不足");
    return;
  }
  if (!read_file()) {
    s_loaded = false;
    if (s_img) lv_obj_add_flag(s_img, LV_OBJ_FLAG_HIDDEN);
    hint_set("还没有照片\n手机连热点后在网页「照片」里上传");
    printf("photo: /data/photo.rgb565 缺失或大小不对\n");
    return;
  }
  s_loaded = true;
  if (s_img) {
    lv_image_cache_drop(&s_dsc);  // 数据指针没变，得让缓存丢掉旧的
    lv_obj_remove_flag(s_img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(s_img);
  }
  hint_set(nullptr);
  printf("photo: loaded %u B\n", (unsigned)kBytes);
}

}  // namespace

void begin() {
  s_buf = (uint16_t*)heap_caps_malloc(kBytes, MALLOC_CAP_SPIRAM);

  s_scr = lv_obj_create(nullptr);
  lv_obj_set_style_pad_all(s_scr, 0, 0);
  lv_obj_set_style_border_width(s_scr, 0, 0);
  lv_obj_set_style_radius(s_scr, 0, 0);
  lv_obj_set_style_bg_color(s_scr, lv_color_hex(0x000000), 0);
  lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
  lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

  s_hint = lv_label_create(s_scr);
  lv_obj_set_style_text_color(s_hint, lv_color_hex(0x9AA3AF), 0);
  lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(s_hint, &font_msg_30, 0);
  lv_label_set_text(s_hint, s_buf ? "还没有照片\n手机连热点后在网页「照片」里上传" : "内存不足");
  lv_obj_align(s_hint, LV_ALIGN_CENTER, 0, 0);

  if (!s_buf) {
    printf("photo: PSRAM 分配 %u B 失败\n", (unsigned)kBytes);
    return;
  }

  s_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  s_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
  s_dsc.header.flags = 0;
  s_dsc.header.w = kPhotoW;
  s_dsc.header.h = kPhotoH;
  s_dsc.header.stride = kPhotoW * 2;
  s_dsc.data_size = (uint32_t)kBytes;
  s_dsc.data = (const uint8_t*)s_buf;

  s_img = lv_image_create(s_scr);
  lv_image_set_src(s_img, &s_dsc);
  lv_obj_set_pos(s_img, 0, 0);
  lv_obj_add_flag(s_img, LV_OBJ_FLAG_HIDDEN);  // 读盘成功后才显示
  printf("photo: page ready (buf %u KB in PSRAM)\n", (unsigned)(kBytes / 1024));
}

void tick() {
  if (!s_dirty) return;
  if (lv_screen_active() != s_scr) return;  // 不在本页就不占总线
  reload();
}

void on_show() {
  if (!s_loaded) s_dirty = true;
}

void invalidate() { s_dirty = true; }

// 自定义页要用同一块缓冲当背景：没读过就现读一次。不在本页也读，
// 因为调用方（custom_page）需要的是数据不是显示。
bool ensure_loaded() {
  if (s_loaded) return true;
  reload();
  return s_loaded;
}

const lv_image_dsc_t* dsc() { return &s_dsc; }

const uint16_t* buffer() { return s_loaded ? s_buf : nullptr; }

lv_obj_t* screen() { return s_scr; }

}  // namespace photo_page
