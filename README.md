# M5Stack StopWatch · LVGL v9 单卡固件发布包

本项目包含两个**独立可烧录**的 ESP32-S3 固件包，从原双卡 TileView 工程拆分而来：

| 目录 | 固件 | 环境名 |
| --- | --- | --- |
| `quota-card/` | Qwen Token Plan 额度卡单卡固件 | `stopwatch-quota` |
| `stock-card/` | A 股行情卡单卡固件 | `stopwatch-stock` |

屏幕：M5Stack StopWatch (C152) 468×468 圆形 AMOLED；芯片：ESP32-S3 / 16MB Flash。

## 安全说明

- 发布包已脱敏：**Wi-Fi 名称与密码、内网桥 IP、模型订阅账号与 API Key、原始股票代码与名称、本机字体路径均已清除或替换为占位值**。
- `src/secrets.h` 为占位配置（`YOUR_WIFI_SSID` / `192.168.1.100`）。真实凭据只留在你自己的设备/服务器上，**不要**把填好真实值的 `secrets.h` 提交到公开仓库。
- 预编译 `firmware.bin` / `firmware_full.bin` 内残留 Arduino 框架日志用的编译机路径（形如 `C:/Users/xxx/.platformio/...`），不是密钥；如介意暴露系统用户名，请使用**私有仓库**。

## 快速开始

1. 解压或克隆本仓库，进入 `quota-card/` 或 `stock-card/`；
2. 按该目录下 `编译说明.md` 修改 `src/secrets.h`，填入 Wi-Fi 与数据桥地址；
3. Windows 双击 `flash.bat`（默认 COM3，可 `flash.bat COM4` 指定端口），或执行：
   ```bash
   python -m platformio run -t upload
   ```

预编译固件使用占位配置编译，可直接烧录看界面与演示数据，但要联网显示真实数据需改 `secrets.h` 后重新编译烧录。

## 文档

- `quota-card/编译说明.md`：额度卡编译、烧录、更换模型订阅 API 的完整说明
- `stock-card/编译说明.md`：股票卡编译、烧录、更换股票代码与中文字体的完整说明

## 数据桥

固件的两个页面都通过局域网 HTTP 读取桥服务的 JSON，固件不保存任何模型 API Key：

```
额度桥 :8787/quota  →  {"ok":true,"remain_pct":41.42,"remain":18640,"total":45000,"days_left":15}
股票桥 :8788/stock  →  {"ok":true,"name":"...","code":"...","price":...,"change":...,"points":[...]}
```

换订阅账号或股票代码都在桥服务端操作，详见各包说明文档。
