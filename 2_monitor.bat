@echo off
rem 串口监视器：115200，Ctrl+C 退出
set PORT=%1
if "%PORT%"=="" set PORT=COM26
set "ROOT=C:\Users\foam\Desktop\项目交接\ChargeProMax-四路充电器-交接-20261024\ChargeProMax_Reverse"
subst Y: /d >nul 2>&1
subst Y: "%ROOT%"
Y:\tools\venv\Scripts\python.exe -m serial.tools.miniterm %PORT% 115200
subst Y: /d >nul 2>&1
