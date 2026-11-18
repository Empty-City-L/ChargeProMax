// proto.h — V81：快充协议开关（按原厂手册 RG108_3 v1.2 §2.38–2.46 重写）
//
// 为什么重写：V80 沿用逆向推断的"14 位掩码 bit n = 协议名表下标 n"，手册到手后证伪——
// 原厂 setProtocolMask 动的那 14 位是 DPDM 侧的使能位，**里面根本没有 PPS**：
//   Reg0x116 bit4=苹果2.4A bit3=Samsung1.2V
//   Reg0x119 bit2=FCP bit1=低压SCP bit0=高压SCP
//   Reg0x11A bit7=PE bit6=SFCP bit5=AFC bit4=QC2.0 bit3=QC3.0 bit2=QC3+ bit1=QC4+ bit0=TFCP
//   Reg0x122 bit0=PD 协议总使能
// PPS 在 Reg0x124 bit7..4（PPS3..PPS0 档位使能），PD 固定档在 bit3..0（20/15/12/9V），
// 通路总开关在 Reg0x11B bit7=通路1(=C口) bit6=通路2(=A口)。
// 手册另写明：改 0x124 档位位时"使能或者禁用会重发PDO"，所以**不用重新插拔**就能生效。
//
// 本层的职责：把"某个协议允不允许 / 某个功能开不开"落成一组 (寄存器, 位掩码) 开关，
// 读-改-写只动这些位，其余位保留；意图先落 NVS，再下发芯片，回读校验，
// 不一致就置 pending 由 poll() 持续复核补发（绝不用芯片读数覆盖用户意图）。
//
// V91 加了线补（Vout 压降补偿）三档开关，位序接在原来 21 位后面：
//   bit21 线补总开关 = Reg0x14 bit0（手册反相：0=有线补）+ Reg0x113 bit6（1=使能）
//   bit22 快充下线补 = Reg0x113 bit4
//   bit23 线补斜率   = Reg0x113 bit5（手册反相：0=100mV/A，1=65mV/A）
// Reg0x14 在**低页**、Reg0x113 在**高页**：这两页同时出现是第一次，所以下发顺序有讲究
// （见 proto.cpp 的 read_regs/write_regs 分页派发）。
// 开关表从 21 位长到 24 位 = NVS 掩码语义变了。旧固件存过 pswN 的机器，新三位在旧值里
// 一定是 0，直接下发会把出厂默认"开着"的线补关掉。所以加了表版本键 pswv：
// 版本落后时，新三**采纳芯片当前读数**（= 一个字节都不改），旧 21 位仍尊重用户意图。
#pragma once

#include <stdint.h>

namespace proto {

constexpr int kCh = 4;  // 4 路，每路一颗 SW3538

// 一个开关 = 若干"寄存器字段"（PPS 必须同时动两个寄存器，线补必须同时动低页+高页）
struct Field {
  uint16_t reg;      // <0x100 = 低页寄存器；>=0x100 = 高页 bank1（总线下发低 8 位，由 meas 层分页）
  uint8_t mask;      // 本开关占的位
  uint8_t on_val;    // 开启时这些位的目标值（mask 的子集；反相位可以是 0）
  uint8_t off_val;   // 关闭时的目标值
};

struct Switch {
  const char* name;
  Field f[2];
  uint8_t nf;         // 实际用了几个字段（1 或 2）
  uint8_t or_fields;  // 1 = 任一字段生效即算"允许"（PPS：自动配置开着，或任一档位开着）
};

// 开关表（下标即 NVS/接口里 u32 掩码的位序）
extern const Switch kSw[];
extern const int kSwCount;
constexpr int kSwPps = 18;  // PPS（0x124 bit7..4）
constexpr int kSwPd = 13;   // PD 协议总使能（0x122 bit0）

uint32_t all_mask();             // 全部开关都允许（= 出厂默认）

void begin();   // 读芯片基线 + 恢复 NVS 意图（没保存过就采纳芯片值，一个字节都不写）
void poll();    // 主循环周期调用：轮转复核每一路掩码，发现被冲掉就补发

bool set_switch(int ch, int idx, bool on);  // 单个开关（落 NVS + 标记待下发，主循环立刻执行）
bool set_mask(int ch, uint32_t mask);       // 整组开关
bool enable_all(int ch);                    // 全开（恢复出厂可协商范围）

// V81 关键改动：httpd 工作线程不再直接碰 I2C。
// 网页只写"意图 + NVS"，真正的下发由主循环执行（urgent 让它当拍就跑，约 20ms 内）。
// 原因：总线偶发不稳时一次读-改-写能耗十几秒，把唯一的 web 线程堵死 = 整个后台无响应
// （台架实测复现过两次）。
bool urgent();          // 有立刻要下发的通道
void clear_urgent();
void flush_pending();   // 把所有待下发通道落到芯片（只给主循环调，web 线程不调）

// 通道状态（ch 越界返回安全默认值）
uint32_t cfg_bits(int ch);    // 期望值（位序 = kSw 下标）
uint32_t chip_bits(int ch);   // 最近一次芯片回读拼出的同布局
bool chip_ok(int ch);
bool pending(int ch);
const char* last_error(int ch);

// Reg0x09 的"快充协议指示"是否被该路开关允许。
// 芯片不会在改开关后自动清零 0x09，展示层必须用它过滤历史值，
// 否则用户会看到"关了还在用 PPS"。
bool neg_allowed(int ch, uint8_t neg);
uint32_t violations(int ch);  // 开关已关、芯片仍报出该协议的累计次数

// 台架自检用（串口命令 "pd"）：只改芯片 Reg0x124、不更新期望值，
// 用来验证 poll() 的"发现漂移→自动补发"。生产路径不调用。
void debug_force_124(int ch, uint8_t v);

// 台架自检用（串口命令 "lc"）：把该路的 Reg0x14/Reg0x113 强写成芯片上电默认值
// （0xF0 / 0xFF），期望值不动 —— 用来模拟"整机断电后芯片回到默认、固件要按 NVS 意图
// 重新把线补压回去"这条路径。生产路径不调用。
void debug_force_lc_defaults(int ch);

void dump();  // 串口打印（调试命令 "pm"）

}  // namespace proto
