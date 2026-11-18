// proto.cpp — 见 proto.h（开关表按 RG108_3 v1.2 §2.38/2.41/2.42/2.43/2.45/2.46）
//
// 一次开关动作的完整链路：
//   1) 意图先写 NVS —— 芯片离线或写失败都不能让用户第二天开机发现"开关没保存"；
//   2) 拿 I2C 总线锁 → mux 选通该路 → 跑开机那套已上板验证过的解锁序列；
//   3) 分页自检（读 Reg0x115 必须是寄存器模式）；不通过就一个字节都不写；
//   4) 双读 6 个高页寄存器，逐字节一致才当基线；只改我们负责的位，其余保留；
//   5) 只写"确实有差异"的寄存器；
//   6) 再双读回验；期间用低页 0x16/0x17/0x18/0x19/0x1B/0x24 做分页护栏，
//      一旦被动过 = 分页没生效，立刻还原并放弃；
//   7) 期望值永不被芯片读数覆盖；不一致只置 pending，由 poll() 轮转复核补发。
#include "proto.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "nvs_flash.h"

#include "meas.h"

namespace proto {

// 下标即 u32 掩码的位序；reg<0x100 走低页读写，>=0x100 走 bank1（见 read_regs/write_regs）
constexpr Field fbit(uint16_t reg, uint8_t mask) { return {reg, mask, mask, 0}; }
// 手册里"0 = 使能"的反相位（Reg0x14 bit0 线补、Reg0x113 bit5 线补值 100mV/A）
constexpr Field fbit_inv(uint16_t reg, uint8_t mask) { return {reg, mask, 0, mask}; }
constexpr Switch S1(const char* name, Field a) { return {name, {a, Field{}}, 1, 0}; }
constexpr Switch S2(const char* name, Field a, Field b) { return {name, {a, b}, 2, 0}; }
constexpr Switch S2OR(const char* name, Field a, Field b) { return {name, {a, b}, 2, 1}; }

// 为什么 PPS 要同时动两个寄存器（RG108_3 手册 + 台架实测，2026-11-02）：
//   Reg0x125 bit6 = "PPS 档位自动配置"，默认 1 = 自动跟随系统功率。
//   自动模式下芯片自己生成 PPS APDO，**只清 Reg0x124 的 4 个档位位没有用**
//   （台架实测：单独关 0x124 档位无反应，关固定档 0x124 bit3..0 有反应，
//     只有把通路快充/ PD 总使能关掉才连带把 PPS 关掉）。
//   所以关 PPS = 0x125 bit6 置 0（手动）+ 0x124 bit7..4 清零，两者一起才成立。
const Switch kSw[] = {
    S1("苹果 2.4A", fbit(0x116, 0x10)),
    S1("三星 1.2V", fbit(0x116, 0x08)),
    S1("FCP", fbit(0x119, 0x04)),
    S1("低压 SCP", fbit(0x119, 0x02)),
    S1("高压 SCP", fbit(0x119, 0x01)),
    S1("PE", fbit(0x11A, 0x80)),
    S1("SFCP", fbit(0x11A, 0x40)),
    S1("AFC", fbit(0x11A, 0x20)),
    S1("QC2.0", fbit(0x11A, 0x10)),
    S1("QC3.0", fbit(0x11A, 0x08)),
    S1("QC3+", fbit(0x11A, 0x04)),
    S1("QC4+", fbit(0x11A, 0x02)),
    S1("传音 TFCP", fbit(0x11A, 0x01)),
    S1("PD 协议", fbit(0x122, 0x01)),
    S1("PD 9V 档", fbit(0x124, 0x01)),
    S1("PD 12V 档", fbit(0x124, 0x02)),
    S1("PD 15V 档", fbit(0x124, 0x04)),
    S1("PD 20V 档", fbit(0x124, 0x08)),
    S2OR("PPS 档位", fbit(0x124, 0xF0), fbit(0x125, 0x40)),
    S1("通路1 · C口快充", fbit(0x11B, 0x80)),
    S1("通路2 · A口快充", fbit(0x11B, 0x40)),
    // ---- V91：线补（RG108_3 v1.2 §2.13 Reg0x14 + §2.35 Reg0x113）----
    // 总开关要两处同时到位才算"开"：低页 Reg0x14 bit0 是芯片侧的 Vout 线补总使能（反相），
    // 高页 Reg0x113 bit6 是线补模块自己的使能。少一处就是关，避免"网页显示开、其实没补"。
    S2("线补（Vout 压降补偿）", fbit_inv(0x14, 0x01), fbit(0x113, 0x40)),
    S1("快充下线补", fbit(0x113, 0x10)),
    S1("线补斜率 100mV/A", fbit_inv(0x113, 0x20)),  // 关 = 65mV/A
};
const int kSwCount = (int)(sizeof(kSw) / sizeof(kSw[0]));

// 旧表（V81~V90）只覆盖 0..20 位；21..23 是 V91 新增的线补三档
constexpr uint32_t kLegacyBits = 0x1FFFFF;
constexpr uint32_t kV80Bits = 0x3FFF;  // V80 的 pmN 只覆盖 0..13
// 芯片离线、又必须给新增位一个值时按出厂默认取：协议类一律"允许"，
// 线补总开关/快充下线补 = 开（Reg0x14 bit0=0、0x113 bit6/4=1），
// 斜率位留 0 = 65mV/A（出厂就是这个值，100mV/A 是要用户主动选的更强补偿）
constexpr uint32_t kMigrDefault = 0xFFFFFFu & ~(1u << 23);

// 改了开关表就要同步 State::cfg 的默认值（0xFFFFFF = 24 位全 1）
static_assert(sizeof(kSw) / sizeof(kSw[0]) == 24, "kSw 表项数变了，更新 cfg 默认值");

namespace {

constexpr int kRegN = 9;
// 0x113 是线补（高页），0x14 是 Vout 线补总使能（**低页**，手册反相）
const uint16_t kRegs[kRegN] = {0x116, 0x119, 0x11A, 0x122, 0x124, 0x125, 0x11B, 0x113, 0x14};
// 分页护栏：低页里这些地址一旦被写脏，会直接影响限流/ADC（0x16/0x17 是 DAC 限流强制位）。
// V91 把 0x13 也加进来：它是 0x113 的"低页同地址"，分页没生效时高页写会打到它
// （bit5/4=通路 DPDM undriving、bit3/2/1=NTC/VIN/DIE 保护），改错了就是"网页点了没反应"以外
// 的真事故。我们从不用低页身份写 0x13，所以它能当纯护栏；反之 0x14 是我们自己要写的位，
// 不能进护栏表，改用"写之前强制回低页"来保证不会打到 Reg0x114（端口模式设置）。
const uint8_t kGuardLow[kRegN] = {0x16, 0x17, 0x18, 0x19, 0x1B, 0x24, 0x25, 0x13, 0x16};

constexpr const char* kNvsNs = "cpm";
constexpr const char* kVerKey = "pswv";  // 开关表版本：旧机器升级时让新增位采纳芯片现值
// 开关表版本号：NVS 里存的 pswN 掩码只有在版本号一致时才是"逐位可信"的。
// V91 把表从 21 位扩到 24 位（新增线补三档）→ 版本 1 → 2。
// 下次再往表尾加开关，把这个数 +1，并在 nvs_load() 里补上新位的归属。
constexpr uint32_t kSwTableVer = 2;

void key_name(int ch, char* out, size_t n) { snprintf(out, n, "psw%d", ch); }
void legacy_key_name(int ch, char* out, size_t n) { snprintf(out, n, "pm%d", ch); }

struct State {
  // 默认"全部允许"：万一在 begin() 之前就被查询，也不会对外显示成"协议全关"
  uint32_t cfg = 0xFFFFFF;
  uint32_t chip = 0;
  bool chip_ok = false;
  bool has_intent = false;
  // 旧版本存过的位（掩码）：begin() 里先采纳芯片现值，避免升级把"旧表根本没管过"的功能关掉
  uint32_t migr = 0;
  bool pending = false;
  uint32_t viol = 0;
  uint8_t viol_neg = 0xFF;  // 最近一次"已关仍报出"的协议码
  char err[48] = "";
};

State s_st[kCh];
volatile bool s_urgent = false;  // 有网页改动等着下发

int reg_slot(uint16_t reg) {
  for (int i = 0; i < kRegN; ++i) {
    if (kRegs[i] == reg) return i;
  }
  return -1;
}

uint32_t valid_mask() { return (uint32_t)((1u << kSwCount) - 1u); }

// 低页访问前先写 Reg0x180=0 确保 bit8（地址第 9 位）已清：
// 上一次 bank1 事务若在中途丢包，芯片会停在高位页，此时按低页地址发 0x14
// 实际打到 Reg0x114（端口模式设置）——那是会把输出搞死的寄存器。
bool low_read(uint16_t reg, uint8_t* out) {
  meas::sw_low_write(0x80, 0x00);
  return meas::sw_low_read((uint8_t)reg, out);
}
bool low_write(uint16_t reg, uint8_t val) {
  meas::sw_low_write(0x80, 0x00);
  return meas::sw_low_write((uint8_t)reg, val);
}

bool read_regs(uint8_t v[kRegN]) {
  for (int i = 0; i < kRegN; ++i) {
    const bool ok = kRegs[i] < 0x100 ? low_read(kRegs[i], &v[i])
                                     : meas::sw_bank1_read((uint8_t)(kRegs[i] & 0xFF), &v[i]);
    if (!ok) return false;
  }
  return true;
}

uint32_t decode(const uint8_t v[kRegN]) {
  uint32_t m = 0;
  for (int i = 0; i < kSwCount; ++i) {
    bool on = kSw[i].or_fields ? false : true;
    for (int k = 0; k < kSw[i].nf; ++k) {
      const int s = reg_slot(kSw[i].f[k].reg);
      if (s < 0) continue;
      const uint8_t hit = (uint8_t)(v[s] & kSw[i].f[k].mask);
      if (kSw[i].or_fields) {
        if (hit) on = true;              // 任一字段生效就算"允许"（PPS：自动开着 或 任一档位开着）
      } else if (hit != kSw[i].f[k].on_val) {
        on = false;                      // 所有字段都必须到位才算"允许"
      }
    }
    if (on) m |= (uint32_t)(1u << i);
  }
  return m;
}

// 只动各开关自己的位，寄存器其余位保持芯片现值
void merge(uint8_t v[kRegN], uint32_t m) {
  for (int i = 0; i < kSwCount; ++i) {
    const bool on = ((m >> i) & 1u) != 0u;
    for (int k = 0; k < kSw[i].nf; ++k) {
      const int s = reg_slot(kSw[i].f[k].reg);
      if (s < 0) continue;
      const uint8_t mask = kSw[i].f[k].mask;
      v[s] = (uint8_t)((v[s] & (uint8_t)~mask) | (on ? kSw[i].f[k].on_val : kSw[i].f[k].off_val));
    }
  }
}

bool write_regs(const uint8_t base[kRegN], const uint8_t want[kRegN]) {
  for (int i = 0; i < kRegN; ++i) {
    if (base[i] == want[i]) continue;  // 没差异就不碰这根寄存器
    const bool ok = kRegs[i] < 0x100 ? low_write(kRegs[i], want[i])
                                     : meas::sw_bank1_write((uint8_t)(kRegs[i] & 0xFF), want[i]);
    if (!ok) return false;
  }
  return true;
}

// 连读两遍必须逐字节一致：V80 台架实测到"该路正在协商时偶发读到脏值"，
// 脏读数一旦被当成基线做读-改-写，就会把掩码一点点改坏。
// 另外整体限时 700ms：总线出问题时每个 I2C 事务要等 100ms 超时，
// 不限时能把一次下发拖成十几秒 —— 那绝不能发生在 web 线程里。
bool read_stable(uint8_t v[kRegN], uint32_t* mask) {
  const int64_t deadline = esp_timer_get_time() + 700000;
  uint8_t a[kRegN] = {0}, b[kRegN] = {0};
  for (int t = 0; t < 3; ++t) {
    if (read_regs(a) && read_regs(b) && memcmp(a, b, kRegN) == 0) {
      memcpy(v, a, kRegN);
      if (mask) *mask = decode(a);
      return true;
    }
    if (esp_timer_get_time() > deadline) break;
    vTaskDelay(pdMS_TO_TICKS(2));
  }
  return false;
}

// 分页自检：Reg0x115 是开机写的 0xEF（bit4=0 = 寄存器模式）。
// 落在低页时读到的是解锁键寄存器（键序列最后写 0x80），(v & 0x1F) 不会是 0x0F。
bool bank1_present() {
  uint8_t v115 = 0;
  if (!meas::sw_bank1_read(0x15, &v115)) return false;
  return (v115 & 0x1F) == 0x0F;
}

void set_err(State& st, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(st.err, sizeof(st.err), fmt, ap);
  va_end(ap);
}

void save_nvs(int ch) {
  char key[8];
  key_name(ch, key, sizeof(key));
  nvs_handle_t h;
  if (nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_u32(h, key, s_st[ch].cfg);
  nvs_set_u32(h, kVerKey, kSwTableVer);  // 盖版本章：下次开机不再做"新增位采纳芯片值"
  nvs_commit(h);
  nvs_close(h);
}

// 读该路芯片当前开关（自带总线锁 + 稳定校验）
bool read_chip(int ch, uint32_t* out) {
  if (ch < 0 || ch >= kCh || !out) return false;
  if (!meas::bus_lock(1500)) return false;
  bool ok = false;
  uint8_t v[kRegN];
  if (meas::sw_session_begin(ch) && bank1_present() && read_stable(v, out)) ok = true;
  meas::sw_session_end();
  meas::bus_unlock();
  return ok;
}

// 把 st.cfg 下发到芯片并回读校验
bool apply(int ch) {
  State& st = s_st[ch];
  st.err[0] = 0;
  if (!meas::bus_lock(1500)) {
    set_err(st, "i2c busy");
    st.pending = true;
    return false;
  }

  bool ok = false;
  do {
    if (!meas::sw_session_begin(ch)) {
      set_err(st, "chip offline");
      st.chip_ok = false;
      st.pending = true;
      break;
    }
    if (!bank1_present()) {  // 进高页没成，连读数都不能信
      set_err(st, "bank1 not confirmed");
      st.pending = true;
      break;
    }

    uint8_t g0[kRegN] = {0};
    bool g_ok[kRegN] = {false};
    for (int i = 0; i < kRegN; ++i) g_ok[i] = meas::sw_low_read(kGuardLow[i], &g0[i]);

    uint8_t base[kRegN] = {0};
    uint32_t start = 0;
    if (!read_stable(base, &start)) {
      set_err(st, "read unstable");
      st.pending = true;
      break;
    }
    st.chip = start;
    st.chip_ok = true;

    if (start == st.cfg) {  // 芯片已经是目标值：一个字节都不写
      st.pending = false;
      ok = true;
      break;
    }

    uint8_t want[kRegN];
    memcpy(want, base, kRegN);
    merge(want, st.cfg);
    if (!write_regs(base, want)) {
      set_err(st, "write failed");
      st.pending = true;
      break;
    }

    uint8_t back[kRegN] = {0};
    uint32_t got = 0;
    const bool rb_ok = read_stable(back, &got);

    // 分页护栏：低页寄存器被动过 = 刚才的写落在低页，立刻还原并放弃
    bool paged = true;
    for (int i = 0; i < kRegN; ++i) {
      if (!g_ok[i]) continue;
      uint8_t now = 0;
      if (!meas::sw_low_read(kGuardLow[i], &now)) continue;
      if (now != g0[i]) {
        meas::sw_low_write(kGuardLow[i], g0[i]);
        paged = false;
      }
    }
    if (!paged) {
      set_err(st, "paging fault, restored");
      st.pending = true;
      break;
    }

    if (!rb_ok) {
      set_err(st, "readback unstable");
      st.pending = true;
      break;
    }
    st.chip = got;
    if (got != st.cfg) {
      set_err(st, "chip 0x%08X want 0x%08X", (unsigned)got, (unsigned)st.cfg);
      st.pending = true;  // 期望值不动，交给 poll() 复核补发
      break;
    }
    st.pending = false;
    ok = true;
  } while (false);

  meas::sw_session_end();
  meas::bus_unlock();

  if (ok) printf("proto: CH%d sw 0x%08X ok\n", ch + 1, (unsigned)st.cfg);
  else printf("proto: CH%d sw 0x%08X FAILED: %s\n", ch + 1, (unsigned)st.cfg,
              st.err[0] ? st.err : "unknown");
  return ok;
}

// Reg0x09 的协议指示需要哪些开关同时允许（手册 §2.7 的 3-0 编码）
bool neg_ok_for(uint32_t m, uint8_t neg) {
  auto on = [&](int idx) { return ((m >> idx) & 1u) != 0u; };
  switch (neg) {
    case 1: return on(8);              // QC2.0
    case 2: return on(9);              // QC3.0
    case 3: return on(10);             // QC3+
    case 4: return on(2);              // FCP
    case 5: return on(3) || on(4);     // SCP（低压/高压任一）
    case 6: return on(13);             // PD FIX
    case 7: return on(13) && on(kSwPps);  // PD PPS
    case 8:
    case 9: return on(5);              // PE1.1 / PE2.0
    case 13: return on(6);             // SFCP
    case 14: return on(7);             // AFC
    case 15: return on(12);            // TFCP
    default: return true;              // 0 无快充 / 10-11 VOOC（本组开关管不到）/ 12 保留
  }
}

// 开关已关、芯片却仍报出该协议 → 记一次（这是唯一能在台架上发现"关错位"的证据）
void note_neg(int ch) {
  const meas::Snapshot s = meas::snapshot();
  const uint8_t neg = s.proto[ch];
  if (neg == 0 || neg == 0xFF) return;
  if (neg_ok_for(s_st[ch].cfg, neg)) return;
  State& st = s_st[ch];
  if (st.viol_neg != neg) {
    st.viol_neg = neg;
    printf("proto: CH%d VIOLATION 掩码已关但芯片仍报协议 %u（累计 %u 次）\n", ch + 1,
           (unsigned)neg, (unsigned)st.viol);
  }
  ++st.viol;
}

void nvs_load() {
  nvs_handle_t h;
  if (nvs_open(kNvsNs, NVS_READONLY, &h) != ESP_OK) return;
  // 开关表版本键：没有（或不等于当前版本）说明 pswN 是旧表存的，高位从没被管过
  uint32_t ver = 0;
  const esp_err_t get_ver = nvs_get_u32(h, kVerKey, &ver);
  const bool fresh = (get_ver == ESP_OK && ver == kSwTableVer);
  printf("proto: 开关表 v%u (NVS v%u rc=%d)%s\n", (unsigned)kSwTableVer, (unsigned)ver,
         (int)get_ver, fresh ? "" : " -> 新增位采纳芯片现值");
  for (int ch = 0; ch < kCh; ++ch) {
    char key[8];
    key_name(ch, key, sizeof(key));
    uint32_t m = 0;
    if (nvs_get_u32(h, key, &m) == ESP_OK) {
      s_st[ch].cfg = m & valid_mask();
      s_st[ch].has_intent = true;
      if (!fresh) s_st[ch].migr = valid_mask() & ~kLegacyBits;
      continue;
    }
    // V80 的 u16 旧键：位序 0..13 与 V81 开关表下标 0..13 完全一致（同一批寄存器位），
    // 直接搬过来，14 位以后（PD 档位/PPS/通路/线补）等开机读芯片补齐。
    char lk[8];
    legacy_key_name(ch, lk, sizeof(lk));
    uint16_t m16 = 0;
    if (nvs_get_u16(h, lk, &m16) == ESP_OK) {
      s_st[ch].cfg = (uint32_t)(m16 & 0x3FFFu);
      s_st[ch].has_intent = true;
      s_st[ch].migr = valid_mask() & ~kV80Bits;
      printf("proto: CH%d migrate legacy pmN 0x%04X -> sw 0x%08X\n", ch + 1, (unsigned)m16,
             (unsigned)s_st[ch].cfg);
    }
  }
  nvs_close(h);
}

}  // namespace

uint32_t all_mask() { return valid_mask(); }

void begin() {
  nvs_load();
  for (int ch = 0; ch < kCh; ++ch) {
    State& st = s_st[ch];
    uint32_t m = 0;
    st.chip_ok = read_chip(ch, &m);
    if (st.chip_ok) st.chip = m;
    if (st.migr) {
      // 旧固件没管过的位先照抄芯片现值：升级这件事本身不该改变任何输出
      const uint32_t mig = st.migr;
      const uint32_t before = st.cfg;
      st.cfg = (st.cfg & ~mig) | ((st.chip_ok ? m : kMigrDefault) & mig);
      st.migr = 0;
      save_nvs(ch);
      printf("proto: CH%d 开关表升级，位 0x%08X 采纳%s -> 掩码 0x%08X -> 0x%08X\n", ch + 1,
             (unsigned)mig, st.chip_ok ? "芯片现值" : "出厂默认", (unsigned)before,
             (unsigned)st.cfg);
    }
    if (!st.has_intent) {
      st.cfg = st.chip_ok ? m : valid_mask();
      printf("proto: CH%d adopt chip sw 0x%08X (no write)\n", ch + 1, (unsigned)st.cfg);
      continue;
    }
    if (!st.chip_ok) {
      st.pending = true;
      printf("proto: CH%d offline, saved sw 0x%08X pending\n", ch + 1, (unsigned)st.cfg);
      continue;
    }
    if (st.cfg == st.chip) {
      printf("proto: CH%d saved sw 0x%08X already in chip\n", ch + 1, (unsigned)st.cfg);
      continue;
    }
    printf("proto: CH%d restore saved sw 0x%08X (chip was 0x%08X)\n", ch + 1,
           (unsigned)st.cfg, (unsigned)st.chip);
    apply(ch);
  }
  dump();
}

void poll() {
  static int rr = 0;
  const int ch = rr;
  rr = (rr + 1) % kCh;
  State& st = s_st[ch];
  uint32_t m = 0;
  if (!read_chip(ch, &m)) {
    st.chip_ok = false;
    if (st.has_intent) st.pending = true;
    return;
  }
  st.chip = m;
  st.chip_ok = true;
  if (!st.has_intent) {
    st.cfg = m;  // 用户没表过态：继续采纳芯片值，不写
    st.pending = false;
  } else if (m != st.cfg) {
    printf("proto: CH%d chip drifted 0x%08X != want 0x%08X, re-assert\n", ch + 1,
           (unsigned)m, (unsigned)st.cfg);
    apply(ch);
  } else {
    st.pending = false;
  }
  note_neg(ch);
}

bool set_switch(int ch, int idx, bool on) {
  if (ch < 0 || ch >= kCh || idx < 0 || idx >= kSwCount) return false;
  const uint32_t b = (uint32_t)(1u << idx);
  const uint32_t m = on ? (s_st[ch].cfg | b) : (s_st[ch].cfg & ~b);
  return set_mask(ch, m);
}

bool set_mask(int ch, uint32_t mask) {
  if (ch < 0 || ch >= kCh) return false;
  State& st = s_st[ch];
  st.cfg = mask & valid_mask();
  st.has_intent = true;
  st.pending = true;
  save_nvs(ch);      // 意图先落盘：下发失败/芯片离线也不能丢
  s_urgent = true;   // 真正的 I2C 下发交给主循环（web 线程绝不碰总线）
  return true;
}

bool urgent() { return s_urgent; }
void clear_urgent() { s_urgent = false; }

// 把所有"待下发"的通道落到芯片。只允许主循环调用。
void flush_pending() {
  for (int ch = 0; ch < kCh; ++ch) {
    if (s_st[ch].pending) apply(ch);
  }
}

bool enable_all(int ch) { return set_mask(ch, valid_mask()); }

uint32_t cfg_bits(int ch) { return (ch >= 0 && ch < kCh) ? s_st[ch].cfg : 0; }
uint32_t chip_bits(int ch) { return (ch >= 0 && ch < kCh) ? s_st[ch].chip : 0; }
bool chip_ok(int ch) { return (ch >= 0 && ch < kCh) ? s_st[ch].chip_ok : false; }
bool pending(int ch) { return (ch >= 0 && ch < kCh) ? s_st[ch].pending : false; }
uint32_t violations(int ch) { return (ch >= 0 && ch < kCh) ? s_st[ch].viol : 0; }
const char* last_error(int ch) {
  static const char* kEmpty = "";
  return (ch >= 0 && ch < kCh) ? s_st[ch].err : kEmpty;
}

bool neg_allowed(int ch, uint8_t neg) {
  if (ch < 0 || ch >= kCh) return true;
  if (neg == 0 || neg == 0xFF) return true;
  return neg_ok_for(s_st[ch].cfg, neg);
}

void debug_force_124(int ch, uint8_t v) {
  if (ch < 0 || ch >= kCh) return;
  if (!meas::bus_lock(1500)) return;
  if (meas::sw_session_begin(ch)) {
    if (bank1_present()) {
      meas::sw_bank1_write(0x24, v);
      // 连"PPS 自动配置"一起打开：这才是芯片掉电复位后的真实样子
      uint8_t r125 = 0;
      if (meas::sw_bank1_read(0x25, &r125)) meas::sw_bank1_write(0x25, (uint8_t)(r125 | 0x40));
    }
    meas::sw_session_end();
  }
  meas::bus_unlock();
  s_st[ch].chip_ok = false;
  printf("proto: CH%d DEBUG force Reg0x124=0x%02X + 0x125.bit6=1 (cfg untouched)\n", ch + 1, v);
}

// 台架自检（串口 "lc"）：把芯片的 0x14/0x113 强写成默认值，期望值（NVS 意图）保持不动。
// 用途 = 模拟"整机断电，SW3538 回到出厂默认"，看 begin()/poll() 能否按意图把线补压回去。
void debug_force_lc_defaults(int ch) {
  if (ch < 0 || ch >= kCh) return;
  if (!meas::bus_lock(1500)) return;
  if (meas::sw_session_begin(ch)) {
    low_write(0x14, 0xF0);
    meas::sw_bank1_write(0x13, 0xFF);
    meas::sw_session_end();
  }
  meas::bus_unlock();
  s_st[ch].chip_ok = false;
  printf("proto: CH%d DEBUG force Reg0x14=0xF0 Reg0x113=0xFF (cfg untouched)\n", ch + 1);
}

void dump() {
  const meas::Snapshot s = meas::snapshot();
  for (int ch = 0; ch < kCh; ++ch) {
    const State& st = s_st[ch];
    char off[256];
    off[0] = 0;
    size_t n = 0;
    for (int i = 0; i < kSwCount; ++i) {
      if ((st.cfg >> i) & 1u) continue;
      const int w = snprintf(off + n, sizeof(off) - n, "%s%s", n ? " " : "", kSw[i].name);
      if (w > 0 && n + (size_t)w < sizeof(off)) n += (size_t)w;
    }
    char chipf[12];
    if (st.chip_ok) snprintf(chipf, sizeof(chipf), "0x%08X", (unsigned)st.chip);
    else strlcpy(chipf, "n/a", sizeof(chipf));
    printf("proto: CH%d cfg=0x%08X chip=%s neg=%u off=[%s]%s%s\n", ch + 1,
           (unsigned)st.cfg, chipf, (unsigned)s.proto[ch], off,
           st.pending ? " PENDING" : "", st.err[0] ? st.err : "");
    if (st.viol) printf("   violation(已关仍报出)=%u 次\n", (unsigned)st.viol);
  }
  // 线补原始寄存器实测行（V91）：网页上那几个勾到底落没落到芯片，只看这两个字节
  if (meas::bus_lock(1500)) {
    for (int ch = 0; ch < kCh; ++ch) {
      if (!meas::sw_session_begin(ch)) {
        printf("  lc: CH%d offline\n", ch + 1);
        continue;
      }
      uint8_t r14 = 0, r113 = 0;
      const bool a = low_read(0x14, &r14);
      const bool b = meas::sw_bank1_read(0x13, &r113);
      meas::sw_session_end();
      printf("  lc: CH%d Reg0x14=%02X Reg0x113=%02X | 线补(0x14.b0&0x113.b6)=%s 快充下线补=%s "
             "斜率=%s%s\n",
             ch + 1, a ? r14 : 0xFF, b ? r113 : 0xFF,
             (!(r14 & 1u) && (r113 & 0x40u)) ? "开" : "关", (r113 & 0x10u) ? "开" : "关",
             (r113 & 0x20u) ? "65mV/A" : "100mV/A", (a && b) ? "" : " 读失败");
    }
    meas::bus_unlock();
  }
}

}  // namespace proto
