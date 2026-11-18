// boot_splash.h — 开机启动页（V1.4）
//
// 和首页同一套渐变底，中间一个 270° 仪表环表示初始化进度，环内大字显示百分比，
// 底下是分阶段状态文案。所有元素进场都做淡入 + 轻微上浮，避免"啪一下出现"。
//
// 只在开机那 2~3 秒存在，之后整屏删掉；不常驻、不占定时器。
#pragma once

namespace boot_splash {

void begin();          // 建屏并显示（调用方需持有 LVGL 锁）
void stage(int idx);   // 0=初始化 1=连网 2=同步数据 3=完成；只升不降
void end();            // 淡出后删除（调用方需持有 LVGL 锁）

}  // namespace boot_splash
