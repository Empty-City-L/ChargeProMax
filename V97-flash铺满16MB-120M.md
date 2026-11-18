# V97 — flash 用满 16MB（app0 从 6.6MB 扩到 15MB）（120M）

> 板上固件：`CPM-DESKUI-20261105-V97-FLASH16MB`
> bin：`dist/screen_test_20261024/app_5pages_v97_flash16mb_120m_0x10000.bin`
> 5,911,328 B · SHA-256 `32DC0ED473E884AB3CDFF44370931AB6487BC151945FB0F11D59AD6A110040F5`
> **本版换了分区表，所以台架也要 `0x8000` + `0x10000` 一起刷**（表：
> `dist/screen_test_20261024/partition_table_app0_15M_0x8000.bin`，3,072 B · SHA-256 `F492B13448C18D54…F9A4E169D20356F4`）

## 为什么现在能扩

用户后面要往机器里放图片，得先把空间腾出来。查下来的实情：

| 事实 | 证据 |
|---|---|
| 板上 flash 是 **16MB**（N16R8 的 N16） | `esptool flash_id` → `Detected flash size: 16MB`（Manufacturer 46 / Device 4018） |
| **原厂 `0x0` 引导本来就声明 16MB** | 实读 `0x0..0xFFFF`，镜像头第 4 字节 `0x4F`（高 4 位 = `ESP_IMAGE_FLASH_SIZE_16MB`）；和 `dist/bench_head_20261102.bin` 的引导段逐字节一致 |
| 限制一直在**我们自己的构建**里 | `CONFIG_ESPTOOLPY_FLASHSIZE_8MB=y`，旧表尾正好 `0x800000`；app 现在只用 5.63MB，spiffs 那 1.5MB 一直 `sto_used:0` |

所以**不用碰 `0x0`**（原来以为必须换引导，那是错的），改配置 + 改表就够。

## 修改清单

1. `idf/partitions.csv` —— 整片铺满，表尾落在 `0x1000000`：

   | 分区 | 偏移 | 大小 | 备注 |
   |---|---|---|---|
   | nvs | 0x9000 | 20K | **偏移不变** → 校准/开关/留言/WiFi 一个不丢 |
   | otadata | 0xE000 | 8K | 不变 |
   | app0 (factory) | **0x10000** | **15MB**（`0xF00000`） | 原 6.6MB；app 偏移没动，"只刷 0x10000"这条老规矩仍然成立 |
   | spiffs | **0xF10000** | **832K**（`0xD0000`） | 原 0x670000/1.5MB；里面本来是空的 |
   | coredump | **0xFE0000** | **128K**（`0x20000`） | 原 64K |
2. `idf/sdkconfig.defaults` —— `CONFIG_ESPTOOLPY_FLASHSIZE_8MB=y` → `16MB`；顺带把文件头那句写错的板子描述（"8MB QIO flash"）改成 16MB flash + 8MB OPI PSRAM。
3. `idf/sdkconfig` —— 同一项也改掉。**只改 defaults 不算数**：`sdkconfig` 存在时 defaults 不参与，下次干净构建才生效，本次构建仍是 8MB，是个坑。
4. `idf/main/main.cpp`
   - `BUILD_TAG` → `CPM-DESKUI-20261105-V97-FLASH16MB`；
   - 开机打一段**运行时**分区自检（`esp_flash_get_size` + 遍历 `esp_partition`，含 `part tail`）：分区表烧在 `0x8000`、app 烧在 `0x10000` 是两次独立写，光看编译产物不算证明；
   - 新增串口命令 **`fx`**：往 `/data` 写 64KB（256×256，带图案）再逐块读回比对，完事删掉临时文件。`/data` 就是 `0xF10000` 那块 spiffs —— 老配置根本到不了这个地址，**这一条写得进读得回才叫"16MB 真能用"**。
5. `idf/main/CMakeLists.txt` —— `PRIV_REQUIRES` 补 `spi_flash`、`esp_partition`（`main` 组件自己声明了 PRIV_REQUIRES 之后就不再隐式依赖全部组件，直接 include 会编不过）。
6. `idf/main/web_admin.cpp` —— spiffs 那段注释改准确（832KB @0xF10000，并说明第一次挂载失败→自动格式化是预期路径）。

## 修复了哪些问题

- **修掉一个我们自己的错判**：之前文档和判断都是"要满 16MB 就必须往 `0x0` 写我们自己的引导"。实读镜像头证明原厂引导早就声明 16MB，**扩容本身一步 `0x0` 都没动**（`0x0` 只在下面第 ③ 条为朋友包路线 B 取证据时临时换过一次，第 ④ 条已逐字节还原）。
- **顺带查出朋友包的一个隐患**：`dist/friend_kit_20261102/cpm_v81_full_0x0.bin` 头是 `0x3F`（=8MB），那份单文件走的是我们自己按 8MB 编的引导 —— 用它的机器永远只能看到 8MB。新包已改成 16MB 引导 + 新表。
- `esp_flash_get_size` / `esp_partition` 头文件缺依赖导致的编译失败（上面第 5 条）。
- **字库自检无回归**：`tools/check_bc_fonts.py` 13 个库全 PASS（V97 一个字库都没动）。

## 实测（COM18，全部证据在 `dist/flash16mb_20261105/`）

**① 只刷 `0x8000` + `0x10000`（`0x0` 全程未动）→ `v97_boot.log`**

```
  BUILD TAG : CPM-DESKUI-20261105-V97-FLASH16MB
  FLASH   : 16 MB
  part nvs      type=1 off=0x009000 size=0x005000 (20K)
  part otadata  type=1 off=0x00e000 size=0x002000 (8K)
  part app0     type=0 off=0x010000 size=0xf00000 (15360K)
  part spiffs   type=1 off=0xf10000 size=0x0d0000 (832K)
  part coredump type=1 off=0xfe0000 size=0x020000 (128K)
  part tail = 0x1000000
```

`esp_psram: Found 8MB PSRAM device / Speed: 120MHz`、`vsync: locked`、`lvgl: ready`、`bigclock: 样式2（蓝白卡片）` 全在；
编译期 `check_sizes.py` 也给的是 `Smallest app partition is 0xf00000 bytes`（当前镜像占 38%，**剩 9.36MB**）。

**② 8MB 之外真的能读写**

```
fx: 64KB 写 256 块 / 读回 65536 字节 / 坏块 0 -> OK
```

`/api/status` 的 `sto_total` 从 1,438,481（老 1.5MB 分区）变成 **775,841**（新 832KB 分区）—— 这是换偏移后第一次挂载失败、
按 `format_if_mount_failed` 自动重建的结果；老分区里一个用户文件都没存过，无损失。

**③ 自研 16MB 引导也实测过（给朋友包路线 B 用）**：临时把 `0x0` 换成我们新编的引导，
`v97_ownbl_boot.log` 同样是 `FLASH : 16 MB` + `tail = 0x1000000` + 样式2 正常，`fx` 也 OK。

**④ 还原并校验**：再用备份写回原厂引导，`v97_restore_oembl_boot.log` 一切如前；把 `0x0..0x7FFF` 读回来和备份逐字节比 ——
**`回读==备份? True`（32,768 B）**。所以台架现在的状态就是路线 A 描述的那个状态：原厂引导 + 16MB 表 + V97。
（备份 `bench_0x0_64K_before_v97.bin`，`5A6AD91830167881EB771D51EFE2B972…B7C9A0F4`；同一目录 `SHA256SUMS.txt` 里三份日志和还原件都有哈希，
其中 `oem_bootloader_only_0x0_32K.bin` 与 `verify_after_restore.bin` 的 SHA-256 完全相同 = `6AC230D6…787E6A269`，这就是"逐字节还原"的对数。
注意：那份 64KB 备份里 `0x8000` 往后还带着**旧表和旧 NVS**，所以还原厂引导只该写前 32KB。）

**⑤ 两个样式的回归**：`style_switch_test.py` 现场 POST 0→1，样式1 三行数字与 V96 逐字一致（样式1 没被动过），
样式2 重建正常，无 Guru / abort / Backtrace。NVS 迁移无恙：`proto: 开关表 v2 (NVS v2 rc=0)`、四路 `saved sw 0x007FFFFF already in chip`、
`lc: CH1..4 Reg0x14=F0 Reg0x113=FF 线补=开 快充下线补=开 斜率=65mV/A`、`meas: cal loaded …1000/1000`、卡片/留言/`bcstyle` 都还在。

## 放图片的空间（这就是本版的意义）

| 地方 | 现在 | 适合放什么 |
|---|---|---|
| app0 剩余 | **9.36MB**（15MB 分区 − 5.63MB 镜像） | 编进固件的图（`EMBED_FILE` / LVGL .bin 资产），只读、走 mmap，和字库同一套路 |
| `/data`（spiffs） | **758KB** | 运行时能换的图/文件，网页后台可写，不动固件就能换内容 |

再想要更多可写图片空间，就是把 app0 和 spiffs 的比例再调一次的事（`partitions.csv` 一行 + 重刷 `0x8000`）。

## 朋友包（重出）

`dist/friend_kit_20261105/`：`partition_table_app0_15M_0x8000.bin` + `app_v97_16m_0x10000.bin`（路线 A，不碰 0x0）、
`bootloader_v97_16m_0x0.bin`（路线 B，引导已毁时才用，今天实测过）、`flash_v97.bat`（默认 A，带 `full` 参数走 B）、
`刷机说明.md`（GUI 的 FLASH SIZE 从旧版 8MB 改成 **16MB 或 Auto**）、`SHA256SUMS.txt`。
这版**不再出合并单文件**（那种合并会把 `0x9000` 的 NVS 填成 0xFF，白丢配置），三地址写法就是今天实测过的写集合。

## 回退

- 固件回 V96：`app_5pages_v96_s2_daterow_big_120m_0x10000.bin` + **老表** `dist/partition_table_new.bin`（app0 0x660000）一起刷 `0x8000`+`0x10000`；
  只回 app 不回表的话，`/data` 会指向 15MB 表里的新偏移，行为仍是 16MB 布局。
- `0x0` 不需要额外处理：本版**最终状态就是原厂引导**（第 ④ 条已回读校验）。中途为朋友包路线 B 临时写过一次我们自己的引导，也还原了。
