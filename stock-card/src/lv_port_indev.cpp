/**
 * LVGL v9 <-> M5Stack StopWatch 触控桥接（CST820B via M5Unified）
 * 左右滑动切卡由 tileview 负责；股票页单击弹浮层在 UI 事件中处理。
 */
#include "lv_port_indev.h"
#include <M5Unified.h>

static void touch_read_cb(lv_indev_t * indev, lv_indev_data_t * data)
{
    (void)indev;
    static int16_t last_x = 0, last_y = 0;
    auto t = M5.Touch.getDetail();

    if (t.isPressed() /* 手指按下/保持 */) {
        data->state = LV_INDEV_STATE_PRESSED;
        last_x = (int16_t)t.x;
        last_y = (int16_t)t.y;
        data->point.x = last_x;
        data->point.y = last_y;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
        data->point.x = last_x;
        data->point.y = last_y;
    }
}

lv_indev_t * lv_port_indev_init(void)
{
    lv_indev_t * indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, touch_read_cb);
    return indev;
}
