/* 字体声明：全部由 lv_font_conv --bpp 4 生成（16 级灰度抗锯齿，视网膜清晰） */
#ifndef FONTS_H
#define FONTS_H

#include <lvgl.h>

/* ===== 新版：统一圆体粗体（SF Compact Rounded Bold）+ 阿里妈妈中文 Medium/Bold ===== */
LV_FONT_DECLARE(font_num_92);   /* 92px 圆体主数字（Qwen） */
LV_FONT_DECLARE(font_pct_32);   /* 32px 圆体百分号 */
LV_FONT_DECLARE(font_num_74);   /* 74px 圆体现价（Stock） */
LV_FONT_DECLARE(font_ui_22);    /* 22px 圆体英文/数字（胶囊/涨跌幅） */
LV_FONT_DECLARE(font_ui_17);    /* 17px 圆体英文/数字（QWEN PLAN / 股票代码） */
LV_FONT_DECLARE(font_tri_16);   /* 16px 圆体 ▲▼ 小三角 */
LV_FONT_DECLARE(font_zh_30);    /* 30px 中文粗体（股票名） */
LV_FONT_DECLARE(font_zh_19);    /* 19px 中文 Medium（胶囊+重置+高低量等） */
LV_FONT_DECLARE(font_zh_16);    /* 16px 中文 Medium（股票底部三胶囊，防溢出） */

/* ===== 旧版保留：兼容其它未改动代码 ===== */
LV_FONT_DECLARE(font_num_104);  /* 104px 圆体主数字（旧） */
LV_FONT_DECLARE(font_num_96);   /* SF Compact Rounded Bold 96px Qwen 主数字 */
LV_FONT_DECLARE(font_num_68);   /* SF Compact Rounded Bold 68px 股票现价 */
LV_FONT_DECLARE(font_pct_32);   /* 32px '%' */
LV_FONT_DECLARE(font_num_86);   /* 苹方 Semibold 86px（旧版） */
LV_FONT_DECLARE(font_num_72);   /* 苹方 Semibold 72px（旧版） */
LV_FONT_DECLARE(font_ui_20);    /* 苹方 Semibold 20px */
LV_FONT_DECLARE(font_zh_28);    /* 苹方 Medium 28px */
LV_FONT_DECLARE(font_zh_18);    /* 苹方 Medium 18px */

#endif
