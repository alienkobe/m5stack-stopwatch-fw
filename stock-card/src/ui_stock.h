/* A 股行情卡 UI（LVGL v9） */
#ifndef UI_STOCK_H
#define UI_STOCK_H

#include <lvgl.h>

struct StockView {
    const char * name;
    const char * code;      /* 如 "000001" */
    float price;
    float change;
    float change_pct;
    float open, high, low, prev_close;
    long  volume;           /* 手 */
    float amount;           /* 元 */
    const float * points;   /* 分时序列 */
    int   point_count;
};

/* 创建股票卡，返回容器 */
lv_obj_t * ui_stock_create(lv_obj_t * parent);

/* 更新行情数据（内部重绘折线/渐变/胶囊/浮层数值） */
void ui_stock_set_data(const StockView * s);

/* 弹出/隐藏 6 项数据毛玻璃浮层 */
void ui_stock_show_detail(bool show);
bool ui_stock_detail_is_visible(void);

#endif
