// ============================================================================
//  main.cpp — ChargeProMax 时间页（LVGL 9 + esp_lvgl_port）
//
//  规格：esp32-time-page-ui-spec.md（横屏 960×376、浅色主题 A、北京时间）
//  结构：panel_lcd（ST7701SN RGB）→ esp_lvgl_port → LVGL → time_page
//  配套：Web 后台（热点 CPM-xxxxxx -> 192.168.4.1：对时/WiFi/留言/纪念日/背光）
//  按键：KEY_B=背光 100/70/40/15%；KEY_A/KEY_UP 备用
// ============================================================================
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_flash.h"
#include "esp_partition.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "app_time.h"
#include "big_clock.h"
#include "board_pins.h"
#include "cards.h"
#include "fan.h"
#include "lvgl_glue.h"
#include "meas.h"
#include "page3.h"
#include "page_order.h"
#include "page4.h"
#include "page2.h"
#include "panel_lcd.h"
#include "photo_page.h"
#include "proto.h"
#include "storage.h"
#include "time_page.h"
#include "web_admin.h"
#include "weather.h"

// 版本号不再是 Vxx 序号，直接用编译日期（见 fw_version.h）：2026.11.11
#include "fw_version.h"

static uint32_t millis_() { return (uint32_t)(esp_timer_get_time() / 1000); }

static const uint8_t kBlSteps[4] = {255, 178, 102, 38};
static uint32_t g_last_key_ms = 0;

static bool key_pressed(int pin, int& last) {
  const bool now = (gpio_get_level((gpio_num_t)pin) == 0);
  const bool edge = now && !last;
  last = now ? 1 : 0;
  return edge && (millis_() - g_last_key_ms > 200);
}

// ---------------------------------------------------------------------------
// 串口调试：仅支持 "pg" 切页，由主循环统一执行。
// ---------------------------------------------------------------------------
#include "soc/uart_reg.h"

static void page_toggle(int dir);
static volatile int s_pg_req = 0;  // 串口任务置位、主循环处理的切页请求
static volatile int s_rs_req = 0;  // 串口 "rs"：请求重新同步 RGB DMA
static volatile int s_ri_req = 0;  // 串口 "ri"：重发面板初始化表
static volatile int s_mk_req = 0;  // 串口 "mk"：画 FB 定位标记
static volatile int s_yu_req = 0;  // 串口 "yu"：画面上移 1px（补偿整体下偏）
static volatile int s_yd_req = 0;  // 串口 "yd"：画面下移 1px
static volatile int s_pm_req = 0;  // 串口 "pm"：打印四路协议掩码（标定 bit↔协议用）
static volatile int s_pd_req = 0;  // 串口 "pd"：把路1 的 Reg0x124 强改成全开，验证漂移补发
static volatile int s_lc_req = 0;  // 串口 "lc"：把路1 的线补寄存器强改回默认，验证断电重启后能否压回去
static volatile int s_fx_req = 0;  // 串口 "fx"：/data 写读自检，验证 8MB 之外的 flash 真能用
static volatile int s_fh_req = 0;  // 串口 "fh"：列出 /data 每个文件的大小 + FNV-1a 64，和上传前对数

// V98 起 /data 是 0x810000 那块 7.7MB 的 FAT 分区。这个自检仍然有意义：写 64KB 再逐块比对，
// 证明 8MB 之外的地址范围真能读写（网页上传走的就是同一条 fopen 路径）。
static void flash_tail_selftest(void) {
  const int kChunk = 256, kChunks = 256;  // 64KB
  uint8_t buf[kChunk], rb[kChunk];
  for (int i = 0; i < kChunk; ++i) buf[i] = (uint8_t)(i * 31 + 7);
  FILE* f = fopen("/data/fx.bin", "wb");
  if (!f) {
    printf("fx: 打不开 /data（storage::mount 没成功？）\n");
    return;
  }
  for (int k = 0; k < kChunks; ++k) fwrite(buf, 1, kChunk, f);
  fclose(f);
  int bad = 0, got = 0;
  f = fopen("/data/fx.bin", "rb");
  if (!f) {
    printf("fx: 回读打不开\n");
    remove("/data/fx.bin");
    return;
  }
  for (int k = 0; k < kChunks; ++k) {
    const size_t n = fread(rb, 1, kChunk, f);
    if (n != (size_t)kChunk) break;
    got += (int)n;
    if (memcmp(rb, buf, kChunk) != 0) ++bad;
  }
  fclose(f);
  remove("/data/fx.bin");
  printf("fx: 64KB 写 %d 块 / 读回 %d 字节 / 坏块 %d -> %s\n", kChunks, got, bad,
         (bad == 0 && got == kChunks * kChunk) ? "OK" : "FAIL");
}

static void cmd_task(void*) {
  char cmd[8];
  int len = 0;
  while (true) {
    while (REG_GET_FIELD(UART_STATUS_REG(0), UART_RXFIFO_CNT) > 0) {
      const char c = (char)(REG_READ(UART_FIFO_REG(0)) & 0xFF);
      if (c == '\n') {  // 行尾统一处理，兼容 CRLF（\r 直接忽略）
        if (len >= 2) {
          const char* tail = cmd + len - 2;
          if (memcmp(tail, "pg", 2) == 0) s_pg_req = 1;
          else if (memcmp(tail, "rs", 2) == 0) s_rs_req = 1;
          else if (memcmp(tail, "ri", 2) == 0) s_ri_req = 1;
          else if (memcmp(tail, "yu", 2) == 0) s_yu_req = 1;
          else if (memcmp(tail, "yd", 2) == 0) s_yd_req = 1;
          else if (memcmp(tail, "mk", 2) == 0) s_mk_req = 1;
          else if (memcmp(tail, "pm", 2) == 0) s_pm_req = 1;
          else if (memcmp(tail, "pd", 2) == 0) s_pd_req = 1;
          else if (memcmp(tail, "lc", 2) == 0) s_lc_req = 1;
          else if (memcmp(tail, "fx", 2) == 0) s_fx_req = 1;
          else if (memcmp(tail, "fh", 2) == 0) s_fh_req = 1;
        }
        len = 0;
      } else if (c != '\r') {
        if (len < (int)sizeof(cmd)) cmd[len++] = c;
        else len = 0;  // 超长噪声，丢弃
      }
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}
// 切页（按键与串口 pg 命令共用）：按 web/NVS 配置的顺序轮换。
// s_order[] 存"第 1..4 位分别是哪个逻辑页"（见 page_order.h）。
// 默认：时间、天气、四路、八口。
static uint8_t s_order[PG_COUNT] = {PG_TIME, PG_WEATHER, PG_ROUTE, PG_PORTS, PG_BIGCLOCK,
                                    PG_PHOTO};
static int s_page = 0;  // 当前是顺序里的第几位（0..PG_COUNT-1）
static lv_obj_t* s_scr1 = nullptr;
// V77：切页后 350ms 内暂停数据 tick，避免小脏区 flush 插进整屏 wipe 里造成卡顿
static volatile uint32_t s_page_busy_until = 0;

static lv_obj_t* screen_of(uint8_t id) {
  switch (id) {
    case PG_PORTS: return page2::screen();
    case PG_ROUTE: return page3::screen();
    case PG_WEATHER: return page4::screen();
    case PG_BIGCLOCK: return big_clock::screen();
    case PG_PHOTO: return photo_page::screen();
    default: return s_scr1;
  }
}

static void dot_of(uint8_t id, int pos) {
  if (id == PG_PORTS) page2::set_dot_active(pos);
  else if (id == PG_ROUTE) page3::set_dot_active(pos);
  else if (id == PG_WEATHER) page4::set_dot_active(pos);
}

// load=true: 运行中切页；false: 开机首次加载
static void show_page(int pos, bool load) {
  pos = ((pos % PG_COUNT) + PG_COUNT) % PG_COUNT;
  s_page = pos;
  const uint8_t id = s_order[pos];
  lvgl_port_lock(0);
  page2::set_visible(id == PG_PORTS);
  lv_obj_t* scr = screen_of(id);
  // 同一屏不要重复 load：开机第一页若就是时间页，直接跳过，避免 WiFi 起来后
  // 又整屏重画一次（V53 的回归：这次重画把切页位移放大了）。
  if (scr != lv_screen_active()) {
    if (load) lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_NONE, 0, 0, false);
    else lv_screen_load(scr);
  }
  // 不在 load 后立刻 tick：1Hz 的 timer 会在 ≤1s 内刷新。
  // V52 的 tick 在 load 前（实际 return），V53 挪到 load 后等于整屏刷新期间
  // 又叠一次脏区刷新，能明显加大 DMA 相位错位概率。
  dot_of(id, pos);
  s_page_busy_until = millis_() + 350;  // V77：整屏 wipe 期间不让数据 tick 插队
  lvgl_port_unlock();
  if (id == PG_PHOTO) photo_page::on_show();  // 只置脏标记，真正的读盘在数据节拍里
  printf("[page] -> P%d %s\n", pos + 1,
         id == PG_TIME ? "TIME" : id == PG_WEATHER ? "WEATHER"
                        : id == PG_ROUTE ? "ROUTE"
                        : id == PG_BIGCLOCK ? "BIGCLOCK"
                        : id == PG_PHOTO ? "PHOTO" : "PORTS");
  // V71：不再自动 esp_lcd_rgb_panel_restart()。该重启在 VSYNC 边界复位
  // GDMA/FIFO，若中断稍晚（渲染/PSRAM 忙）会把已扫过的像素重发一次，
  // 反而制造整幅上下偏移；bounce buffer 已从根上避免失步，无需再补刀。
}

static uint8_t current_page_id() {
  lv_obj_t* a = lv_screen_active();
  if (a == page2::screen()) return PG_PORTS;
  if (a == page3::screen()) return PG_ROUTE;
  if (a == page4::screen()) return PG_WEATHER;
  if (a == big_clock::screen()) return PG_BIGCLOCK;
  if (a == photo_page::screen()) return PG_PHOTO;
  return PG_TIME;
}

static void page_toggle(int dir) {
  web_admin::page_order(s_order);  // 每次切页取一次 web 最新顺序
  // 按"当前显示的页"在新顺序里的位置算下一页，避免网页改顺序后跳错
  const uint8_t cur = current_page_id();
  int pos = 0;
  for (int i = 0; i < PG_COUNT; ++i) {
    if (s_order[i] == cur) { pos = i; break; }
  }
  show_page(pos + dir, true);
}

LV_FONT_DECLARE(font_big_52)
LV_FONT_DECLARE(font_msg_30)

// ---- 启动页：纯粉底 + 状态文字（不占带宽，偏移发生时也只看到一块粉）----
static lv_obj_t* s_splash = nullptr;
static lv_obj_t* s_splash_lbl = nullptr;
static uint32_t s_splash_ms = 0;
static int s_splash_stage = 0;

static void splash_set(const char* txt) {
  if (!s_splash_lbl) return;
  lvgl_port_lock(0);
  lv_label_set_text(s_splash_lbl, txt);
  lvgl_port_unlock();
  printf("[boot] %s\n", txt);
}

static void splash_create() {
  s_splash = lv_obj_create(nullptr);
  lv_obj_remove_style_all(s_splash);
  lv_obj_set_style_bg_color(s_splash, lv_color_hex(0xFFE7EE), 0);
  lv_obj_set_style_bg_opa(s_splash, LV_OPA_COVER, 0);
  lv_obj_clear_flag(s_splash, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t* title = lv_label_create(s_splash);
  // font_big_52 只有数字/冒号，没有拉丁字母，会把 ChargeProMax 画成一排方框；
  // 用 font_msg_30（含 0x20-0x7E + 中文）做标题。
  lv_obj_set_style_text_font(title, &font_msg_30, 0);
  lv_obj_set_style_text_color(title, lv_color_hex(0x4A2C38), 0);
  lv_label_set_text(title, "ChargeProMax");
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 72);

  lv_obj_t* line = lv_obj_create(s_splash);
  lv_obj_remove_style_all(line);
  lv_obj_set_size(line, 120, 4);
  lv_obj_set_style_radius(line, 2, 0);
  lv_obj_set_style_bg_color(line, lv_color_hex(0xFF5D98), 0);
  lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
  lv_obj_align(line, LV_ALIGN_TOP_MID, 0, 158);

  s_splash_lbl = lv_label_create(s_splash);
  lv_obj_set_style_text_font(s_splash_lbl, &font_msg_30, 0);
  lv_obj_set_style_text_color(s_splash_lbl, lv_color_hex(0x7B5A68), 0);
  lv_label_set_text(s_splash_lbl, "正在初始化系统...");
  lv_obj_set_width(s_splash_lbl, 800);
  lv_obj_set_style_text_align(s_splash_lbl, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(s_splash_lbl, LV_ALIGN_TOP_MID, 0, 190);

  lv_screen_load(s_splash);
  s_splash_ms = millis_();
  s_splash_stage = 0;
  printf("[boot] splash shown\n");
}

static void splash_poll(uint32_t now) {
  if (!s_splash) return;
  const uint32_t age = now - s_splash_ms;
  const bool wifi = (strcmp(web_admin::wifi_state(), "CONNECTED") == 0);
  if (s_splash_stage < 1 && wifi) {
    s_splash_stage = 1;
    splash_set("正在同步天气...");
  }
  const weather::Snapshot w = weather::snapshot();
  if (s_splash_stage < 2 && (w.has_data || w.ok)) {
    s_splash_stage = 2;
    splash_set("即将完成...");
  }
  const bool min_ok = age >= 2500;
  const bool wifi_ok = wifi || age >= 9000;
  const bool data_ok = (w.has_data || w.ok) || age >= 12000;
  if (!(min_ok && wifi_ok && data_ok)) return;

  printf("[boot] splash -> main\n");
  // V72：连开机这一次 panel_restart() 也去掉。实测顶边 1~2px 撕裂缝在开机后
  // 常驻、切页不消失，符合"重启在 VSYNC 边界把 DMA/FIFO 相位挪了 1~2 行"：
  // 画面内容每帧都对，但扫描起点错位，顶边就出现循环接缝。
  // bounce 已经把欠载失步从根上压住，不再需要这次重启。
  web_admin::page_order(s_order);
  s_page = 0;
  show_page(0, false);
  lvgl_port_lock(0);
  if (s_splash) {
    lv_obj_del(s_splash);
    s_splash = nullptr;
    s_splash_lbl = nullptr;
  }
  lvgl_port_unlock();
  s_splash_stage = 3;
  printf("[boot] main UI\n");
}

// V77：数据刷新定时器 + 网页改间隔后的回调
static lv_timer_t* s_data_timer = nullptr;

static void data_tick(lv_timer_t*) {
  if (millis_() < s_page_busy_until) return;  // 切页 wipe 期间不插队
  big_clock::check_style();  // V94：网页换了大屏样式就在这里重建（LVGL 上下文）
  page2::tick();
  page3::tick();
  page4::tick();
  big_clock::tick();
  photo_page::tick();
}

static void on_refresh_ms(int ms) {
  meas::set_period_ms(ms);
  lvgl_port_lock(0);
  if (s_data_timer) lv_timer_set_period(s_data_timer, (uint32_t)ms);
  lvgl_port_unlock();
  printf("ui: refresh -> %d ms\n", ms);
}

extern "C" void app_main(void) {
  printf("\n================================================================\n");
  printf("  ChargeProMax 桌面终端 · 固件 %s（%s 编译）\n", fw::date(), fw::hhmm());
  printf("================================================================\n");

  // 分区自检：芯片认到的 flash 容量 + 每条分区实际偏移。改分区表只信编译产物不够，
  // 得看运行时 esp_partition 读到的这一份（表烧在 0x8000，和 app 是两次写）。
  {
    uint32_t fsize = 0;
    if (esp_flash_get_size(NULL, &fsize) != ESP_OK) fsize = 0;
    printf("  FLASH   : %u MB\n", (unsigned)(fsize / (1024u * 1024u)));
    uint32_t tail = 0;
    esp_partition_iterator_t it =
        esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, NULL);
    for (; it != NULL; it = esp_partition_next(it)) {
      const esp_partition_t* p = esp_partition_get(it);
      if (p->address + p->size > tail) tail = p->address + p->size;
      printf("  part %-8s type=%d off=0x%06x size=0x%06x (%uK)\n", p->label, (int)p->type,
             (unsigned)p->address, (unsigned)p->size, (unsigned)(p->size / 1024u));
    }
    esp_partition_iterator_release(it);
    printf("  part tail = 0x%06x\n", (unsigned)tail);
  }

  const int key_pins[3] = {board::PIN_KEY_A, board::PIN_KEY_UP, board::PIN_KEY_B};
  for (int p : key_pins) {
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << p;
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_ENABLE;
    io.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&io);
  }

  bl_init();
  if (!panel_begin()) {
    printf("FATAL: panel init failed, halted\n");
    while (true) vTaskDelay(pdMS_TO_TICKS(1000));
  }

  // 诊断底色：深蓝铺满（直写验证过的路径）。LVGL 刷过=正常 UI，残留深蓝=没刷到。
  {
    uint16_t* fb = (uint16_t*)panel_fb_ptr();
    for (size_t i = 0; i < (size_t)960 * 376; ++i) fb[i] = 0x0010;
    panel_fb_sync_all();
    printf("diag: fb prefilled blue\n");
  }

  // /data（FAT 分区）在 LVGL 起来之前挂：第一次开机/换表后这里会格式化，
  // flash 写操作会关 cache，趁还没有渲染任务的时候做完，屏幕不会被它拖一下。
  storage::mount();

  // ---- LVGL：任务/tick 用 esp_lvgl_port，显示用自写 flush。任务钉到 CPU1：
  //      CPU0 跑 WiFi/主循环，减少渲染期对 PSRAM/DMA 中断的挤占
  lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
  lvgl_cfg.task_stack = 32768;   // 默认 7KB 在页 3 首次渲染（68px 字库光栅化）时栈溢出
  lvgl_cfg.task_affinity = 1;
  lvgl_cfg.task_priority = 3;
  ESP_ERROR_CHECK(lvgl_port_init(&lvgl_cfg));
  lvgl_glue::create_display();
  // V94：NVS/时间必须在各页 begin() 之前就位 —— 大屏时间页要按存过的样式建屏，
  // 晚读就得先建一屏样式1 再拆掉重建（开机日志会多一屏无用功，若这页正好是 P1 还会闪一下）。
  // nvs_init() 自带 s_nvs_ready 幂等保护，web_admin::begin() 里再调一次是空操作。
  web_admin::nvs_init();
  lvgl_port_lock(0);
  time_page::begin();  // 页1：时间页（必须先建在默认屏上）
  s_scr1 = lv_screen_active();
  splash_create();     // 启动页：纯粉底 + 状态文字，先盖住主 UI
  page2::begin();      // 页2：八口监测页（暂不可见）
  page3::begin();      // 页3：四路监测页（暂不可见）
  page4::begin();      // 页4：时间 + 天气（暂不可见）
  big_clock::begin();  // 页5：大屏时间（V84，暂不可见）
  photo_page::begin(); // 页6：照片（2026.11.11，暂不可见）
  lvgl_port_unlock();
  printf("lvgl: ready (port task + manual flush)\n");

  // ---- 测量层（I2C：INA226/TMP112/4×SW3538）
  meas::begin();

  // ---- 数据
  // 顺序很重要：NVS/时间先就位 → 恢复协议开关和卡片配置 → 再开 WiFi+httpd。
  // 反过来会让网页在"配置还没恢复"时就被访问到（V81 验收实测到这个窗口）。
  // V94 起 nvs_init() 已经提到建屏之前（大屏样式要一次建对），这里只留幂等的第二次调用。
  web_admin::nvs_init();
  proto::begin();      // 四路协议开关基线 + 恢复 NVS 意图
  cards::begin();      // 第 1 页两张卡片的自定义配置
  fan::begin();        // 风扇 PWM（GPIO15）；配置已在 nvs_init 里恢复
  web_admin::begin();  // 热点 + Web 后台 + NTP
  weather::begin();    // 天气拉取任务（NVS 配置就绪后启动）

  // 网页把照片传完了 → 让照片页下一拍重读 /data/photo.rgb565
  storage::set_upload_hook([](const char* n) {
    if (strcmp(n, "photo.rgb565") == 0) photo_page::invalidate();
  });

  // 初始背光：NVS 保存值（取最近档位）
  int bl_step = 0;
  {
    int blp = web_admin::saved_bl_pct();
    if (blp < 0) blp = 100;
    int bestd = 999;
    for (int i = 0; i < 4; ++i) {
      int d = (int)kBlSteps[i] * 100 / 255 - blp;
      if (d < 0) d = -d;
      if (d < bestd) { bestd = d; bl_step = i; }
    }
  }
  bl_set(kBlSteps[bl_step]);
  xTaskCreate(cmd_task, "cmd", 3072, nullptr, 4, nullptr);
  // V77：单一定时器按网页设置的间隔刷三页（只刷当前可见页，tick 内已有判断）。
  // tick 内部已做 lv_screen_active() 过滤，10Hz 也只更新当前页。
  lvgl_port_lock(0);
  s_data_timer = lv_timer_create(data_tick, web_admin::refresh_ms(), nullptr);
  lvgl_port_unlock();
  meas::set_period_ms(web_admin::refresh_ms());
  web_admin::set_refresh_cb(on_refresh_ms);
  printf("ui: data refresh = %d ms\n", web_admin::refresh_ms());

  // 读取 NVS/web 的页面顺序；主页面等启动页结束再加载
  web_admin::page_order(s_order);
  s_page = 0;
  printf("page order: %u %u %u %u\n",
         (unsigned)s_order[0], (unsigned)s_order[1],
         (unsigned)s_order[2], (unsigned)s_order[3]);
  printf("splash ready\n");

  int lastA = 0, lastUp = 0, lastB = 0;
  uint32_t last_dbg = 0;
  uint32_t last_proto = 0;
  while (true) {
    const uint32_t now = millis_();
    splash_poll(now);
    if (now - last_dbg >= 3000) {
      last_dbg = now;
      lvgl_glue::dbg_report();
    }
    if (now - last_proto >= 3000) {  // V81：每 3s 复核一路（4 路 12s 一轮），
      last_proto = now;              // 芯片掉电复位/被冲掉时自动把开关压回去
      proto::poll();
    }
    fan::update(now);  // V83：内部 2s 闸门（原厂节奏），按板温算占空比
    // 网页只写意图 + NVS，I2C 下发一律在这里做：httpd 只有一个工作线程，
    // 让它在总线不稳时等十几秒 = 整个后台无响应（台架实测复现过两次）。
    if (proto::urgent()) {
      proto::clear_urgent();
      proto::flush_pending();
    }
    // 切页：KEY_UP(GPIO5)=上翻，KEY_B(GPIO6)=下翻，KEY_A(GPIO0) 待定
    // 启动页期间不切页，避免在粉屏后面加载主页面
    if (!s_splash && key_pressed(board::PIN_KEY_UP, lastUp)) {
      g_last_key_ms = now;
      page_toggle(-1);  // 上翻
    }
    if (!s_splash && key_pressed(board::PIN_KEY_B, lastB)) {
      g_last_key_ms = now;
      page_toggle(1);  // 下翻
    }
    if (!s_splash && s_pg_req) {  // 串口 pg 请求
      s_pg_req = 0;
      page_toggle(1);
    }
    if (s_rs_req) {  // 串口 rs：面板失步/绕圈时手动重同步
      s_rs_req = 0;
      printf("[panel] manual resync (rs)\n");
      panel_restart();
    }
    if (s_ri_req) {  // 串口 ri：重发面板初始化表（排除 source driver 失步）
      s_ri_req = 0;
      printf("[panel] manual reinit (ri)\n");
      panel_reinit();
    }
    if (s_mk_req) { s_mk_req = 0; panel_mark(); }
    if (s_pm_req) { s_pm_req = 0; proto::dump(); }
    if (s_pd_req) { s_pd_req = 0; proto::debug_force_124(0, 0xFF); }
    if (s_lc_req) { s_lc_req = 0; proto::debug_force_lc_defaults(0); }
    if (s_fx_req) { s_fx_req = 0; flash_tail_selftest(); }
    if (s_fh_req) { s_fh_req = 0; storage::check(); }
    if (s_yu_req || s_yd_req) {
      const int d = s_yu_req ? +1 : -1;
      s_yu_req = 0;
      s_yd_req = 0;
      lvgl_glue::adjust_y(d);
      // y 偏移变了必须整屏重画，否则只有下一次脏区按新偏移写，屏幕会出现 1px 接缝
      lvgl_port_lock(0);
      lv_obj_invalidate(lv_screen_active());
      lvgl_port_unlock();
    }
    if (key_pressed(board::PIN_KEY_A, lastA)) {
      g_last_key_ms = now;
      printf("[key] KEY_A (TBD)\n");
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}