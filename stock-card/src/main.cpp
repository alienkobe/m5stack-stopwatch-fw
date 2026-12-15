/**
 * M5Stack StopWatch (C152) · LVGL v9 多功能终端
 *   Tile 0: Qwen Token Plan 额度卡
 *   Tile 1: A 股实时行情卡（左右滑动切换 / 单击看详情 / 侧键刷新+震动）
 * 屏幕 468x468 圆形 AMOLED, LVGL v9 + M5GFX DMA 双缓冲
 *
 * 线程模型（关键）：
 *   Core 1 (Arduino loop): 仅 M5.update() + lv_timer_handler()，保证 lv_tileview 滑动丝滑
 *   Core 0 (net_task):      Wi-Fi / HTTP 取数 + JSON 解析，绝不阻塞 UI
 *   跨核更新：解析完通过 lv_async_call() 投递到 Core 1，在 LVGL 上下文里改控件
 */
#include <M5Unified.h>
#include <WiFi.h>
#include <ArduinoJson.h>
#include "secrets.h"
#include <lvgl.h>
#include "lv_port_disp.h"
#include "lv_port_indev.h"
#include "ui_qwen.h"
#include "ui_stock.h"

/* ---------------- 固件变体开关（打包发布用） ----------------
 * 默认（不定义任何宏）= 双卡版：Qwen 额度卡 + 股票卡，左右滑/橙键切换。
 * -DFW_CARD_QUOTA=1  → 仅 Qwen 额度卡单卡固件
 * -DFW_CARD_STOCK=1  → 仅股票行情卡单卡固件
 */
#if defined(FW_CARD_QUOTA) && FW_CARD_QUOTA
#define FW_SINGLE_CARD 1
#define FW_ONLY_QUOTA  1
#elif defined(FW_CARD_STOCK) && FW_CARD_STOCK
#define FW_SINGLE_CARD 1
#define FW_ONLY_STOCK  1
#else
#define FW_SINGLE_CARD 0
#define FW_ONLY_QUOTA  0
#define FW_ONLY_STOCK  0
#endif

/* ---------------- 取数：裸 WiFiClient GET（桥端 HTTP/1.0，HTTPClient 会报 -11） ----------------
 * 本函数只在 Core 0 的 net_task 里调用，内部 delay 不影响 Core 1 的 LVGL 刷新。
 */
static bool httpGetRaw(const char * host, uint16_t port, const char * path, String & body)
{
    WiFiClient client;
    client.setTimeout(8);
    if (!client.connect(host, port, 5000)) return false;
    client.printf("GET %s HTTP/1.1\r\nHost: %s:%u\r\nUser-Agent: M5StopWatch-LVGL\r\nConnection: close\r\n\r\n",
                  path, host, port);
    client.flush();
    uint32_t t0 = millis();
    while (!client.available() && client.connected() && millis() - t0 < 10000) delay(20);
    if (!client.available()) { client.stop(); return false; }
    String raw;
    while (client.connected() || client.available()) {
        while (client.available()) raw += (char)client.read();
        delay(5);
        if (millis() - t0 > 15000) break;
    }
    client.stop();
    int idx = raw.indexOf("\r\n\r\n");
    if (idx < 0) return false;
    int sp = raw.indexOf(' ');
    body = raw.substring(idx + 4);
    return (sp > 0 && raw.substring(sp + 1, sp + 4) == "200");
}

/* ---------------- 跨核投递的不可变快照 ----------------
 * Core 0 解析 JSON 后把数据拷进下面这些全局快照，再用互斥锁保护、lv_async_call 投递。
 * Core 1 的 async 回调用快照刷新控件——LVGL 对象始终只在 Core 1 访问。
 */
static SemaphoreHandle_t g_data_mux = nullptr;

struct QuotaSnap {
    int32_t pct_x100;
    int32_t remain;
    int32_t total;
    int days;
};
struct StockSnap {
    char name[24];
    char code[12];
    float price, change, change_pct;
    float open, high, low, prev_close, amount;
    long volume;
    int n;
    float pts[64];
};
static QuotaSnap g_quota;
static StockSnap g_stock;

/* --- Core 1 执行：把快照刷进控件 --- */
static void apply_quota_cb(void *)
{
    QuotaSnap q;
    xSemaphoreTake(g_data_mux, portMAX_DELAY);
    q = g_quota;
    xSemaphoreGive(g_data_mux);
    ui_qwen_set_data(q.pct_x100, q.remain, q.total, q.days);
    ui_qwen_set_quota_anim(q.pct_x100);
    Serial.printf("[ui/quota] %.2f%% %d/%d %dd\n", q.pct_x100 / 100.0f, q.remain, q.total, q.days);
}

static void apply_stock_cb(void *)
{
    StockSnap s;
    xSemaphoreTake(g_data_mux, portMAX_DELAY);
    s = g_stock;
    xSemaphoreGive(g_data_mux);

    StockView v;
    v.name = s.name; v.code = s.code;
    v.price = s.price; v.change = s.change; v.change_pct = s.change_pct;
    v.open = s.open; v.high = s.high; v.low = s.low; v.prev_close = s.prev_close;
    v.volume = s.volume; v.amount = s.amount;
    v.points = s.pts; v.point_count = s.n;
    ui_stock_set_data(&v);
    Serial.printf("[ui/stock] %s %s price=%.2f prev=%.2f chg=%+.2f (%+.2f%%) pts=%d\n",
                  s.name, s.code, s.price, s.prev_close, s.change, s.change_pct, s.n);
}

/* ---------------- Core 0：额度取数 + 解析 + 投递 ---------------- */
static void fetchQuota()
{
    if (WiFi.status() != WL_CONNECTED) return;
    String body;
    if (!httpGetRaw(QUOTA_HOST_IP, QUOTA_PORT, QUOTA_PATH, body)) return;
    JsonDocument doc;
    if (deserializeJson(doc, body) || !doc["ok"].as<bool>()) return;

    QuotaSnap q;
    q.pct_x100 = (int32_t)lroundf((doc["remain_pct"] | 0.0f) * 100.0f);
    /* 关键：桥端 remain/total 是浮点数（如 18642.53 / 45000.0）。
     * 不能用 `doc["remain"] | 0`（int 默认值会让浮点转换失败→返回 0），
     * 必须先 as<float>() 再取整。 */
    q.remain   = (int32_t)lroundf(doc["remain"].as<float>());
    q.total    = (int32_t)lroundf(doc["total"].as<float>());
    q.days     = doc["days_left"] | 0;
    xSemaphoreTake(g_data_mux, portMAX_DELAY);
    g_quota = q;
    xSemaphoreGive(g_data_mux);
    lv_async_call(apply_quota_cb, nullptr);
}

/* ---------------- Core 0：股票取数 + 解析 + 投递 ---------------- */
static void fetchStock()
{
    if (WiFi.status() != WL_CONNECTED) return;
    String body;
    if (!httpGetRaw(BRIDGE_HOST_IP, STOCK_PORT, STOCK_PATH, body)) return;
    JsonDocument doc;
    if (deserializeJson(doc, body) || !doc["ok"].as<bool>()) return;

    StockSnap s;
    memset(&s, 0, sizeof(s));
    strncpy(s.name, doc["name"] | "", sizeof(s.name) - 1);
    strncpy(s.code, doc["code"] | "", sizeof(s.code) - 1);
    /* 全部显式 as<float>()：与 quota 同样的加固，杜绝运算符 | 隐式类型转换踩坑 */
    s.price      = doc["price"].as<float>();
    s.change     = doc["change"].as<float>();
    s.change_pct = doc["change_pct"].as<float>();
    s.open       = doc["open"].as<float>();
    s.high       = doc["high"].as<float>();
    s.low        = doc["low"].as<float>();
    s.prev_close = doc["prev_close"].as<float>();
    s.volume     = doc["volume"] | 0;
    s.amount     = doc["amount"].as<float>();
    JsonArray pts = doc["points"];
    if (pts) {
        for (JsonVariant v : pts) {
            if (s.n >= 64) break;
            s.pts[s.n++] = v.as<float>();
        }
    }
    xSemaphoreTake(g_data_mux, portMAX_DELAY);
    g_stock = s;
    xSemaphoreGive(g_data_mux);
    lv_async_call(apply_stock_cb, nullptr);
}

/* LVGL 时基桥接：millis() 是 unsigned long(64位)，lv_tick_get_cb_t 要 uint32_t */
static uint32_t lvgl_tick_cb() { return (uint32_t)millis(); }

/* ---------------- tileview 双卡 ---------------- */
static lv_obj_t * g_tileview;
static int g_active_tile = 0;   /* 0=Qwen 1=Stock，供按键切换跟踪 */

/* LVGL v9：tileview 松手后的吸附动画由滚动引擎在 LV_EVENT_SCROLL_BEGIN 时
 * 动态创建，事件参数就是 lv_anim_t*。拦截并改写它，可同时统一
 * 「手指滑动松手吸附」和「代码/按键切换」两条路径的动画速度。 */
static void tileview_scroll_begin_cb(lv_event_t * e)
{
    lv_anim_t * a = static_cast<lv_anim_t *>(lv_event_get_param(e));
    if (a != nullptr) {
        lv_anim_set_duration(a, 230);
        lv_anim_set_path_cb(a, lv_anim_path_ease_out);
    }
}

/* 手指滑动切卡后同步当前页索引，保证橙键总是「切到下一张」而不是来回跳 */
static void tileview_value_changed_cb(lv_event_t * e)
{
    (void)e;
    lv_obj_t * active = lv_tileview_get_tile_active(g_tileview);
    if (active != nullptr) g_active_tile = (int)lv_obj_get_index(active);
}

/* 切卡滚动动画彻底结束后，强制整屏重绘一次。
 * 原因：切卡动画最后一帧的无效区域往往只是边缘一条窄带，前面的动画帧
 * 若在分块刷新边界留下任何残留（真机表现为圆环底部一条横向黑线），
 * 收尾帧不会再去覆盖它。这里主动把整屏标脏，让最终稳定画面走
 * 「与开机首次绘制完全相同」的整屏刷新路径，杜绝残影。 */
static void tileview_scroll_end_cb(lv_event_t * e)
{
    (void)e;
    lv_obj_t * scr = lv_screen_active();
    if (scr != nullptr) lv_obj_invalidate(scr);
}

/* 由 Core 1(LVGL 上下文) 调用：切到指定 tile（带动画，走同一套 230ms ease_out） */
static void switch_tile_to(int idx)
{
#if FW_SINGLE_CARD
    (void)idx;   /* 单卡固件无卡可切 */
    return;
#endif
    if (!g_tileview || idx < 0 || idx > 1) return;
    if (idx == g_active_tile) return;
    g_active_tile = idx;
    lv_tileview_set_tile_by_index(g_tileview, (uint32_t)idx, 0, LV_ANIM_ON);
    Serial.printf("[card] switch to %s\n", idx ? "STOCK" : "QUOTA");
}

static void build_ui()
{
    /* 防御性锁定全局纯黑底：screen 显式设黑，避免主题默认灰底在任何情况下透出 */
    lv_obj_t * scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    g_tileview = lv_tileview_create(scr);
    lv_obj_set_size(g_tileview, 468, 468);
    lv_obj_center(g_tileview);
    /* 关键：保留 LV_OBJ_FLAG_SCROLLABLE —— tileview 靠它实现左右滑动切卡。
     * 之前误删该标志导致滑动与切页全部失效。 */
    lv_obj_set_style_bg_color(g_tileview, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(g_tileview, LV_OPA_COVER, 0);
    lv_obj_set_scrollbar_mode(g_tileview, LV_SCROLLBAR_MODE_OFF);

    /* 单页锁定：一次滑动只切一张；
     * 明确取消边缘弹性 —— 防止手掌蹭到屏幕边缘时画面晃动/回弹。 */
    lv_obj_set_scroll_one(g_tileview, true);
    lv_obj_set_scroll_elastic(g_tileview, false);

    /* 统一滑动/按键切卡动画 + 同步当前页索引 */
    lv_obj_add_event_cb(g_tileview, tileview_scroll_begin_cb, LV_EVENT_SCROLL_BEGIN, nullptr);
    lv_obj_add_event_cb(g_tileview, tileview_value_changed_cb, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(g_tileview, tileview_scroll_end_cb, LV_EVENT_SCROLL_END, nullptr);

#if FW_SINGLE_CARD
    lv_obj_t * t0 = lv_tileview_add_tile(g_tileview, 0, 0, LV_DIR_NONE);
#else
    lv_obj_t * t0 = lv_tileview_add_tile(g_tileview, 0, 0, LV_DIR_RIGHT);
    lv_obj_t * t1 = lv_tileview_add_tile(g_tileview, 1, 0, LV_DIR_LEFT);
#endif
    /* 只针对性关闭 tile 主题边框/描边/滚动条 —— 绝不能 remove_style_all()：
     * 那会连同布局与尺寸相关样式一起清掉，导致 tileview 测量异常，
     * 表现为第一页空白、第二页内容错位。 */
    lv_obj_set_style_border_width(t0, 0, 0);
    lv_obj_set_style_outline_width(t0, 0, 0);
    lv_obj_set_style_bg_color(t0, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(t0, LV_OPA_COVER, 0);
    lv_obj_set_scrollbar_mode(t0, LV_SCROLLBAR_MODE_OFF);
#if !FW_SINGLE_CARD
    lv_obj_set_style_border_width(t1, 0, 0);
    lv_obj_set_style_outline_width(t1, 0, 0);
    lv_obj_set_style_bg_color(t1, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(t1, LV_OPA_COVER, 0);
    lv_obj_set_scrollbar_mode(t1, LV_SCROLLBAR_MODE_OFF);
#endif

#if FW_ONLY_QUOTA
    Serial.println("[boot] qwen create ...");
    ui_qwen_create(t0);
    Serial.println("[boot] qwen created");
#elif FW_ONLY_STOCK
    Serial.println("[boot] stock create ...");
    ui_stock_create(t0);
    Serial.println("[boot] stock created");
#else
    Serial.println("[boot] qwen create ...");
    ui_qwen_create(t0);
    Serial.println("[boot] qwen created");
    ui_stock_create(t1);
    Serial.println("[boot] stock created");
#endif
}

/* ---------------- Core 0 后台网络任务 ----------------
 * xTaskCreatePinnedToCore(..., 0) 钉在 Core 0；所有 Wi-Fi/HTTP 都在这里跑。
 * 定时到点自动取数；收到任务通知（侧键）则立即刷新 + 震动反馈。
 */
static TaskHandle_t g_net_task = nullptr;

static void haptic_15ms()
{
    M5.Power.setVibration(160);
    vTaskDelay(pdMS_TO_TICKS(15));
    M5.Power.setVibration(0);   /* 持续导通型马达，必须显式关 */
}

static void net_task(void *)
{
    uint32_t last_quota = 0, last_stock = 0;
    uint32_t last_wifi_try = 0;
    bool first = true;
    bool was_connected = false;
    for (;;) {
        /* WiFi 掉线自动重连（桥端位于同一局域网，见 secrets.h） */
        if (WiFi.status() != WL_CONNECTED) {
            if (was_connected) {
                was_connected = false;
                Serial.println("[wifi] disconnected, retrying...");
            }
            if (millis() - last_wifi_try > 8000) {
                last_wifi_try = millis();
                WiFi.disconnect();
                WiFi.begin(WIFI_SSID, WIFI_PASS);
            }
        } else {
            if (!was_connected) {
                was_connected = true;
                Serial.printf("[wifi] connected ip=%s rssi=%d\n",
                              WiFi.localIP().toString().c_str(), WiFi.RSSI());
                first = true;   /* 连上后立即取一次数 */
            }
        }

        uint32_t now = millis();
#if !FW_ONLY_STOCK
        if (first || now - last_quota >= REFRESH_MS) {
            last_quota = now;
            fetchQuota();
        }
#endif
#if !FW_ONLY_QUOTA
        if (first || now - last_stock >= STOCK_REFRESH_MS) {
            last_stock = now;
            fetchStock();
        }
#endif
        first = false;

        /* 等侧键通知，最长 1 秒后返回再检查定时；不阻塞 Core 1 */
        uint32_t notify_val = 0;
        if (xTaskNotifyWait(0, 0, &notify_val, pdMS_TO_TICKS(1000)) == pdTRUE) {
            haptic_15ms();
#if !FW_ONLY_STOCK
            fetchQuota();
#endif
#if !FW_ONLY_QUOTA
            fetchStock();
#endif
            last_quota = last_stock = millis();
            Serial.println("[btn] manual refresh + haptic 15ms");
        }
    }
}

void setup()
{
    Serial.begin(115200);
    delay(1500);
    Serial.println("\n[boot] setup start");
    auto cfg = M5.config();
    M5.begin(cfg);
    M5.Display.setBrightness(200);
    Serial.printf("[boot] M5 ok, display %dx%d\n", M5.Display.width(), M5.Display.height());

    lv_init();
    Serial.println("[boot] lv_init ok");
    lv_tick_set_cb(lvgl_tick_cb);   /* LVGL 时基：动画/定时器全靠它，缺了进度环不会动 */
    lv_port_disp_init();
    Serial.println("[boot] disp ok");
    lv_indev_t * touch = lv_port_indev_init();
    if (touch != nullptr) {
        /* 提高滑动死区到 16px：手掌/手指轻蹭边缘不会产生位移，配合去掉弹性
         * 彻底消除边缘晃动误切；scroll_throw=18 提高阻尼，轻划即吸附。 */
        lv_indev_set_scroll_limit(touch, 16);
        lv_indev_set_scroll_throw(touch, 18);
    }
    Serial.println("[boot] indev ok");
    build_ui();
    Serial.println("[boot] build_ui ok");

    g_data_mux = xSemaphoreCreateMutex();

    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.printf("[wifi] connecting %s\n", WIFI_SSID);

    /* 网络任务钉 Core 0；Core 1 留给 loop() 里的 LVGL，互不抢占 */
    xTaskCreatePinnedToCore(net_task, "net_task", 8192, nullptr, 1, &g_net_task, 0);
    Serial.println("[boot] setup done");
}

void loop()
{
    M5.update();
    lv_timer_handler();

    /* 按键分工（StopWatch: BtnA=左/橙 GPIO2, BtnB=右/蓝 GPIO1）：
     * BtnA(橙) 短按 —— 切到下一张卡（0<->1），复用同一套 230ms ease_out 吸附动画。
     * BtnB(蓝) 短按 —— 停止震动提醒 + 手动刷新：
     *   先无条件关马达（持续导通型必须显式关，杜绝残留震动提醒），
     *   再投递任务通知让 Core0 取数；取数完成 net_task 给一次 15ms 短震反馈。
     * 左右滑动切卡由 tileview + SCROLL_BEGIN 动画拦截全权负责。
     * 这些函数在 Core 1 直接调用，天然满足 LVGL 单线程要求。 */
    if (M5.BtnA.wasPressed()) {
        switch_tile_to(1 - g_active_tile);
    }
    if (M5.BtnB.wasPressed()) {
        M5.Power.setVibration(0);                    /* 停止震动提醒 */
        if (g_net_task) xTaskNotifyGive(g_net_task); /* 手动刷新一次 */
        Serial.println("[btn] blue: stop vibration + refresh");
    }

    vTaskDelay(pdMS_TO_TICKS(5));
}
