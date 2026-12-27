@echo off
rem ============================================================
rem  ChargeProMax V1.0-120psram — PSRAM 120MHz + CPU 240MHz 编译
rem  输出目录: idf\build_120（旧 build 目录是 80M 旧配置的缓存，未动）
rem  日志: idf\build_120\build_bat.log
rem ============================================================
set IDF_CCACHE_ENABLE=0
set IDF_TOOLS_PATH=C:\Espressif\tools
set IDF_PYTHON_ENV_PATH=C:\Espressif\tools\python\v6.1\venv
set IDF_PATH=C:\esp\v6.1\esp-idf
set PATH=%IDF_PYTHON_ENV_PATH%\Scripts;%IDF_PYTHON_ENV_PATH%\Scripts\python.exe;%PATH%

cd /d "%~dp0idf"
"C:\Espressif\tools\python\v6.1\venv\Scripts\python.exe" "C:\esp\v6.1\esp-idf\tools\idf.py" -B build_120 build > build_120\build_bat.log 2>&1
echo BUILD_EXIT=%ERRORLEVEL% >> build_120\build_bat.log
