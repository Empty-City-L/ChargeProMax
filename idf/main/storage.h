// storage.h — /data 可写分区（FATFS over wear-levelling）：挂载、容量、网页上传/删除
//
// 为什么换掉 spiffs：spiffs 格式化是逐块擦写整片分区，分区从 832K 变成 7.7MB 之后开机等待不可控，
// 多 MB 大文件的 GC 也是它的弱项。FAT 这条路 V98 首次开机实测「挂载+格式化 = 428ms」。
// 写路径每 4KB 主动让出一拍：这块板的 flash 和 PSRAM 共用同一条 SPI 线，帧缓冲的 DMA 读和
// flash 写在抢带宽，实测连续写时屏幕会发花/停顿，宁可慢一点。
#pragma once

#include <stdint.h>

#include "esp_http_server.h"

namespace storage {

bool mount();   // 开机早期调用（LVGL/RGB 起来之前），第一次会格式化新分区
bool ready();
void info(uint64_t* total, uint64_t* used);   // 未挂载时两个都回 0
void check();   // 串口 "fh"：把 /data 每个文件算 FNV-1a 64 打出来，和上传前本地同算法对数

// 上传成功后的回调（参数是文件名）：让上层知道某个文件被换掉了。
// 照片页靠它在网页传完 photo.rgb565 后重读一次。
typedef void (*UploadHook)(const char* name);
void set_upload_hook(UploadHook cb);

// 网页接口（注册见 web_admin.cpp）
esp_err_t files_get(httpd_req_t* req);    // GET  /api/files      → {total,used,files:[{n,s}]}
esp_err_t files_post(httpd_req_t* req);   // POST /api/files?name=x  原始请求体 = 文件内容
esp_err_t files_del(httpd_req_t* req);    // POST /api/files/del  {"name":"x"}
esp_err_t file_get(httpd_req_t* req);     // GET  /api/file?name=x  原始字节（网页预览照片背景用）

}  // namespace storage
