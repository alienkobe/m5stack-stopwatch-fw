/**
 * LVGL v9 <-> M5GFX 显示桥接
 * - 466(实测468) x 468 RGB565 圆形 AMOLED
 * - PSRAM 整屏缓冲 + LV_DISPLAY_RENDER_MODE_FULL：每帧只触发一次 flush、
 *   只推一个整屏窗口，彻底消除局部刷新分块边界。
 *   （此前 PARTIAL 分块模式下，真机在切卡重绘后会在最后一个分块的首行
 *    出现一条横切圆环的黑线，且随分块行数 40->39 同步上移 440->429，
 *    证实是分块窗口边界问题；改为整屏单窗口后不再存在任何分块边界。）
 */
#include "lv_port_disp.h"
#include <M5Unified.h>

/* 屏幕几何：官方标称 466，实测可绘制 468；与实际显示驱动保持一致。
 * 注意：绝不能用 LVGL 的 LV_HOR_RES/LV_VER_RES 宏！
 * LVGL 9.6 把它们定义为 lv_display_get_horizontal_resolution(lv_display_get_default())，
 * 在 lv_display_create() 之前 default display 为 NULL，会取到 0，导致 create(0,0) 返回 NULL。
 * 必须使用独立命名的硬编码常量。 */
static constexpr int DISP_W = 468;
static constexpr int DISP_H = 468;

/* ============================================================
 * 颜色排查开关：
 * 若烧录后发现红/蓝颜色反转（青色<->洋红），把下面改成 false 即可。
 * true  = LVGL RGB565 与 M5GFX 之间做字节交换（默认，匹配当前屏）
 * false = 不交换（备用，专治红蓝反转）
 * ============================================================ */
#ifndef DISP_SWAP_BYTES
#define DISP_SWAP_BYTES 1
#endif

/* 整屏绘制缓冲（PSRAM） */
static void * g_disp_buf = nullptr;

static void disp_flush_cb(lv_display_t * disp, const lv_area_t * area, uint8_t * px_map)
{
    int32_t w = lv_area_get_width(area);
    int32_t h = lv_area_get_height(area);

    /* FULL 模式下 area 是整屏：一次 pushImageDMA 完成整帧，
     * M5GFX 内部只发一次 setWindow + 一次连续 QSPI 数据流，
     * 不存在任何分块窗口边界。 */
    M5.Display.startWrite();
    M5.Display.pushImageDMA(area->x1, area->y1, w, h,
                            reinterpret_cast<const lgfx::rgb565_t *>(px_map));
    M5.Display.endWrite();

    /* FULL 模式是单缓冲：flush_ready 后 LVGL 会立刻复用这块缓冲渲染下一帧。
     * 必须等 M5GFX 把最后一行数据推完，否则下一帧写入会踩到仍在传输的数据。 */
    M5.Display.waitDMA();

    lv_display_flush_ready(disp);
}

void lv_port_disp_init(void)
{
    /* 字节交换：红蓝反转排查开关，见文件顶部 DISP_SWAP_BYTES */
    M5.Display.setSwapBytes(DISP_SWAP_BYTES ? true : false);

    /* 显示对象：468x468（用独立常量，绝不能用 LV_HOR_RES 宏，详见顶部注释） */
    lv_display_t * disp = lv_display_create(DISP_W, DISP_H);
    if (disp == NULL) {
        Serial.println("[boot] FATAL: lv_display_create returned NULL");
        return;
    }
    lv_display_set_default(disp);   /* 显式设为默认，随后 display 相关宏/对象才有归属 */
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);

    /* 整屏绘制缓冲：468*468*2 = 438,048 B，放 PSRAM（内部 SRAM 放不下整屏）。
     * 顺便释放掉旧的双 39 行内部 SRAM DMA 缓冲（约 73KB）。 */
    size_t fb_bytes = (size_t)DISP_W * DISP_H * sizeof(uint16_t);
    g_disp_buf = heap_caps_malloc(fb_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_disp_buf) {
        Serial.printf("[boot] FATAL: display buffer alloc %u failed\n", (unsigned)fb_bytes);
        return;
    }

    lv_display_set_buffers(disp, g_disp_buf, NULL, fb_bytes, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(disp, disp_flush_cb);

    Serial.printf("[boot] disp FULL mode, fb=%u bytes\n", (unsigned)fb_bytes);

    /* 无触摸期间黑底（AMOLED 真黑省电） */
    M5.Display.fillScreen(BLACK);
}
