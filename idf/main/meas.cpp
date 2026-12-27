// meas.cpp — 见 meas.h
#include "meas.h"

#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "board_pins.h"
#include "panel_lcd.h"

namespace meas {
namespace {

constexpr uint8_t INA_ADDR = 0x40;
constexpr uint8_t TMP_ADDR = 0x48;
constexpr uint8_t MUX_ADDR = 0x70;
constexpr uint8_t SW_ADDR = 0x3C;

// ---- I2C 句柄 ----
i2c_master_bus_handle_t g_bus = nullptr;
i2c_master_dev_handle_t g_ina = nullptr, g_tmp = nullptr, g_mux = nullptr, g_sw = nullptr;

bool i2c_write(i2c_master_dev_handle_t dev, const uint8_t* data, size_t n) {
  return i2c_master_transmit(dev, data, n, 100) == ESP_OK;
}
bool i2c_wread(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t* out, size_t n) {
  return i2c_master_transmit_receive(dev, &reg, 1, out, n, 100) == ESP_OK;
}
bool i2c_read(i2c_master_dev_handle_t dev, uint8_t* out, size_t n) {
  return i2c_master_receive(dev, out, n, 100) == ESP_OK;
}

// ---- TCA9548A ----
bool mux_select(int ch) {
  const uint8_t m = (uint8_t)(1 << ch);
  return i2c_write(g_mux, &m, 1);
}

// ---- INA226（输入侧）----
constexpr float INA_CUR_LSB = 25.0f / 32768.0f;  // 3mΩ / 25A（原厂 [F] 常量）
bool ina_w16(uint8_t reg, uint16_t v) {
  const uint8_t b[3] = {reg, (uint8_t)(v >> 8), (uint8_t)v};
  return i2c_write(g_ina, b, 3);
}
bool ina_r16(uint8_t reg, uint16_t& v) {
  uint8_t b[2];
  if (!i2c_wread(g_ina, reg, b, 2)) return false;
  v = (uint16_t)((b[0] << 8) | b[1]);
  return true;
}
bool ina_begin() {
  if (!ina_w16(0x00, 0x0000)) return false;          // reset
  vTaskDelay(pdMS_TO_TICKS(10));
  // 平均 4 次、转换 8.244ms、连续测 shunt+bus（原厂用 mode1 单次+软件重触发，此处取连续等价）
  if (!ina_w16(0x00, (4 << 9) | (7 << 6) | (7 << 3) | 7)) return false;
  // CAL = 0.00512 / (lsb × 3mΩ)
  const float cal = 0.00512f / (INA_CUR_LSB * 0.003f);
  return ina_w16(0x05, (uint16_t)(cal + 0.5f));
}

// ---- TMP112 ----
bool tmp_read(float& celsius) {
  uint8_t b[2];
  if (!i2c_wread(g_tmp, 0x00, b, 2)) return false;
  const int16_t raw = (int16_t)((b[0] << 8) | b[1]);
  celsius = (float)(raw >> 4) * 0.0625f;  // 12 位左对齐，0.0625℃/LSB
  return true;
}

// ---- SW3538 ----
bool sw_write(uint8_t reg, uint8_t v) {
  const uint8_t b[2] = {reg, v};
  return i2c_write(g_sw, b, 2);
}
bool sw_read(uint8_t reg, uint8_t* out, size_t n) {
  return i2c_wread(g_sw, reg, out, n);
}
bool sw_unlock() {
  // 原厂序列 + ADC 强制打开（RG §2.14/2.17 手册定案 2026-10-25）：
  //   0x10: 0x20→0x40→0x80   解锁（§2.10）
  //   0x15: 0x20→0x40→0x80   0x16-0x19 写使能（§2.14）
  //   0x10: 0x81             切 bank1
  //   0x15: 0xEF  => Reg0x115=寄存器模式（bit4=0）——PSET 下锁存测量不工作
  //   0x80: 0x00  => Reg0x180=0 回低页
  //   0x18: 0xF0  => 强制打开 VOUT/VIN/通路1/通路2 电流 ADC（§2.17：bit7/6/5/4）
  //     ——寄存器模式下 ADC 不会自动跑，不开则电流锁存恒 0；
  //        0x19 是"强制关闭"寄存器，绝不写非零（0x19=0x80 曾致电压恒 0）
  //     ——0x16/0x17 是 DAC 限流强制位，不碰（乱写曾致 C 口无输出）
  return sw_write(0x10, 0x20) && sw_write(0x10, 0x40) && sw_write(0x10, 0x80) &&
         sw_write(0x15, 0x20) && sw_write(0x15, 0x40) && sw_write(0x15, 0x80) &&
         sw_write(0x10, 0x81) &&
         sw_write(0x15, 0xEF) &&
         sw_write(0x80, 0x00) &&
         sw_write(0x18, 0xF0);
}
bool sw_latch(uint8_t sel, uint16_t& raw) {  // RG §2.23-2.25
  if (!sw_write(0x40, sel)) return false;
  // 逐字节读（对齐原厂反汇编/重建版；2 字节连读虽实测可用，但自增未被手册背书）
  uint8_t lo = 0, hi = 0;
  if (!sw_read(0x41, &lo, 1)) return false;
  if (!sw_read(0x42, &hi, 1)) return false;
  raw = (uint16_t)(lo | ((hi & 0x7F) << 8));  // 0x41=adc[7:0]，0x42[6:0]=adc[14:8]
  return true;
}

Snapshot g_snap;
bool g_inited[4] = {false, false, false, false};
uint8_t g_od[4] = {0, 0, 0, 0};  // 各路 Reg0x0D 原始值（调试映射用）
// 快照读写自旋锁：meas 任务写、LVGL 任务读，结构体拷贝中途被抢占会让
// UI 读到"半个新半个旧"的撕裂快照（实测：卡片在场位/电流字段上永久错位）
static portMUX_TYPE g_snap_mux = portMUX_INITIALIZER_UNLOCKED;

// 卡死总线恢复：上电/复位时从机可能占着 SDA，发 9 个 SCL 脉冲 + STOP 释放
void bus_recover() {
  gpio_config_t io = {};
  io.pin_bit_mask = (1ULL << board::PIN_SDA) | (1ULL << board::PIN_SCL);
  io.mode = GPIO_MODE_OUTPUT_OD;
  io.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&io);
  gpio_set_level((gpio_num_t)board::PIN_SCL, 1);
  gpio_set_level((gpio_num_t)board::PIN_SDA, 1);
  vTaskDelay(pdMS_TO_TICKS(1));
  for (int i = 0; i < 9; ++i) {
    gpio_set_level((gpio_num_t)board::PIN_SCL, 0);
    esp_rom_delay_us(5);
    gpio_set_level((gpio_num_t)board::PIN_SCL, 1);
    esp_rom_delay_us(5);
    if (gpio_get_level((gpio_num_t)board::PIN_SDA)) break;  // SDA 已释放
  }
  // STOP：SCL 高时 SDA 由低到高
  gpio_set_level((gpio_num_t)board::PIN_SDA, 0);
  esp_rom_delay_us(5);
  gpio_set_level((gpio_num_t)board::PIN_SCL, 1);
  esp_rom_delay_us(5);
  gpio_set_level((gpio_num_t)board::PIN_SDA, 1);
}

void bus_scan() {  // 上电扫描一遍，把真实挂在总线上的设备打出来
  printf("meas: bus scan:");
  for (int a = 0x08; a < 0x78; ++a) {
    i2c_master_dev_handle_t d;
    i2c_device_config_t dc = {};
    dc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dc.device_address = a;
    dc.scl_speed_hz = 100000;
    if (i2c_master_bus_add_device(g_bus, &dc, &d) == ESP_OK) {
      if (i2c_master_probe(g_bus, a, 50) == ESP_OK) printf(" 0x%02X", a);
      i2c_master_bus_rm_device(d);
    }
  }
  printf("\n");
}

void measure_route(int ch, Snapshot& s) {
  Port& a = s.ports[ch];        // A 口（通路1，二次实测确认）
  Port& c = s.ports[4 + ch];    // C 口（通路2）
  if (!mux_select(ch)) {
    a.present = c.present = false;
    return;
  }
  if (!g_inited[ch]) {
    g_inited[ch] = sw_unlock();
    if (!g_inited[ch]) {
      a.present = c.present = false;
      return;
    }
  }
  uint16_t i1 = 0, i2 = 0, vraw = 0;
  const bool ok = sw_latch(1, i1) && sw_latch(2, i2) && sw_latch(11, vraw);
  if (!ok) {
    g_inited[ch] = false;  // 下轮重新解锁
    a.present = c.present = false;
    return;
  }
  // 在位参考：Reg0x0D（语义待定，仅作电气检测的补充）
  uint8_t od = 0;
  const bool od_ok = sw_read(0x0D, &od, 1);
  uint8_t pr = 0;
  const bool pr_ok = sw_read(0x09, &pr, 1);  // 协议 ID（RG：低 4 位）
  if (od_ok) g_od[ch] = od;
  // 在位判定：电气检测优先（有电压/电流即在位）。0x0D 位语义存疑（曾把全部
  // A 口判成未启用），只作参考之一。
  s.proto[ch] = pr_ok ? (pr & 0x0F) : 0xFF;
  a.voltage = c.voltage = (float)vraw * 0.001f;               // 1mV/bit
  // 坏点滤波：偶发锁存毛刺（如 5.12V 单轮跳 0.02V）——保持上一帧电压
  static float last_v[4] = {0, 0, 0, 0};
  if (a.voltage < 0.5f && last_v[ch] > 1.0f) a.voltage = c.voltage = last_v[ch];
  last_v[ch] = a.voltage;
  // 映射（2026-10-25 双设备日志定案：i1=C口、i2=A口；电流显示"反了"+三次观察全部吻合）
  a.current = (float)i2 * 0.0025f;                            // 2.5mA/bit @5mΩ
  c.current = (float)i1 * 0.0025f;

  // 在位/运行判定：放在电压电流更新之后（原来用上一轮值），并做 2 次采样
  // 消抖。锁存偶发 0V/0A 会让 present 翻转 -> 卡片"未启用/运行中"每秒变 ->
  // 整张卡重绘（P2/P3 的"整片刷新/数字下方也刷"）。
  // 只按电流判"在位/运行"：5V 空载输出也会 V>1，之前把所有口都判成运行中。
  // 0.02A 以上算有负载；满电涓流 0A 会显示未启用（od 语义不可靠，不再参与）。
  const bool a_now = (a.current > 0.02f);
  const bool c_now = (c.current > 0.02f);
  static uint8_t a_cnt[4] = {0}, c_cnt[4] = {0};
  static bool a_state[4] = {false}, c_state[4] = {false};
  if (a_now != a_state[ch]) {
    if (++a_cnt[ch] >= 2) { a_state[ch] = a_now; a_cnt[ch] = 0; }
  } else {
    a_cnt[ch] = 0;
  }
  if (c_now != c_state[ch]) {
    if (++c_cnt[ch] >= 2) { c_state[ch] = c_now; c_cnt[ch] = 0; }
  } else {
    c_cnt[ch] = 0;
  }
  a.present = a_state[ch];
  c.present = c_state[ch];
  a.active = a.present;  // 在位即"运行中"（0A=满电涓流，比电流阈值更符合直觉）
  c.active = c.present;
}

void meas_task(void*) {
  uint32_t seq = 0;
  while (true) {
    Snapshot s = {};
    s.seq = ++seq;
    uint16_t bv = 0, cur = 0, pw = 0;
    s.ina_ok = ina_r16(0x02, bv) && ina_r16(0x04, cur) && ina_r16(0x03, pw);
    if (s.ina_ok) {
      s.in_voltage = (float)bv * 0.00125f;
      s.in_current = (float)(int16_t)cur * INA_CUR_LSB;
      s.in_power = (float)pw * (25.0f * INA_CUR_LSB);
    }
    s.tmp_ok = tmp_read(s.temperature);
    for (int ch = 0; ch < 4; ++ch) measure_route(ch, s);
    // 定标调试打印（每 8 轮）：原始码值 + 换算，供 P0 实载定标对照
    if ((seq % 8) == 0) {
      printf("[meas] in=%.2fV/%.2fA/%.0fW T=%.1f od=%02X%02X%02X%02X | "
             "1A %.3fA 1C %.3fA V1=%.2f | 2A %.3fA 2C %.3fA V2=%.2f | "
             "3A %.3fA 3C %.3fA V3=%.2f | 4A %.3fA 4C %.3fA V4=%.2f\n",
             s.in_voltage, s.in_current, s.in_power, s.temperature,
             g_od[3], g_od[2], g_od[1], g_od[0],
             s.ports[0].current, s.ports[4].current, s.ports[0].voltage,
             s.ports[1].current, s.ports[5].current, s.ports[1].voltage,
             s.ports[2].current, s.ports[6].current, s.ports[2].voltage,
             s.ports[3].current, s.ports[7].current, s.ports[3].voltage);
      // v17：传输重启计数（自愈+手动）。静止时为固定值；若每次肉眼细线
      // 出现时这里也涨，"重启疤痕"归因即坐实。
      static uint32_t s_last_rest = 0;
      const uint32_t rc = panel_restarts();
      if (rc != s_last_rest) {
        printf("[panel] transmission restarts=%u (+%u)\n",
               (unsigned)rc, (unsigned)(rc - s_last_rest));
        s_last_rest = rc;
      }
    }
    taskENTER_CRITICAL(&g_snap_mux);
    g_snap = s;
    taskEXIT_CRITICAL(&g_snap_mux);
    // 总线全挂（probe timeout/全 0）时 3s 重试，别每 1s 打一串超时日志、
    // 也别让 I2C 超时占着任务影响显示刷新的时序。
    bool any = s.ina_ok || s.tmp_ok;
    for (int i = 0; i < 8; ++i) if (s.ports[i].present) any = true;
    vTaskDelay(pdMS_TO_TICKS(any ? 1000 : 3000));
  }
}

}  // namespace

bool begin() {
  bus_recover();
  i2c_master_bus_config_t bc = {};
  bc.i2c_port = 0;
  bc.sda_io_num = (gpio_num_t)board::PIN_SDA;
  bc.scl_io_num = (gpio_num_t)board::PIN_SCL;
  bc.clk_source = I2C_CLK_SRC_DEFAULT;
  bc.glitch_ignore_cnt = 7;
  bc.flags.enable_internal_pullup = true;
  if (i2c_new_master_bus(&bc, &g_bus) != ESP_OK) {
    printf("meas: i2c bus init FAILED\n");
    return false;
  }
  i2c_device_config_t dc = {};
  dc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  dc.scl_speed_hz = 400000;
  dc.device_address = INA_ADDR;
  i2c_master_bus_add_device(g_bus, &dc, &g_ina);
  dc.device_address = TMP_ADDR;
  i2c_master_bus_add_device(g_bus, &dc, &g_tmp);
  dc.device_address = MUX_ADDR;
  i2c_master_bus_add_device(g_bus, &dc, &g_mux);
  dc.device_address = SW_ADDR;
  i2c_master_bus_add_device(g_bus, &dc, &g_sw);

  bus_scan();

  const bool ina = ina_begin();
  float t = 0;
  const bool tmp = tmp_read(t);
  bool sw_ok[4] = {false, false, false, false};
  for (int ch = 0; ch < 4; ++ch) {
    if (!mux_select(ch)) continue;
    uint8_t id = 0;
    sw_ok[ch] = sw_read(0x00, &id, 1) || sw_read(0x41, &id, 1);
    if (sw_ok[ch]) {
      g_inited[ch] = sw_unlock();
      uint16_t i1, i2, v;
      sw_ok[ch] = sw_latch(1, i1) && sw_latch(2, i2) && sw_latch(11, v);
      if (sw_ok[ch]) {
        g_snap.ports[ch].present = g_snap.ports[4 + ch].present = true;
        g_snap.ports[ch].voltage = g_snap.ports[4 + ch].voltage = (float)v * 0.001f;
        g_snap.ports[ch].current = (float)i1 * 0.0025f;
        g_snap.ports[4 + ch].current = (float)i2 * 0.0025f;
        g_snap.ports[ch].active = g_snap.ports[ch].current > 0.03f;
        g_snap.ports[4 + ch].active = g_snap.ports[4 + ch].current > 0.03f;
      }
    }
  }
  g_snap.ina_ok = ina;
  g_snap.tmp_ok = tmp;
  printf("meas: self-test ina=%d tmp=%d sw1=%d sw2=%d sw3=%d sw4=%d\n",
         (int)ina, (int)tmp, (int)sw_ok[0], (int)sw_ok[1], (int)sw_ok[2], (int)sw_ok[3]);

  xTaskCreatePinnedToCore(meas_task, "meas", 6144, nullptr, 2, nullptr, 1);
  return true;
}

Snapshot snapshot() {
  Snapshot out;
  taskENTER_CRITICAL(&g_snap_mux);
  out = g_snap;
  taskEXIT_CRITICAL(&g_snap_mux);
  return out;
}

}  // namespace meas