// meas.h — 测量层：INA226（总输入）+ TMP112（温度）+ 4×SW3538（口位电压/电流）
//
// 硬件（老交接包 §3.1）：I2C0 SDA=16 SCL=17 @400kHz
//   INA226 0x40（mux 前，3mΩ/25A）  TMP112 0x48（mux 前）
//   TCA9548A 0x70 → CH0..3 各一颗 SW3538 0x3C
// SW3538 协议（官方 RG108_3_v1.2，审计修正版）：
//   解锁 0x10: 0x20→0x40→0x80（0x15 同）；bank 回退 = 写 0x80=0
//   锁存 0x40=1/2 → 0x41/0x42[6:0] = 两路电流（2.5mA/bit @5mΩ）
//   锁存 0x40=11 → 输出电压（1mV/bit，15 位）
//   0x12A/0x12B 是限流设置，不是测量值——不要用
#pragma once

#include <stdint.h>

namespace meas {

struct Port {           // 一个物理口（4 路 × A/C）
  bool present;         // 该路的 SW3538 在线
  bool active;          // 有输出（电流 > 门限）
  float voltage;        // V（该路输出电压，A/C 共用）
  float current;        // A
};

struct Snapshot {
  bool ina_ok, tmp_ok;
  float in_voltage;     // 输入电压 V
  float in_current;     // 输入电流 A
  float in_power;       // 输入功率 W（INA226 功率寄存器）
  float temperature;    // ℃
  Port ports[8];        // 0..3 = 1A..4A，4..7 = 1C..4C
  uint8_t proto[4];     // 每路充电协议 ID（Reg0x09 低 4 位，表见 page3.cpp）
  uint32_t seq;         // 快照序号（每轮 +1）
};

// 启动 I2C + 测量任务（自检结果打串口）。返回 false = I2C 起不来。
bool begin();
Snapshot snapshot();  // 带临界区保护的副本（两个任务共享，直读会撕裂）

// V77：测量任务周期（ms），网页可选 100/500/1000。范围 50..5000。
void set_period_ms(int ms);
int period_ms();

}  // namespace meas
