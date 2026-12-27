# ChargeProMax App

ChargeProMax 的 Android 原生控制端，使用 Kotlin + Jetpack Compose 构建，配合 ChargeProMax 桌面终端固件使用。

> 当前版本：1.0.2（versionCode 3）；包名 `icu.emptycity.chargepro`；minSdk 28 / targetSdk 36。

## 功能模块

应用围绕设备连接与桌面终端管理展开，源码中包含以下页面与能力：

- 设备发现、连接与状态总览（Wi‑Fi / 热点配网、连接参数）
- 实时监测：功率、电压、电流、协议与端口明细，以及功率历史曲线
- 屏幕显示、亮度、主题、校时与天气设置
- 风扇、校准与高级协议设置
- 文件浏览、配置导入导出等辅助工具
- 双人空间联动入口与设备模拟器/契约测试工具

## 目录

| 路径 | 说明 |
| --- | --- |
| `app/src/main/java/icu/emptycity/chargepro/` | Compose 界面、ViewModel、设备 API 与数据模型 |
| `app/src/androidTest/` | 设备契约、界面冒烟与真机测试入口 |
| `tools/device_simulator.py` | 无硬件时模拟固件 HTTP 行为，供联调与契约测试 |
| `build-app.ps1` | Windows 下构建 debug APK 的脚本 |

## 构建

需要 JDK 17、Android SDK（compileSdk 36）以及可用的设备或模拟器。

```powershell
.\build-app.ps1          # debug APK
.\build-app.ps1 -Tests   # 同时构建 Android 测试 APK
```

也可以直接使用 Gradle Wrapper：

```bash
./gradlew :app:assembleDebug
```

## 说明

- 本仓库只包含开源源码与测试工具；签名库、签名口令、本机 SDK 路径、构建产物、真机原始抓取和本地备份不纳入版本控制。
- 设备端接口随配套固件版本演进，联调前请确认 App 与固件版本匹配。
