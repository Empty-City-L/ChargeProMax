// fan.h — 风扇驱动：GPIO15 LEDC PWM + 温度曲线 + 手动/关闭 + 过温强制
//
// 依据：原厂唯一的热反馈就是这条风扇曲线（交接包 05 §6，Fan::update 每 2000ms 一次，
// 曲线形状高置信、默认值是重建工程的估计）。原厂没有过温切断，所以这里加一条
// "过温强制线"：任何模式下板温到这条线一律拉满，网页关不掉。
#pragma once

#include <stdint.h>

namespace fan {

enum Mode : uint8_t { kAuto = 0, kManual = 1, kOff = 2 };

// 温度一律用 0.1℃ 整数存，避免 NVS 里放 float
struct Cfg {
  uint8_t mode;        // kAuto / kManual / kOff
  uint8_t manual_pct;  // 手动占空比 0..100
  int16_t start_dc;    // 起始温度（0.1℃）：低于它停转
  uint8_t min_pct;     // 刚过起始温度时的占空比
  int16_t full_dc;     // 全速温度（0.1℃）：到它就用 max_pct
  uint8_t max_pct;
  int16_t floor_dc;    // 过温强制线（0.1℃）
};

void begin();                 // LEDC 初始化（NVS 恢复在 web_admin::nvs_init 里做）
void update(uint32_t now_ms); // 主循环里反复调，内部 2s 闸门
const Cfg& cfg();
bool set_cfg(const Cfg& c);   // 校验范围 + 落 NVS + 立刻重算占空比
void load_nvs();              // 开机恢复（nvs 已 init 之后调）
uint8_t applied();            // 当前实际写进 PWM 的占空比 %
bool forced();                // 现在是不是被过温强制线顶着

// 给网页的状态行用：配置 + 当前板温 + 实际占空比 + 是否被强制
void status_json(char* out, size_t n);

}  // namespace fan
