// ============================================================================
//  board_pins.h — ChargeProMax 硬件引脚定义
//
//  全部取自交接包 ChargeProMax_Reverse/include/board_pins.h，来源标记：
//    [F] = 从原厂固件字节恢复（立即可验证）
//    [I] = 收敛证据推断
//  本工程目前只用面板/背光/按键；I2C 等外设引脚后续开发时再启用。
// ============================================================================
#pragma once

#include <stdint.h>

namespace board {

// -------------------------------------------------------- backlight PWM [F]
// ledcSetup(0, 20000, 8); ledcAttachPin(7, 0);
constexpr int      PIN_TFT_BL      = 7;
constexpr uint8_t  LEDC_CH_TFT_BL  = 0;
constexpr uint32_t LEDC_BL_FREQ    = 20000;
constexpr uint8_t  LEDC_BL_BITS    = 8;

// ------------------------------------------------------------- fan PWM [F/U]
// 原厂：Fan::begin() = ledcSetup(2, f, 8) + ledcAttachPin(15, 2)，占空比 8 位，
// 每 2000ms 按温度曲线重算（交接包 06-control-flow-and-state.md §Fan::begin、
// 05-multiport-protection.md §6、07-source-reconstruction.md 引脚表）。
// 频率 f 在原厂代码里是变量、没能从二进制恢复出来，交接包 08 把它列为未核实项 #8
// （要定就示波器量 GPIO15）。这里按四线风扇通用的 25kHz 走。
constexpr int      PIN_FAN_PWM     = 15;
constexpr uint8_t  LEDC_CH_FAN     = 1;
constexpr uint32_t LEDC_FAN_FREQ   = 25000;
constexpr uint8_t  LEDC_FAN_BITS   = 8;

// ----------------------------------------------------------------- keys [F/I]
constexpr int PIN_KEY_A  = 0;  // 待定用途（用户 2026-10-25；同时是 BOOT 键，复位瞬间别按住）
constexpr int PIN_KEY_B  = 6;  // 下翻页（用户 2026-10-25）  // 上拉输入
constexpr int PIN_KEY_UP = 5;  // 上翻页（用户 2026-10-25）  // [U] UP 键（用户 2026-10-24 确认；交接包曾标"用途未知"）

// --------------------------------------------------------- TFT RGB panel [F]
// 逻辑横屏 960x376；面板物理竖屏 376x960，经旋转映射呈现横屏。
constexpr int TFT_WIDTH  = 960;
constexpr int TFT_HEIGHT = 376;

// 同步信号
constexpr int PIN_TFT_DE    = 20;
constexpr int PIN_TFT_VSYNC = 18;
constexpr int PIN_TFT_HSYNC = 8;
constexpr int PIN_TFT_PCLK  = 19;

// 红色 5 位（R0 = 低位）
constexpr int PIN_TFT_R0 = 11;
constexpr int PIN_TFT_R1 = 10;
constexpr int PIN_TFT_R2 = 9;
constexpr int PIN_TFT_R3 = 46;
constexpr int PIN_TFT_R4 = 3;

// 绿色 6 位
constexpr int PIN_TFT_G0 = 48;
constexpr int PIN_TFT_G1 = 47;
constexpr int PIN_TFT_G2 = 21;
constexpr int PIN_TFT_G3 = 14;
constexpr int PIN_TFT_G4 = 13;
constexpr int PIN_TFT_G5 = 12;

// 蓝色 5 位
constexpr int PIN_TFT_B0 = 41;
constexpr int PIN_TFT_B1 = 40;
constexpr int PIN_TFT_B2 = 39;
constexpr int PIN_TFT_B3 = 38;
constexpr int PIN_TFT_B4 = 45;

// 面板复位：无 GPIO 复位脚（与模组 EN 同源），上电靠 RC 延时，软件只发 SWRESET。

// 9-bit 软件 SPI（ST7701SN 命令通道，无 DC 脚）
constexpr int PIN_TFT_SDI = 42;
constexpr int PIN_TFT_SCL = 2;
constexpr int PIN_TFT_CS  = 1;

// RGB 时序（交接包 [F] 逐项恢复；flags 全 0）
constexpr uint32_t TFT_PCLK_HZ     = 15000000;
constexpr uint16_t TFT_HSYNC_FRONT = 20;
constexpr uint16_t TFT_HSYNC_PULSE = 2;
constexpr uint16_t TFT_HSYNC_BACK  = 20;
constexpr uint16_t TFT_VSYNC_FRONT = 20;
constexpr uint16_t TFT_VSYNC_PULSE = 2;
constexpr uint16_t TFT_VSYNC_BACK  = 20;

// ---- I2C 测量总线（老交接包 §3.1）----
constexpr int PIN_SDA = 16;  // 400kHz
constexpr int PIN_SCL = 17;  // 400kHz

}  // namespace board
