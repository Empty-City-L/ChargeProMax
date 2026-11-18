// photo_page.h — 第 6 页：网页上传的单张照片
//
// 数据是一条 /data/photo.rgb565（960x376 RGB565，721,920 字节），由网页把用户照片
// 裁成屏幕比例后直接生成，设备端不解码 JPG/PNG，省下一个解码器和几百 KB 堆。
#pragma once

#include "lvgl.h"

namespace photo_page {

void begin();       // 建屏（黑底 + 图片 + 空状态提示），不读盘
void tick();        // 数据节拍里调用：脏了且当前可见才重新读盘
void on_show();     // 切到本页时调用
void invalidate();  // 网页传完照片后调用，下一拍重读
lv_obj_t* screen();

// 给自定义页当背景用：没读过就现读一次（幂等），返回是否已有内容
bool ensure_loaded();
const lv_image_dsc_t* dsc();
const uint16_t* buffer();   // 已加载则返回 960×376 RGB565 像素（给自定义页采样背景亮度）

}  // namespace photo_page
