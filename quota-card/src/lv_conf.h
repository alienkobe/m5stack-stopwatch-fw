/**
 * lv_conf.h — M5Stack StopWatch (C152) · LVGL v9 配置
 * 屏幕：1.75" 圆形 AMOLED 466x466（实测 468x468），376 PPI
 * 关键：LV_COLOR_DEPTH=16 (RGB565) / LV_DPI_DEF=376 / CLIB malloc（ESP32 自动走 PSRAM）
 */
#ifndef LV_CONF_H
#define LV_CONF_H

#include <stdint.h>

/*==== 颜色与 DPI ====*/
#define LV_COLOR_DEPTH 16
#define LV_COLOR_16_SWAP 0
#define LV_DPI_DEF 376

/*==== 内存分配：CLIB（ESP32 Arduino/IDF 下 malloc 自动使用 8MB PSRAM） ====*/
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

/*==== 日志 ====*/
#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 1

/*==== 特性开关 ====*/
#define LV_USE_DRAW_SW 1
#define LV_USE_GPU 0
#define LV_USE_PERF_MONITOR 0
#define LV_USE_MEM_MONITOR 0
#define LV_USE_ANIMIMG 1
#define LV_USE_ARC 1
#define LV_USE_BAR 1
#define LV_USE_BTN 1
#define LV_USE_BTNMATRIX 0
#define LV_USE_CANVAS 1
#define LV_USE_CHART 1
#define LV_USE_DROPDOWN 1
#define LV_USE_IMAGE 1
#define LV_USE_LABEL 1
#define LV_LABEL_TEXT_SELECTION 0
#define LV_USE_LINE 1
#define LV_USE_ROLLER 0
#define LV_USE_SLIDER 1
#define LV_USE_SPAN 1
#define LV_USE_SPINBOX 0
#define LV_USE_SWITCH 0
#define LV_USE_TEXTAREA 0
#define LV_USE_TABLE 0
#define LV_USE_TILEVIEW 1
#define LV_USE_TABVIEW 1
#define LV_USE_MSGBOX 0
#define LV_USE_WIN 0
#define LV_USE_MENU 0
#define LV_USE_OBSERVER 1
#define LV_USE_SNAPSHOT 0

/*==== 文本 ====*/
#define LV_TXT_ENC LV_TXT_ENC_UTF8
#define LV_TXT_BREAK_CHARS " ,.;:-_"
#define LV_USE_BIDI 0
#define LV_USE_ARABIC_PERSIAN_CHARS 0

/*==== 字体 ====*/
#define LV_FONT_DEFAULT &lv_font_montserrat_14
#define LV_FONT_FMT_TXT_LARGE 0
#define LV_USE_FONT_COMPRESSED 0
#define LV_USE_FONT_SUBPX 0
#define LV_USE_FONT_PLACEHOLDER 1

/*==== 渲染：抗锯齿相关 ====*/
#define LV_DRAW_BUF_STRIDE_ALIGN 1
#define LV_DRAW_BUF_ALIGN 4
#define LV_ANTIALIAS 1
#define LV_USE_OUTLINE 1
#define LV_USE_SHADOW 1
#define LV_USE_BLEND_MODES 1
#define LV_USE_GRADIENT 1
#define LV_USE_DRAW_TASK_EVENTS 1

/*==== 主题 ====*/
#define LV_USE_THEME_DEFAULT 1
#define LV_THEME_DEFAULT_DARK 1
#define LV_THEME_DEFAULT_GROW 0
#define LV_THEME_DEFAULT_TRANSITION_TIME 0

/*==== 输入设备 ====*/
#define LV_USE_INDEV 1
#define LV_USE_POINTER 1
#define LV_USE_KEYBOARD 0
#define LV_USE_ENCODER 0
#define LV_INDEV_DEF_READ_PERIOD 25

/*==== 显示 ====*/
#define LV_USE_DISPLAY 1
#define LV_DISPLAY_DEF_REFR_PERIOD 16   /* ~60fps */
#define LV_DISPLAY_DEF_DPI LV_DPI_DEF

/*==== 图片解码器（本工程不用图片，logo 用矢量/label 近似） ====*/
#define LV_USE_LFS 0
#define LV_USE_SJPG 0
#define LV_USE_PNG 0
#define LV_USE_BMP 0

/*==== 内置字体：只留默认小字，其余用自定义 bpp4 字库 ====*/
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 0
#define LV_FONT_MONTSERRAT_18 0
#define LV_FONT_MONTSERRAT_20 0
#define LV_FONT_MONTSERRAT_22 0
#define LV_FONT_MONTSERRAT_24 0
#define LV_FONT_MONTSERRAT_28 0
#define LV_FONT_MONTSERRAT_30 0
#define LV_FONT_MONTSERRAT_32 0
#define LV_FONT_MONTSERRAT_40 0
#define LV_FONT_MONTSERRAT_48 0
#define LV_FONT_MONTSERRAT_72 0

/*==== 断言 ====*/
#define LV_USE_ASSERT_NULL 0
#define LV_USE_ASSERT_MALLOC 0
#define LV_USE_ASSERT_STYLE 0
#define LV_USE_ASSERT_MEM_INTEGRITY 0
#define LV_USE_ASSERT_OBJ 0

#endif /*LV_CONF_H*/
