@echo off
setlocal
set "PORT=%~1"
if "%PORT%"=="" set "PORT=COM3"
cd /d "%~dp0"

echo ============================================
echo  M5Stack StopWatch 固件烧录  (端口 %PORT%)
echo ============================================

python -m platformio --version >nul 2>nul
if not errorlevel 1 (
    echo [1/1] 检测到 PlatformIO：编译当前源码并烧录...
    python -m platformio run -t upload --upload-port %PORT%
    if not errorlevel 1 goto :ok
    echo PlatformIO 烧录失败，改用 esptool 烧写预编译镜像...
)

echo [1/1] 用 esptool 烧写预编译完整镜像 firmware_full.bin ...
python -m esptool --chip esp32s3 --port %PORT% --baud 921600 write_flash -z 0x0 "%~dp0firmware_full.bin"
if errorlevel 1 (
    echo.
    echo 烧录失败：请确认已安装 esptool ^(pip install esptool^) 且端口正确。
    echo 提示：先修改 src\secrets.h 并重新编译，预编译固件不含你的 Wi-Fi 配置。
    pause
    exit /b 1
)

:ok
echo.
echo 烧录完成。
pause
exit /b 0
