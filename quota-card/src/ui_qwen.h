/* Qwen Token Plan 额度卡 UI（LVGL v9） */
#ifndef UI_QWEN_H
#define UI_QWEN_H

#include <lvgl.h>

/* 创建额度卡，返回容器（放进 tileview 的一个 tile） */
lv_obj_t * ui_qwen_create(lv_obj_t * parent);

/* 更新数据：pct_x100=剩余百分比*100（如 4471=44.71%），remain/total 为 Credits */
void ui_qwen_set_data(int32_t pct_x100, int32_t remain, int32_t total, int days_left);

/* 带缓动更新进度环（Apple Watch 招牌动效） */
void ui_qwen_set_quota_anim(int32_t new_val_x100);

#endif
