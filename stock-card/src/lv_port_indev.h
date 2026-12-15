/* LVGL v9 <-> M5GFX 触控桥接 */
#ifndef LV_PORT_INDEV_H
#define LV_PORT_INDEV_H

#include <lvgl.h>

/* 创建并返回触控 indev（供 scroll_limit / scroll_throw 调校） */
lv_indev_t * lv_port_indev_init(void);

#endif
