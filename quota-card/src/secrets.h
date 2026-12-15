#pragma once

// ============================================================
//  使用前请填写以下两项：Wi-Fi 与局域网数据桥地址
// ============================================================
#define WIFI_SSID  "YOUR_WIFI_SSID"
#define WIFI_PASS  "YOUR_WIFI_PASSWORD"

// 数据桥（运行在电脑 / 常开服务器上，两个服务不同端口）
#define BRIDGE_HOST_IP  "192.168.1.100"   // 改成运行数据桥的设备局域网 IP
#define QUOTA_PORT      8787              // 额度桥端口（quota_probe.py）
#define QUOTA_PATH      "/quota"
#define STOCK_PORT      8788              // 股票桥端口（stock_probe.py）
#define STOCK_PATH      "/stock"          // 也可固定请求某只股票："/stock?code=000001"

// 刷新间隔（毫秒）
#define REFRESH_MS       60000UL    // 额度：桥端 60 秒缓存
#define STOCK_REFRESH_MS 600000UL   // 股票：交易时段 10 分钟

// 兼容旧宏名
#define QUOTA_HOST_IP BRIDGE_HOST_IP
