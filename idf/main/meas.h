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

// ---- V82：口位电压/电流校准（每一路一组，该路 A/C 两口共用）----
//   v' = v × vg/1000 + vo/1000     vo 单位 mV
//   i' = i × ig/1000 + io/1000     io 单位 mA
// 默认 vg=ig=1000、vo=io=0，即不改动原值。需要它是因为口上的读数来自 SW3538
// 自带 ADC，标度「2.5mA/bit @5mΩ」是手册给的参考设计值、板上分流电阻未核实，
// 实测比参考表高约 3%。只作用于口位（A/C），不碰 INA226 的总输入读数。
struct Cal {
  int32_t vg, vo, ig, io;
};

Cal cal(int ch);
void set_cal(int ch, const Cal& c);  // 越界自动钳位，下一轮测量生效
bool save_cal();                      // 四路全部落 NVS（键 cvg*/cvo*/cig*/cio*）
void load_cal();                      // 开机从 NVS 恢复（须在 nvs 初始化之后）

// V77：测量任务周期（ms），网页可选 100/500/1000。范围 50..5000。
void set_period_ms(int ms);
int period_ms();

// ---- SW3538 寄存器传输原语（V80：协议开关要用；调用方必须先 bus_lock）----
// 全工程只有这一层碰 I2C，proto 层用它读写高页寄存器，避免两处各开一套总线。
bool bus_lock(int timeout_ms);   // true = 拿到总线所有权，用完必须 bus_unlock()
void bus_unlock();

// mux 选通 + 完整解锁序列（与开机自检同一条已上板验证过的路径）。
// 成功后芯片处于低页、ADC 强制打开。
bool sw_session_begin(int ch);
void sw_session_end();           // 幂等：确保回低页

bool sw_low_read(uint8_t reg, uint8_t* out);     // 低页寄存器（<=0x7F）
bool sw_low_write(uint8_t reg, uint8_t val);
// 高页寄存器（0x100..0x1FF）单字节读/写：自带进页/回页，调用后一定在低页。
bool sw_bank1_read(uint8_t reg_low, uint8_t* out);
bool sw_bank1_write(uint8_t reg_low, uint8_t val);

}  // namespace meas
