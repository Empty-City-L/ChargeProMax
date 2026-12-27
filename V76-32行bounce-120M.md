# V76 · 32 行 bounce + LVGL 内存池 PSRAM（同款参数落地）

> **后续：V77 已做切页提速（整屏绘制缓冲）、网页刷新间隔、删底部导航、补天气字库，见 [V77-切页刷新UI-120M.md](V77-切页刷新UI-120M.md)。**

> 固件：`CPM-DESKUI-20261102-V76-120M`
> 构建：2026-11-02，ESP-IDF v6.1，app 4,460,720 B，分区余量 33%
> 状态：32 行 bounce 已生效，内部 RAM 53~58K，WiFi/天气/切页正常（横撕保持修复）
> 烧录：只刷 0x10000

---

## 1. 目标

同款设备参数：

```c
.bounce_buffer_size_px = SCR_W * 32;   // 32 行 = 48KB 内部 RAM
.dma_burst_size = 64;
```

V74 已用 64 字节突发 + 8 行 bounce 修好顶边横撕；本版把 bounce 加到 32 行，
尽量对齐同款设备的抗欠载余量（32 行 = 1.25ms 补货窗口，EOF 30 次/帧）。

---

## 2. 两步走：V75 试错 → V76 定案

### V75：只把 32 行 + 绘制缓冲挪 PSRAM（失败）

- `kBounceRows = 32`（48KB）
- LVGL 12 行绘制缓冲（23KB）改 PSRAM
- 结果：`panel int free=126K`，LVGL 后 93K，但 WiFi/TLS 一上来 **`heap_int` 掉到 13K**，
  低于 32K 保留池，WiFi/TLS 随时可能 OOM。**不可用。**

### V76：再把 LVGL 128KB 静态内存池改成 libc malloc（成功）

关键：LVGL 的 128KB 池原本是 `.bss` 静态数组，和 WiFi 抢内部 RAM。
改成 `CONFIG_LV_USE_CLIB_MALLOC=y` 后：

- 128KB 静态池不再占 `.bss`，内部 RAM 直接多出 128KB；
- LVGL 对象用 `malloc`，>16KB 的块落 PSRAM（`SPIRAM_MALLOC_ALWAYSINTERNAL=16KB`），
  小块仍在内部；
- 绘制缓冲继续放 PSRAM（V75 的改动保留）。

V76 启动实测：

```
panel: rgb panel created (single fb, bounce 12032 px = 32 rows, int free=254K)
lvgl: manual display 960x376, partial 1x23040B PSRAM (b1=0x3c42958c, 12 lines, int free=215K)
[flush] ... heap int=51~59K
```

对比 V75 的 13K，内部 RAM 恢复到健康区间；32 行 bounce 得以保留。

---

## 3. 最终配置

| 项 | 值 | 位置 |
|---|---|---|
| bounce | **32 行**（12032 px，48KB） | `panel_lcd.cpp:69,266` |
| DMA 突发 | **64 字节** | `panel_lcd.cpp:229` |
| LVGL 绘制缓冲 | 12 行，**PSRAM** | `lvgl_glue.cpp:103-115` |
| LVGL 内存池 | **libc malloc**（128KB 静态池取消） | `sdkconfig` / `sdkconfig.defaults` |
| HBP/VBP | 20/2/20 原厂 | `panel_lcd.cpp:57-58` |
| 开机 restart | 无 | `main.cpp:223` |
| PSRAM / CPU | 120MHz / 240MHz | `sdkconfig.defaults` |

---

## 4. 实测（COM26）

- 冷启动：`Speed: 120MHz`、8MB、memtest OK、240MHz；`bounce 12032 px = 32 rows`；
  `vsync locked`；`heap_int` 51~59K；PSRAM heap ~3.1MB。
- 4 分钟 soak：切页 ×16（P1→P4 全走）、WiFi 扫描 ×12、`/api/status`/`/api/weather`
  轮询全部 200；**无 `LCD underrun`、无 `panel: restart requested`、无 panic/WDT/assert**。
- 运行 5 分钟后 `heap_int=58.4K`、PSRAM heap 3.26MB，WiFi RSSI -36。
- 顶边横撕：V74 已修复，V76 保持（同款 64B 突发 + 32 行 bounce）。
- 代价：LVGL 对象/绘制缓冲在 PSRAM，**切页比 V74 慢一些**（用户已接受）。

固件归档：
`dist/screen_test_20261024/app_4pages_v76_bb32_clib_120m_0x10000.bin`
SHA-256：`F5404EBA95979515F87832ED1CDBE88C84CCCDBBD439F61C7FAA08E1F291688E`

---

## 5. 回退与调优

- **切页太慢** → 把 LVGL 绘制缓冲从 PSRAM 改回内部（`lvgl_glue.cpp` 的
  `MALLOC_CAP_SPIRAM` 换 `MALLOC_CAP_INTERNAL`）：内部 RAM 51K - 23K ≈ 28K，
  偏紧但可用；或 bounce 降到 24 行（36KB）换 12KB 内部。
- **WiFi 不稳/内存告警** → bounce 降到 16 行（24KB），或
  `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` 从 16384 降到 4096（更多 LVGL 小块进 PSRAM）。
- **横撕复发** → 确认 `dma_burst_size=64` 未被改回 0；bounce 保持 ≥8 行。
- **回 V74（8 行 bounce，切页最快）**：
  `dist/screen_test_20261024/app_4pages_v74_burst64_bb8_0x10000.bin`
- **回 V70 稳定基线**：
  `dist/screen_test_20261024/app_4pages_v70_web_power_0x10000.bin`

> 120M 温度风险不变：本板 flash=Boya 无温感自适应；若长时间高温出现随机重启，
> 回 80M 并保留 64B 突发/32 行 bounce 参数（需要另编 80M 版）。
