// fan.cpp — 见 fan.h
#include "fan.h"

#include <stdio.h>

#include "driver/ledc.h"
#include "nvs.h"

#include "board_pins.h"
#include "meas.h"

namespace fan {
namespace {

constexpr const char* kNvsNs = "cpm";
constexpr uint32_t kCadenceMs = 2000;  // 原厂 Fan::update 的闸门

// 默认值 = 重建工程对原厂配置的还原：40℃ 起转、起步 30%、65℃ 全速、100%
// 过温强制线 70%…70℃ 是我们加的（原厂没有），手动/关闭模式都不能越过它。
Cfg g_cfg = {kAuto, 60, 400, 30, 650, 100, 700};
uint32_t g_last_ms = 0;
uint8_t g_applied = 0;
bool g_forced = false;
bool g_ready = false;

void write_pwm(uint8_t pct) {
  if (!g_ready) return;
  const uint32_t top = (1u << board::LEDC_FAN_BITS) - 1u;
  ledc_set_duty(LEDC_LOW_SPEED_MODE, (ledc_channel_t)board::LEDC_CH_FAN,
                (uint32_t)pct * top / 100u);
  ledc_update_duty(LEDC_LOW_SPEED_MODE, (ledc_channel_t)board::LEDC_CH_FAN);
  g_applied = pct;
}

// 原厂曲线：t<=start 停转；t>=full 全速；中间线性，下限是 min 而不是从 0 爬
uint8_t curve_pct(float t) {
  const float start = (float)g_cfg.start_dc / 10.0f;
  const float full = (float)g_cfg.full_dc / 10.0f;
  if (t <= start) return 0;
  if (t >= full) return g_cfg.max_pct;
  const float f = (float)(g_cfg.max_pct - g_cfg.min_pct) * (t - start) / (full - start) +
                  (float)g_cfg.min_pct;
  return (uint8_t)(f + 0.5f);
}

void apply() {
  const meas::Snapshot s = meas::snapshot();
  uint8_t want;
  if (!s.tmp_ok) {
    // 板温读不到时不能当"凉"处理把风扇停掉——这台机器除了风扇没有任何热保护。
    // 按曲线起步值跑，等读数恢复再正常走。
    want = g_cfg.min_pct;
  } else if (g_cfg.mode == kOff) {
    want = 0;
  } else if (g_cfg.mode == kManual) {
    want = g_cfg.manual_pct;
  } else {
    want = curve_pct(s.temperature);
  }
  const bool now_forced = s.tmp_ok && (s.temperature >= (float)g_cfg.floor_dc / 10.0f);
  if (now_forced && want < g_cfg.max_pct) {
    if (!g_forced) {
      printf("fan: %.1fC 到达强制线 %.1fC -> 拉满 %u%%（原 %u%%，模式 %u）\n", s.temperature,
             (float)g_cfg.floor_dc / 10.0f, (unsigned)g_cfg.max_pct, (unsigned)want,
             (unsigned)g_cfg.mode);
    }
    want = g_cfg.max_pct;
  }
  g_forced = now_forced;
  if (want != g_applied) write_pwm(want);
}

bool save_nvs() {
  nvs_handle_t h;
  if (nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) return false;
  const char* const keys[7] = {"fmode", "fmpct", "fstdc", "fminp", "ffuldc", "fmaxp", "fflrdc"};
  const int32_t vals[7] = {g_cfg.mode,  g_cfg.manual_pct, (int32_t)g_cfg.start_dc,
                           g_cfg.min_pct, (int32_t)g_cfg.full_dc, g_cfg.max_pct,
                           (int32_t)g_cfg.floor_dc};
  bool ok = true;
  for (int i = 0; i < 7; ++i) ok = (nvs_set_i32(h, keys[i], vals[i]) == ESP_OK) && ok;
  if (ok) nvs_commit(h);
  nvs_close(h);
  return ok;
}

}  // namespace

const Cfg& cfg() { return g_cfg; }
uint8_t applied() { return g_applied; }
bool forced() { return g_forced; }

void begin() {
  ledc_timer_config_t t = {};
  t.speed_mode = LEDC_LOW_SPEED_MODE;
  t.duty_resolution = (ledc_timer_bit_t)board::LEDC_FAN_BITS;
  t.timer_num = LEDC_TIMER_1;  // TIMER_0 是背光
  t.freq_hz = board::LEDC_FAN_FREQ;
  t.clk_cfg = LEDC_AUTO_CLK;
  if (ledc_timer_config(&t) != ESP_OK) {
    printf("fan: timer init FAILED\n");
    return;
  }
  ledc_channel_config_t ch = {};
  ch.speed_mode = LEDC_LOW_SPEED_MODE;
  ch.channel = (ledc_channel_t)board::LEDC_CH_FAN;  // CHANNEL_0 是背光
  ch.timer_sel = LEDC_TIMER_1;
  ch.intr_type = LEDC_INTR_DISABLE;
  ch.duty = 0;
  ch.gpio_num = board::PIN_FAN_PWM;
  if (ledc_channel_config(&ch) != ESP_OK) {
    printf("fan: channel init FAILED\n");
    return;
  }
  g_ready = true;
  apply();
  printf("fan: GPIO%d PWM %uHz/%ubit ready，mode=%u applied=%u%%\n", board::PIN_FAN_PWM,
         (unsigned)board::LEDC_FAN_FREQ, (unsigned)board::LEDC_FAN_BITS, (unsigned)g_cfg.mode,
         (unsigned)g_applied);
}

void update(uint32_t now_ms) {
  if (now_ms - g_last_ms < kCadenceMs) return;
  g_last_ms = now_ms;
  apply();
}

bool set_cfg(const Cfg& c) {
  if (c.mode > kOff) return false;
  if (c.manual_pct > 100 || c.min_pct > 100 || c.max_pct > 100) return false;
  if (c.max_pct < c.min_pct) return false;
  if (c.start_dc < 0 || c.start_dc > 1200) return false;
  if (c.full_dc <= c.start_dc || c.full_dc > 1500) return false;  // 至少留 0.1℃ 跨度
  if (c.floor_dc < 450 || c.floor_dc > 900) return false;         // 45..90℃
  g_cfg = c;
  if (!save_nvs()) return false;
  apply();  // 立刻生效，不等下一个 2 秒闸门
  return true;
}

void load_nvs() {
  nvs_handle_t h;
  if (nvs_open(kNvsNs, NVS_READONLY, &h) != ESP_OK) return;
  const char* const keys[7] = {"fmode", "fmpct", "fstdc", "fminp", "ffuldc", "fmaxp", "fflrdc"};
  int32_t vals[7] = {g_cfg.mode,  g_cfg.manual_pct, (int32_t)g_cfg.start_dc,
                     g_cfg.min_pct, (int32_t)g_cfg.full_dc, g_cfg.max_pct,
                     (int32_t)g_cfg.floor_dc};
  for (int i = 0; i < 7; ++i) nvs_get_i32(h, keys[i], &vals[i]);
  nvs_close(h);
  Cfg c = {(uint8_t)vals[0], (uint8_t)vals[1], (int16_t)vals[2], (uint8_t)vals[3],
           (int16_t)vals[4], (uint8_t)vals[5], (int16_t)vals[6]};
  if (c.mode > kOff) c.mode = kAuto;
  if (c.manual_pct > 100) c.manual_pct = 100;
  if (c.min_pct > 100) c.min_pct = 100;
  if (c.max_pct > 100 || c.max_pct < c.min_pct) c.max_pct = 100;
  if (c.start_dc < 0 || c.start_dc > 1200) c.start_dc = 400;
  if (c.full_dc <= c.start_dc || c.full_dc > 1500) c.full_dc = 650;
  if (c.floor_dc < 450 || c.floor_dc > 900) c.floor_dc = 700;
  g_cfg = c;
  printf("fan: NVS mode=%u manual=%u%% curve %.1f..%.1fC %u..%u%% floor %.1fC\n",
         (unsigned)c.mode, (unsigned)c.manual_pct, (float)c.start_dc / 10.0f,
         (float)c.full_dc / 10.0f, (unsigned)c.min_pct, (unsigned)c.max_pct,
         (float)c.floor_dc / 10.0f);
  apply();
}

void status_json(char* out, size_t n) {
  const meas::Snapshot s = meas::snapshot();
  snprintf(out, n,
           "{\"mode\":%u,\"manual\":%u,\"start\":%.1f,\"minp\":%u,\"full\":%.1f,\"max\":%u,"
           "\"floor\":%.1f,\"temp\":%.1f,\"tmp_ok\":%s,\"applied\":%u,\"forced\":%s,"
           "\"pwm_hz\":%u,\"pin\":%d}",
           (unsigned)g_cfg.mode, (unsigned)g_cfg.manual_pct, (float)g_cfg.start_dc / 10.0f,
           (unsigned)g_cfg.min_pct, (float)g_cfg.full_dc / 10.0f, (unsigned)g_cfg.max_pct,
           (float)g_cfg.floor_dc / 10.0f, s.temperature, s.tmp_ok ? "true" : "false",
           (unsigned)g_applied, g_forced ? "true" : "false", (unsigned)board::LEDC_FAN_FREQ,
           board::PIN_FAN_PWM);
}

}  // namespace fan
