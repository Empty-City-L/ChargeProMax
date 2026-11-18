// custom_page.h — 第 7 页：自定义页
//
// 用户自己挑组件、自己挑背景：配置存在 custom_cfg（NVS），这一层只负责画。
// 布局刻意固定成「可选顶部标题 + 2×3 六个格子」，组件增减只换格子内容，不重排，
// 这样不会因为多放一个组件就把整页挤变形。
#pragma once

#include "lvgl.h"

namespace custom_page {

void begin();       // 建屏（先按当前配置画一次）
void tick();        // 数据节拍：配置变了重建，否则只更新数值
void on_show();     // 切到本页
lv_obj_t* screen();

}  // namespace custom_page
