# ChargeProMax_New — 新建固件工程

> 当前固件（板上）：`2026.11.18 · 14:19` — 版本号取编译日期（见 `idf/main/fw_version.h`），网页标题旁也显示。七页桌面 UI：时间 / 天气 / 四路 / 八口 / 大屏时间 / 照片 / **自定义**（V1.4 新增：网页自选组件与背景，见 `V1.4-自定义页面-120M.md`）；V98 起分区为 app0 8MB + 可写 FAT `/data` 7.7MB，网页「设置→显示→图片与文件」可直接上传文件（≤8MB）。
> ⚠ 台架机串口 2026-11-04 起是 **COM18**（原来是 COM26，换口后 CH340 重新枚举）
> 逐版本说明见根目录 `V7x-*.md` / `V80-协议开关-120M.md`（映射已作废，见文首标注）/ `V81-PPS与卡片-120M.md` / `V82-测量校准-120M.md` / `V83-风扇驱动-120M.md` / `V84-大屏时间页-120M.md` / `V85-大屏页排版返修-120M.md` / `V86-冒号墨迹居中-120M.md` / `V87-大字时间下移-120M.md` / `V88-冒号纵向居中-120M.md` / `V89-冒号缩小与网页修正-120M.md` / `V90-协议页PPS行清理-120M.md` / `V91-线补开关-120M.md` / `V92-大屏页去签名并下移-120M.md` / `V93-时间居中日期贴底-120M.md` / `V94-大屏时间第二样式-120M.md` / `V95-样式2留言贴底与左收-120M.md` / `V96-样式2日期行加大-120M.md` / `V97-flash铺满16MB-120M.md` / `V98-网页上传与文案精简-120M.md`；历史版本（点屏测试 v1~v13）留在下面的记录里
> 构建/烧写（实测可用）：
> `powershell -NoProfile -Command '$env:MSYSTEM=""; . C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1; cd <本目录>\idf; idf.py build'`
> 然后 `python -m esptool --chip esp32s3 -p COM18 -b 921600 --before default-reset --after hard-reset write-flash 0x10000 build\cpm_scrtest.bin`
> （**只刷 0x10000**；`idf/build` 若报"configured for project …V1.2"就 `idf.py fullclean` 一次）
> ⚠ V97 起换了分区表，**改表必须和 app 一起刷**：`write-flash 0x8000 build\partition_table\partition-table.bin 0x10000 build\cpm_scrtest.bin`。
> 台架机 `0x8000` 现在是 V98 那张：app0=8MB@0x10000、storage=**FAT 7.7MB@0x810000**（网页上传的图片存这里，`/data`）、coredump 128KB@0xFE0000，表尾 0x1000000；`0x0` 仍是原厂引导
> （实读镜像头 `0x4F` = DIO/80MHz/**16MB**，所以扩容量从来不需要动它）。出厂机器那张表是 `factory,app,0x10000,1MB`，
> 装不下我们 5.93MB 的镜像，二级引导会立刻复位 → 屏幕全黑、无限重启。给别的同款机器刷要用 `dist/friend_kit_20261105_v98/`
> （`0x8000 分区表 + 0x10000 app`，引导被毁时才加 `0x0`），细节见 `dist/friend_kit_20261105_v98/刷机说明.md`
> PlatformIO 版最新为 `CPM-SCRTEST-20261024-v7`（备用工具链，功能同源）
> 桌面备份：`ChargeProMax_New_38Hz_20261024`（2026-10-24，不含编译产物）

## v13：实时时钟 + Web 后台

- **P9 CLOCK 画面**：72px 大号数字（Consolas Bold 渲染点阵）、冒号秒级呼吸、
  中文星期（微软雅黑点阵）、NTP/手动校时状态行。秒级局部刷新——只重画变化的
  数字格+冒号（安全窗内写、写完回写），日期/状态行内容变化才刷
- **Web 后台**：热点 `CPM-XXXXXX`（开放，取 MAC 后三字节），手机连上后访问
  `http://192.168.4.1` —— 深色卡片式单页（内嵌 flash，无外部资源）：
  实时状态 / Wi-Fi 联网对时（阿里云+pool.ntp.org SNTP）/ 时区 / **无路由器时
  一键用手机时间校时** / 背光调节；全部配置存 NVS 断电保持
- 模块：`app_time`（时间源/时区）、`web_admin`（APSTA+httpd+SNTP+NVS）、
  `main.cpp`（CLOCK 画面）、`tools/gen_clock_font.py`（字体生成）
- IDF v6.1 API 注意：SNTP 是 `esp_sntp_config_t`+`esp_netif_sntp_init`（组件
  `esp_netif`，无独立 esp_netif_sntp 组件）；显式 PRIV_REQUIRES 后 gpio/ledc/
  esp_timer/esp_mm/esp_lcd 都要列上；`esp_netif_create_default_wifi_*` 返回指针
  不能套 ESP_ERROR_CHECK
> 硬件：ESP32-S3 (N16R8) · ST7701SN 376×960 RGB 竖屏（逻辑横屏 960×376）· 板载 CH340 串口
> 参考工程：`桌面\项目交接\ChargeProMax-四路充电器-交接-20261024\ChargeProMax_Reverse`（只读参考资料，勿改）

## 原生 ESP-IDF 版（当前主线，`idf/` 目录）

用户 2026-10-24 安装 ESP-IDF v6.1（EIM 安装器：源码 `C:\esp\v6.1\esp-idf`，工具 `C:\Espressif\tools`），点屏测试完成原生移植：

- **架构升级**：`esp_lcd_rgb_panel_get_frame_buffer()` 拿帧缓冲直接画（零拷贝），去掉 PlatformIO 版的"画布→旋转→打包→draw_bitmap"三级中转——PSRAM 带宽尖峰（花屏横条根源）从架构上消除
- **直画铁律（v2 学到）**：画完必须在安全窗内 `esp_cache_msync(C2M)` 回写；整页清底重画会闪烁——周期刷新只画变化的脏区（v3）
- **官方 vsync**：`esp_lcd_rgb_panel_register_event_callbacks()` 的 `on_vsync` 事件替代 GPIO 读回，帧时序模型不变（35.81Hz/行 27.867µs/偏移 613µs，前裕量 90 行）
- **纯色页**：`panel_fill_banded()` 分 60 行带跟在扫描后写
- **IDF v6 API 差异**（移植时踩到，记录）：`sram/psram_trans_align` 字段已删；GPIO 配置字段类型改为 `gpio_num_t`；volatile `++` 在 C++26 报错；`get_frame_buffer` 变参输出形式；uint32_t 是 long unsigned（printf %u 要强转）
- **PSRAM 速度用 80M**：v6.1 中 OPI@120M 是实验特性（温漂崩溃风险，`Kconfig` 依赖 `IDF_EXPERIMENTAL_FEATURES`），原厂固件即 80M
- **IDF v6 应用兼容现有 4.4 引导程序**：只刷 0x10000 实测可正常启动（PSRAM 8MB OCT 识别、内存测试通过）
- 构建：`powershell -File idf/build.ps1`（内部先清 MSYSTEM 再激活 EIM 环境，绕开 Git Bash 的 MSys 警告）
- 已上板验证：面板点亮、vsync locked、8 画面轮播、P7 稳定 35-36fps、三键可用

## 当前固件：点屏测试

上电自动轮播 8 个画面（每 5 秒切换），按任意键后转手动：

| 画面 | 内容 | 验证点 |
|---|---|---|
| P1 INFO | 构建号/分辨率/运行时间/背光/刷新统计 | 串屏链路、文字渲染 |
| P2 COLOR BARS | 8 色带（红绿蓝白黄青品黑）| RGB 通道顺序、基本发色 |
| P3 RGBW SWEEP | 整屏纯色轮播（600ms/色）| 坏点、异物、均匀性 |
| P4 GRAY RAMP | 灰阶 + RGB 单通道渐变 | DAC 线性、灰阶断层 |
| P5 CHECKER | 32px / 8px 棋盘格 | 时序、分辨率 |
| P6 FRAME/MARGIN | 彩色边框 + 内框 + 中心十字 | 可视区域、画面方向（顶=红）|
| P7 MOVE/TEAR | 弹跳方块（vsync 同步 35.8fps）+ 实时 FPS | 刷新率、撕裂、局部刷新 |
| P8 GRID/PIXEL | 20px 点阵 + 100px 网格 | 坏点定位 |

**按键**（三个）：
- KEY_A（GPIO0，兼 BOOT 键）：下一屏；首次按下转手动模式
- KEY_UP（GPIO5）：上一屏；首次按下转手动模式（用户 2026-10-24 确认 GPIO5 为 UP 键）
- KEY_B（GPIO6）：背光亮度 100% → 69% → 40% → 14% 循环

开机串口横幅（115200）：

```
================================================================
  BUILD TAG : CPM-SCRTEST-20261024-v1  (screen bring-up test)
================================================================
```

## 编译与烧写

```bat
1_build_and_flash.bat          :: 编译 + 烧写 COM18
1_build_and_flash.bat COM22    :: 指定其他端口
2_monitor.bat                  :: 串口监视器 115200
```

- 烧写铁律（继承交接包）：**只刷 `0x10000`，绝对不烧 `0x0`**（自编 bootloader 会变砖）；波特率 460800
- 救砖镜像：交接包 `ChargeProMax_Reverse\dist\test_bin_20261023\oem_restore_T02_0x0.bin`（烧 0x0）
- 编译依赖交接包离线工具链（venv + PlatformIO core）；交接包路径含中文，脚本内部自动用 `subst Y:` 映射（X: 被占用勿动）
- 手动编译（Git Bash）：
  ```bash
  /c/Windows/System32/subst.exe Y: "<交接包>\ChargeProMax_Reverse"
  export PLATFORMIO_CORE_DIR='Y:\tools\pio' TMP='Y:\tools\tmp' TEMP='Y:\tools\tmp'
  /y/tools/venv/Scripts/python.exe -m platformio run -d <本工程> -e screen_test
  ```

## 工程结构

```
platformio.ini          espressif32@6.7.0 + Arduino，分区与板上现有一致
partitions.csv          nvs/otadata/app0(0x10000,6.6MB)/spiffs/coredump
include/board_pins.h    引脚定义（全部 [F] 固件级证据，源自交接包）
include/panel_st7701_init.h  ST7701SN 291B 初始化表（原厂固件原样提取）
include/panel_tft.h     面板驱动 + 画布绘图 API
src/panel_tft.cpp       9-bit SWSPI + esp_lcd RGB + 旋转局部刷新（已上板验证方案）
src/main.cpp            点屏测试主程序
src/font8x16.h          8×16 点阵（tools/gen_font.py 用 Consolas 生成）
tools/gen_font.py       字体生成脚本（需 Pillow）
```

## 关键实现约束（踩坑记录，改代码前必读）

1. **数据线顺序 B,G,R**：`data_gpio_nums` 必须 B0..B4, G0..G5, R0..R4（RGB565 低 5 位是蓝；按 R,G,B 填会花屏）
2. **draw_bitmap 开区间 + 紧密打包**：局部刷新必须把子矩形按行打包到 stage 缓冲，且传 `(px1+1, py1+1)`，否则图像逐行倾斜
3. **旋转映射**：逻辑横屏 `(x,y)` → 面板竖屏 `pfb[(959-x)*376 + y]`（等价 Arduino_GFX rotation=3）
4. **RGB 起跑后补 SLPOUT/DISPON**：防"无时钟收 DISPON"黑屏
5. **面板无 GPIO 复位脚**（与 EN 同源），软件只发 SWRESET(0x01)+120ms
6. GPIO19/20 被 PCLK/DE 占用 → 原生 USB 不可用，串口只走 CH340
7. KEY_A 是 BOOT 键：复位瞬间按住会进下载模式
8. **读回 LCD 信号脚（如 VSYNC=GPIO18）只能用 `gpio_ll_input_enable`（只置 IO_MUX 的 IE 位）**：`gpio_set_direction(INPUT_OUTPUT)` 会把输出重新接回 GPIO 输出寄存器，直接压死 LCD 信号（v4 实测 VSYNC 恒低）
9. 面板帧时序：15MHz / (418×1002) = 35.81Hz；行 27.867µs；VSYNC 下降沿后 22 行（613µs）起有效第 0 行

## 已上板验证（2026-10-24）

- v1：编译 SUCCESS，`0x10000` 烧写哈希校验通过；8 画面自动轮播正常；KEY_A 手动翻页、KEY_B 背光四档实测正常
- v2：P7 动块页提速（45ms→20ms 节拍，FPS 22→**51**）；每帧脏区只含"旧块∪新块"，FPS 文字行独立 1Hz 刷新；新增 GPIO5 UP 键（上一屏）
- v3/v4：节拍对齐面板帧周期（36fps）；查明 `gpio_set_direction` 会压死 VSYNC 输出
- v5：VSYNC 读回锁定 ~35.8Hz + 推屏前等扫描离开脏区 → 消撕裂护栏启用，P7 稳定 36-37fps
- v6：安全窗门禁挪到 `draw_bitmap` 紧前面（v5 门禁后还有 1-4ms 旋转/打包前置工作导致残余撕裂），前裕量 90 行；整幅刷新也进门禁
- v7：P3 纯色页右侧花屏横条修复——整幅刷新分 60 行带、各带紧贴安全窗跟在扫描后写，消除 722KB 连续拷贝与面板 DMA 的带宽对撞
- **IDF v1**：原生 ESP-IDF v6.1 移植完成，零拷贝直画 + 官方 vsync + 分带填充，启动/轮播/按键全通
- IDF v2：修直画花屏——**IDF v6 的 PSRAM 是回写缓存，CPU 直写 fb 后必须 `esp_cache_msync(C2M)` 回写**（v6 esp_lcd 源码中 draw_bitmap 全程带此调用），否则面板 DMA 读到旧数据。补了区域回写（整幅翻页级 + 脏区带级 + 分带填充每带）
- IDF v3：修 P1 每秒闪烁——INFO 页不再整页清底重画，静态部分进页画一次，每秒只在安全窗内重画两行动态文字（UP TIME / VSYNC+FPS）
- IDF v4：修调背光整页刷新——底栏动态小块（背光/模式/FPS）固定起点，按 KEY_B 只局部重画该小块；不再整页重画（避免闪烁、P7 方块归位、P3 轮播重置）
- IDF v5~v8：**60Hz 专项排查（未成，硬件边界）**——26.67/24/20MHz 及降引脚驱动强度（10mA）均出现整画面抖动/内容垂直叠影；PSRAM 带宽理论排除（顺序读 43MB/s 远低于 OPI@80M 瓶颈）；PSRAM@120M 试验档被 IDF v6.1 编译 bug 挡住（mspi 时序表缺 `CORE_CLK_240M+80M` 组合宏）。**结论：该板 PCB 走线 15MHz 以上无法稳定传输 RGB 并口信号，60Hz 需硬件整改（走线/串阻）才可能达成**
- **IDF v12t38（当前，板上，定稿）**：**38.0Hz** = 15MHz（信号余量足）+ 只压水平消隐 H:8/2/8、垂直保持原厂 20/2/20（394×1002=394,788 时钟/帧），P7 实测 37-38fps（`app_scrtest_idf_v12_38hz_final_0x10000.bin`，SHA-256 `b76a72f6…b688b`）。**17.78MHz 两种消隐均为周期性水平撕裂（PCLK 采样边际不足）——38Hz 是该板固件可达的最高刷新率**
- IDF v9：15MHz/35.8Hz 原厂时序稳定版（保留归档，随时可回退）

## 关于"升级 IDF 能否解决撕裂"

- **不能自动解决**：撕裂根源是"CPU 直接写正在被扫描的帧缓冲"，`draw_bitmap` 在任何 IDF 版本都是同步拷贝、不带回退同步。
- IDF 5.x 给的是**官方 vsync 事件回调、多帧缓冲、按需刷新（refresh_on_demand）、bounce buffer**——思路与当前 GPIO 读回 + 安全窗相同，但接口受支持、事件时序来自驱动内部（不用估 613µs 偏移）。
- 代价是一次真迁移：Arduino 2.0.16 → 3.x（LEDC 全套 API 变化 ledcSetup/ledcAttachPin→ledcAttach 等），PlatformIO 官方平台停在 IDF 4.4.7，IDF5 需换 pioarduino 社区平台（离线包不可复用，要联网下载），且需在唯一板子上全量重新验证。
- 结论：先用 v6；若仍有可见撕裂再评估迁移 IDF 5 + 双缓冲方案。

## P7 抽动的三个来源（v1 → v5 的改法）

1. **跳帧拍频**：v1 更新率 22fps < 面板扫描 35.8Hz，同一帧有时被扫两遍有时一遍 → 运动不均匀。v3 起节拍对齐面板帧周期（27.92ms），每次扫描恰好一帧新位置。
2. **脏区过大**：v1 每帧把 FPS 文字行并进脏区（近全宽）。v2 起文字行固定在弹跳区上方、只随 1Hz 窗口刷新，每帧脏区只剩 ~94×69 的方块并集。
3. **写撕裂**（v1~v4 遗留的"左边偶尔抽一下又恢复"）：写帧缓冲时面板扫描正好经过脏区，旧帧/新帧混一瞬。IDF 4.4 的 RGB 驱动没有帧同步回调，v5 改为**自己读回 VSYNC**：GPIO18 只开 IO_MUX 输入使能位（`gpio_ll_input_enable`），中断取帧起点，推屏前等扫描离开脏区行带。实测锁定 ~35.8Hz，P7 稳定 36-37fps。
   - 逻辑列 x → 面板行 959-x：逻辑**左边缘是每帧最后被扫描的**行，所以抽动多出现在左边。
   - **v6 修正 v5 的残余撕裂**：安全窗判断从 blit 入口挪到 `draw_bitmap` 紧前面——v5 判断完后还要做画布旋转+行打包（约 1-4ms），50 行（1.4ms）裕量被前置工作吃光，扫描追进脏区才开写。v6 门禁紧贴竞速拷贝，前裕量加到 90 行（~2.5ms），且整幅刷新（P3 轮播等）也进门禁。
   - vsync 读不到时自动退化为直接刷（行为同 v3），不影响其他功能。
   - 整幅 722KB 拷贝约 25ms，塞不进任何安全窗，理论上仍可能瞬撕一帧——静态画面不可见，接受。

## 后续

按用户要求逐步开发，未点名的功能不做。
