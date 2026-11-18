@echo off
rem ============================================================
rem  ChargeProMax V71 - flash APP ONLY at 0x10000
rem  NEVER flash 0x0 (vendor bootloader). App partition = 6.6MB.
rem  Usage: flash_app.bat [COM26]
rem ============================================================
setlocal
set PORT=%1
if "%PORT%"=="" set PORT=COM26
set "PY=C:\Espressif\tools\python\v6.1\venv\Scripts\python.exe"
set "BIN=%~dp0build\cpm_scrtest.bin"
if not exist "%PY%" (
  echo [ERR] IDF python venv not found: %PY%
  exit /b 1
)
if not exist "%BIN%" (
  echo [ERR] Firmware not built: %BIN%
  echo       Run:  idf.py build
  exit /b 1
)
echo ==== flash %PORT% @0x10000 (app only) ====
"%PY%" -m esptool --chip esp32s3 -p %PORT% -b 921600 --before default-reset --after hard-reset write-flash 0x10000 "%BIN%"
if errorlevel 1 (
  echo [ERR] flash failed. Hold BOOT, tap RST, release BOOT and retry.
  exit /b 1
)
echo ==== done ====
endlocal
