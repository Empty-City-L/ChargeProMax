@echo off
rem ============================================================
rem  ChargeProMax_New 编译 + 烧写（只刷 0x10000，绝不碰 0x0）
rem  用法: 1_build_and_flash.bat [COM端口]   （默认 COM26）
rem
rem  依赖交接包工具链（离线）：
rem    C:\Users\foam\Desktop\项目交接\ChargeProMax-四路充电器-交接-20261024\ChargeProMax_Reverse\tools
rem  交接包路径含中文，须用 subst 映成短盘符再编译（CreateProcess 坑）。
rem  注意：X: 被用户占用（=D:），本脚本用 Y:；若 Y: 也被占用请换盘符。
rem ============================================================
setlocal
set PORT=%1
if "%PORT%"=="" set PORT=COM26

set "ROOT=C:\Users\foam\Desktop\项目交接\ChargeProMax-四路充电器-交接-20261024\ChargeProMax_Reverse"
set "PROJ=%~dp0"

subst Y: /d >nul 2>&1
subst Y: "%ROOT%"
if errorlevel 1 ( echo [ERR] subst Y: 失败，请编辑本脚本换一个空闲盘符 & exit /b 1 )

set PLATFORMIO_CORE_DIR=Y:\tools\pio
set TMP=Y:\tools\tmp
set TEMP=Y:\tools\tmp

echo ==== build ====
Y:\tools\venv\Scripts\python.exe -m platformio run -d "%PROJ%" -e screen_test
if errorlevel 1 ( echo [ERR] build failed & goto :cleanup )

echo ==== flash %PORT% @0x10000 ====
Y:\tools\venv\Scripts\python.exe -m esptool --chip esp32s3 -p %PORT% -b 460800 ^
  write-flash 0x10000 "%PROJ%.pio\build\screen_test\firmware.bin"
if errorlevel 1 (
  echo [ERR] 烧写失败：按住 BOOT - 点一下 RST - 松开 BOOT 后重试
  goto :cleanup
)

:cleanup
subst Y: /d >nul 2>&1
endlocal
