@echo off
setlocal
set "PORT=%~1"
if "%PORT%"=="" set "PORT=COM3"
cd /d "%~dp0"

echo 用 esptool 烧写预编译完整镜像 firmware_full.bin 到 %PORT% ...
python -m esptool --chip esp32s3 --port %PORT% --baud 921600 write_flash -z 0x0 "%~dp0firmware_full.bin"
if errorlevel 1 (
    echo 烧录失败：请确认已安装 esptool ^(pip install esptool^) 且端口正确。
    pause
    exit /b 1
)
echo 烧录完成。
pause
exit /b 0
