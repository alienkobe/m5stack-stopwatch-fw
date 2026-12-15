/**
 * A 股实时行情卡（LVGL v9）—— 像素级 Canvas 渲染版
 *  1) 彻底弃用 lv_chart 绘图回调，改用 344x124 ARGB8888 lv_canvas（PSRAM 缓冲）
 *  2) Catmull-Rom 样条逐列计算折线高度（丝滑无拐角）
 *  3) 曲线正下方非线性指数透明度衰减，距底边 14px 前彻底归零（无硬边）
 *  4) 距离场抗锯齿红线（3.2px）+ 末端径向发光圆点
 *  5) 保留 ui_stock_set_data / 6 项毛玻璃浮层接口（Core 0 -> lv_async_call）
 * A 股习惯：涨红 #FF453A / 跌绿 #30D158
 */
#include "ui_stock.h"
#include "fonts/fonts.h"
#include <esp_heap_caps.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

static constexpr int CHART_W = 344;
static constexpr int CHART_H = 124;
static uint32_t * chart_buf = nullptr;
static lv_obj_t * chart_canvas = nullptr;

/* 规范色 */
static const lv_color_t C_BLACK  = lv_color_hex(0x000000);
static const lv_color_t C_WHITE  = lv_color_hex(0xFFFFFF);
static const lv_color_t C_MUTED  = lv_color_hex(0x8E8E93);
static const lv_color_t C_UP     = lv_color_hex(0xFF453A);  /* 涨：珊瑚红 */
static const lv_color_t C_DOWN   = lv_color_hex(0x30D158);  /* 跌：薄荷绿 */
static const lv_color_t C_PILL   = lv_color_hex(0x1C1C1E);
static const lv_color_t C_STROKE = lv_color_hex(0x2C2C2E);

static lv_obj_t * g_tile;
static lv_obj_t * lbl_name, * lbl_code, * lbl_price, * lbl_chg, * lbl_tri;
static lv_obj_t * badge;
static lv_obj_t * detail_box;
static lv_obj_t * detail_labels[6];
static lv_obj_t * pill_high, * pill_low, * pill_vol;
static bool g_up = true;

/* ---------- 数值格式化 ---------- */
/* 成交量：与设计稿一致只到「万」，去掉「手」——font_zh_16 未收录该字，
 * 旧版在真机上把「手」渲染成方块（真机图的「1.4万[」）。 */
static void fmt_volume(char * out, size_t n, long v) {
    if (v >= 10000) snprintf(out, n, "%.1f万", v / 10000.0f);
    else snprintf(out, n, "%ld", v);
}
static void fmt_amount(char * out, size_t n, float a) {
    if (a >= 1e8f) snprintf(out, n, "%.2f亿", a / 1e8f);
    else if (a >= 1e4f) snprintf(out, n, "%.0f万", a / 1e4f);
    else snprintf(out, n, "%.0f元", a);
}

/* Catmull-Rom 样条插值，生成设计图同款丝滑波浪曲线 */
static float catmull_rom(float p0, float p1, float p2, float p3, float t) {
    float t2 = t * t;
    float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) + (-p0 + p2) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

/* 像素级渲染分时曲线：
 *  A) 先降采样 + 3 点滑动平均，消除实盘高频尖刺（「心电图」）
 *  B) Y 轴上下各留 18% 安全空白，防削顶/断渐变
 *  C) 昨收虚线改用亮灰 #636366，并放在渐变填充之后绘制，确保 AMOLED 上可见
 *  D) 涨跌配色支持三态：1=涨(红) / -1=跌(绿) / 0=平盘(灰)
 */
static void render_stock_canvas(const float * raw_pts, int raw_count, float prev_close, int trend_dir) {
    if (!chart_buf || raw_count < 2) return;
    memset(chart_buf, 0, CHART_W * CHART_H * sizeof(uint32_t));

    /* A. 降采样至最多 28 点并做 3 点滑动平均，保留首尾真实价格 */
    constexpr int MAX_SMOOTH = 28;
    float pts[MAX_SMOOTH];
    int count = 0;
    if (raw_count <= MAX_SMOOTH) {
        count = raw_count;
        for (int i = 0; i < count; i++) pts[i] = raw_pts[i];
    } else {
        count = MAX_SMOOTH;
        for (int i = 0; i < count; i++) {
            int idx = (int)((float)i / (count - 1) * (raw_count - 1));
            pts[i] = raw_pts[idx];
        }
    }
    float filtered[MAX_SMOOTH];
    filtered[0] = pts[0];
    filtered[count - 1] = pts[count - 1];
    for (int i = 1; i < count - 1; i++) {
        filtered[i] = 0.25f * pts[i - 1] + 0.50f * pts[i] + 0.25f * pts[i + 1];
    }

    /* D. 分时曲线配色：涨红 #FF453A / 跌绿 #30D158；
     *    平盘（trend_dir==0）只有涨跌胶囊/箭头走中性灰，曲线保持红色，
     *    避免整页发灰的观感（用户确认方案）。 */
    const int curve_dir = (trend_dir == 0) ? 1 : trend_dir;
    uint8_t tr = (curve_dir > 0) ? 0xFF : 0x30;
    uint8_t tg = (curve_dir > 0) ? 0x45 : 0xD1;
    uint8_t tb = (curve_dir > 0) ? 0x3A : 0x58;

    /* B. 极值统计并上下各扩 18% 安全留白，防止撞顶削平 / 触底断渐变 */
    float min_v = prev_close, max_v = prev_close;
    for (int i = 0; i < count; i++) {
        if (filtered[i] < min_v) min_v = filtered[i];
        if (filtered[i] > max_v) max_v = filtered[i];
    }
    float span = LV_MAX(0.02f, max_v - min_v);
    min_v -= span * 0.18f;
    max_v += span * 0.18f;
    span = max_v - min_v;

    const int pad_x = 16;
    const int top_y = 14;
    const int bot_y = CHART_H - 14; /* 留出 14px 底部安全衰减区，绝不出现硬边 */
    const int plot_w = CHART_W - pad_x * 2;
    const int plot_h = bot_y - top_y;

    auto val_to_y = [&](float v) -> float {
        return bot_y - ((v - min_v) / span) * plot_h;
    };

    /* 预计算每一列 X 的平滑曲线 Y 坐标（Catmull-Rom 插值）
     * 344*4B ≈ 1.38KB，放 static 避免占用任务栈（单线程渲染，无重入问题） */
    static float y_curve[CHART_W];
    for (int i = 0; i < plot_w; i++) {
        float u = (float)i / (plot_w - 1) * (count - 1);
        int idx = (int)floorf(u);
        float t = u - idx;
        int i0 = LV_MAX(0, idx - 1);
        int i1 = idx;
        int i2 = LV_MIN(count - 1, idx + 1);
        int i3 = LV_MIN(count - 1, idx + 2);
        y_curve[pad_x + i] = val_to_y(catmull_rom(filtered[i0], filtered[i1], filtered[i2], filtered[i3], t));
    }

    /* C1. 先画曲线下方的指数渐隐填充 */
    for (int x = pad_x; x < pad_x + plot_w; x++) {
        float yc = y_curve[x];
        int y_start = (int)floorf(yc);
        if (y_start < 0) y_start = 0;           /* 样条过冲保护，防越界写 */
        if (y_start >= CHART_H) continue;
        float fade_len = LV_MAX(14.0f, (float)(bot_y - y_start));
        for (int y = y_start; y < bot_y; y++) {
            float t = (y - yc) / fade_len;
            if (t < 0.0f) continue;
            uint8_t a = (uint8_t)(115.0f * powf(1.0f - t, 1.75f));
            if (a > 0) {
                chart_buf[y * CHART_W + x] = ((uint32_t)a << 24) | (tr << 16) | (tg << 8) | tb;
            }
        }
    }

    /* C2. 再叠加高可见度昨收基准虚线（#636366 / alpha 210），不被渐变淹没 */
    int y_ref = (int)roundf(val_to_y(prev_close));
    if (y_ref >= top_y && y_ref <= bot_y) {
        for (int x = pad_x; x < pad_x + plot_w; x++) {
            if (((x - pad_x) % 10) < 5) {
                chart_buf[y_ref * CHART_W + x] = (210U << 24) | (0x63 << 16) | (0x63 << 8) | 0x66;
            }
        }
    }

    /* C3. 抗锯齿主曲线（线宽 ~3.2px） */
    for (int x = pad_x; x < pad_x + plot_w; x++) {
        float yc = y_curve[x];
        float slope = (x > pad_x) ? (yc - y_curve[x - 1]) : 0.0f;
        float norm = sqrtf(1.0f + slope * slope);
        int y0 = LV_MAX(0, (int)floorf(yc - 3.0f));
        int y1 = LV_MIN(CHART_H - 1, (int)ceilf(yc + 3.0f));
        for (int y = y0; y <= y1; y++) {
            float d = fabsf(y - yc) / norm;
            if (d < 1.65f) {
                uint8_t a = (uint8_t)(LV_CLAMP(0.0f, 1.65f - d, 1.0f) * 255.0f);
                uint32_t dst = chart_buf[y * CHART_W + x];
                uint8_t out_a = LV_MAX(a, (uint8_t)((dst >> 24) & 0xFF));
                chart_buf[y * CHART_W + x] = ((uint32_t)out_a << 24) | (tr << 16) | (tg << 8) | tb;
            }
        }
    }

    /* C4. 末端高亮发光圆点 */
    float end_x = (float)(pad_x + plot_w - 1);
    float end_y = y_curve[pad_x + plot_w - 1];
    for (int dy = -15; dy <= 15; dy++) {
        for (int dx = -15; dx <= 15; dx++) {
            int px = (int)roundf(end_x) + dx;
            int py = (int)roundf(end_y) + dy;
            if (px < 0 || px >= CHART_W || py < 0 || py >= CHART_H) continue;
            float r = sqrtf((float)(dx * dx + dy * dy));
            uint8_t a = 0;
            if (r <= 5.2f) {
                a = 255;
            } else if (r <= 15.0f) {
                a = (uint8_t)(165.0f * powf(1.0f - (r - 5.2f) / 9.8f, 2.0f));
            }
            if (a > 0) {
                uint32_t dst = chart_buf[py * CHART_W + px];
                if (a >= (uint8_t)((dst >> 24) & 0xFF)) {
                    chart_buf[py * CHART_W + px] = ((uint32_t)a << 24) | (tr << 16) | (tg << 8) | tb;
                }
            }
        }
    }

    if (chart_canvas) lv_obj_invalidate(chart_canvas);
}

/* ---------- 底部紧凑小胶囊（98px + 16px 字 + 左右 6px 内边距，杜绝溢出） ---------- */
static lv_obj_t * create_stat_pill(lv_obj_t * parent, const char * title, const char * val,
                                   lv_obj_t ** val_out)
{
    lv_obj_t * pill = lv_obj_create(parent);
    lv_obj_remove_style_all(pill);
    lv_obj_set_size(pill, 98, 36);
    lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(pill, C_PILL, 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(pill, 1, 0);
    lv_obj_set_style_border_color(pill, C_STROKE, 0);
    lv_obj_set_style_border_opa(pill, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(pill, 6, 0);          /* 左右内边距，文字不贴边 */
    lv_obj_set_style_pad_ver(pill, 0, 0);
    lv_obj_set_flex_flow(pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(pill, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t * l_t = lv_label_create(pill);
    lv_obj_set_width(l_t, LV_SIZE_CONTENT);
    lv_label_set_text(l_t, title);
    lv_obj_set_style_text_font(l_t, &font_zh_16, 0);
    lv_obj_set_style_text_color(l_t, C_MUTED, 0);

    lv_obj_t * l_v = lv_label_create(pill);
    lv_obj_set_width(l_v, LV_SIZE_CONTENT);
    lv_label_set_text(l_v, val);
    lv_obj_set_style_text_font(l_v, &font_zh_16, 0);
    lv_obj_set_style_text_color(l_v, C_WHITE, 0);
    lv_obj_set_style_pad_left(l_v, 4, 0);

    if (val_out) *val_out = l_v;
    return pill;
}

/* ---------- 6 项毛玻璃浮层 ---------- */
static void build_detail(lv_obj_t * parent)
{
    detail_box = lv_obj_create(parent);
    lv_obj_set_size(detail_box, 264, 208); /* 3 行 x 54px + 间距 + 内边距，避免第 3 行被裁切 */
    lv_obj_center(detail_box);
    lv_obj_set_style_bg_color(detail_box, lv_color_hex(0x1C1C1E), 0);
    lv_obj_set_style_bg_opa(detail_box, 224, 0);
    lv_obj_set_style_border_width(detail_box, 1, 0);
    lv_obj_set_style_border_color(detail_box, C_STROKE, 0);
    lv_obj_set_style_radius(detail_box, 20, 0);
    lv_obj_set_style_pad_all(detail_box, 12, 0);
    lv_obj_set_style_pad_row(detail_box, 8, 0);
    lv_obj_set_style_pad_column(detail_box, 8, 0);
    lv_obj_set_flex_flow(detail_box, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(detail_box, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_flag(detail_box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(detail_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(detail_box, [](lv_event_t * e) {
        if (lv_event_get_code(e) == LV_EVENT_CLICKED) ui_stock_show_detail(false);
    }, LV_EVENT_CLICKED, nullptr);

    const char * labels[6] = {"今开", "昨收", "最高", "最低", "成交量", "成交额"};
    for (int i = 0; i < 6; ++i) {
        lv_obj_t * cell = lv_obj_create(detail_box);
        lv_obj_set_size(cell, 114, 54);
        lv_obj_remove_style_all(cell);
        lv_obj_set_style_pad_all(cell, 4, 0);
        lv_obj_t * t = lv_label_create(cell);
        lv_label_set_text(t, labels[i]);
        lv_obj_set_style_text_font(t, &font_zh_19, 0);
        lv_obj_set_style_text_color(t, C_MUTED, 0);
        lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);
        detail_labels[i] = lv_label_create(cell);
        lv_label_set_text(detail_labels[i], "-");
        lv_obj_set_style_text_font(detail_labels[i], &font_ui_22, 0);
        lv_obj_set_style_text_color(detail_labels[i], C_WHITE, 0);
        lv_obj_align(detail_labels[i], LV_ALIGN_BOTTOM_LEFT, 0, 0);
    }
}

static void canvas_click_cb(lv_event_t * e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED || !detail_box) return;
    ui_stock_show_detail(lv_obj_has_flag(detail_box, LV_OBJ_FLAG_HIDDEN));
}

lv_obj_t * ui_stock_create(lv_obj_t * parent)
{
    g_tile = parent;
    lv_obj_set_style_bg_color(parent, C_BLACK, 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_remove_flag(parent, LV_OBJ_FLAG_SCROLLABLE);

    /* 1. 股票名称与代码 */
    lbl_name = lv_label_create(parent);
    lv_label_set_text(lbl_name, "示例股票");
    lv_obj_set_style_text_font(lbl_name, &font_zh_30, 0);
    lv_obj_set_style_text_color(lbl_name, C_WHITE, 0);
    lv_obj_align(lbl_name, LV_ALIGN_TOP_MID, 0, 48);

    lbl_code = lv_label_create(parent);
    lv_label_set_text(lbl_code, "000001.SZ");
    lv_obj_set_style_text_font(lbl_code, &font_ui_17, 0);
    lv_obj_set_style_text_color(lbl_code, C_MUTED, 0);
    lv_obj_align(lbl_code, LV_ALIGN_TOP_MID, 0, 84);

    /* 2. 74px 圆体现价 */
    lbl_price = lv_label_create(parent);
    lv_label_set_text(lbl_price, "10.68");
    lv_obj_set_style_text_font(lbl_price, &font_num_74, 0);
    lv_obj_set_style_text_color(lbl_price, C_WHITE, 0);
    lv_obj_align(lbl_price, LV_ALIGN_TOP_MID, 0, 108);

    /* 3. 涨跌幅胶囊 */
    badge = lv_obj_create(parent);
    lv_obj_set_size(badge, 200, 34);
    lv_obj_align(badge, LV_ALIGN_TOP_MID, 0, 186);
    lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
    /* 默认「涨」态外观：纯红填充胶囊 + 白字（与 ui_stock_set_data 保持一致，避免启动瞬间闪错色） */
    lv_obj_set_style_bg_color(badge, C_UP, 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(badge, 0, 0);
    lv_obj_set_style_border_color(badge, C_UP, 0);
    lv_obj_set_style_border_opa(badge, LV_OPA_COVER, 0);
    lv_obj_remove_flag(badge, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(badge, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(badge, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    /* 三角与涨跌幅分开：▲/▼ 用 16px 小号字体，高度不超过 +0.09 */
    lbl_tri = lv_label_create(badge);
    lv_label_set_text(lbl_tri, "▲");
    lv_obj_set_style_text_font(lbl_tri, &font_tri_16, 0);
    lv_obj_set_style_text_color(lbl_tri, C_WHITE, 0);
    lv_obj_set_style_pad_right(lbl_tri, 3, 0);

    lbl_chg = lv_label_create(badge);
    lv_label_set_text(lbl_chg, "+0.09  +0.85%");
    lv_obj_set_style_text_font(lbl_chg, &font_ui_22, 0);
    lv_obj_set_style_text_color(lbl_chg, C_WHITE, 0);

    /* 4. 独立 ARGB8888 Canvas 分时图（放入 PSRAM，失败则回退内部 RAM；都失败则跳过，避免空指针崩溃） */
    if (!chart_buf) {
        chart_buf = (uint32_t *)heap_caps_malloc(CHART_W * CHART_H * sizeof(uint32_t),
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!chart_buf) chart_buf = (uint32_t *)heap_caps_malloc(CHART_W * CHART_H * sizeof(uint32_t),
                                                                 MALLOC_CAP_8BIT);
    }
    if (chart_buf) {
        chart_canvas = lv_canvas_create(parent);
        lv_obj_remove_style_all(chart_canvas);
        lv_obj_set_style_bg_opa(chart_canvas, LV_OPA_TRANSP, 0);   /* 防止画布控件自带底色框 */
        lv_canvas_set_buffer(chart_canvas, chart_buf, CHART_W, CHART_H, LV_COLOR_FORMAT_ARGB8888);
        lv_obj_align(chart_canvas, LV_ALIGN_TOP_MID, 0, 234);
        lv_obj_add_event_cb(chart_canvas, canvas_click_cb, LV_EVENT_CLICKED, nullptr);
    }

    const float demo_pts[16] = {
        10.56f, 10.56f, 10.58f, 10.61f, 10.60f, 10.63f, 10.63f, 10.62f,
        10.65f, 10.66f, 10.65f, 10.66f, 10.67f, 10.66f, 10.67f, 10.68f
    };
    render_stock_canvas(demo_pts, 16, 10.59f, 1);

    /* 5. 底部三列胶囊（上移至 -66，避开圆形表圈边缘阴影；容器加宽容纳 3×98） */
    lv_obj_t * row_stats = lv_obj_create(parent);
    lv_obj_remove_style_all(row_stats);
    lv_obj_set_size(row_stats, 318, 40);
    lv_obj_set_flex_flow(row_stats, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row_stats, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(row_stats, LV_ALIGN_BOTTOM_MID, 0, -66);

    create_stat_pill(row_stats, "高", "10.74", &pill_high);
    create_stat_pill(row_stats, "低", "10.54", &pill_low);
    create_stat_pill(row_stats, "量", "2.0万", &pill_vol);

    build_detail(parent);
    return parent;
}

void ui_stock_set_data(const StockView * s)
{
    if (!s || !lbl_name) return;

    /* 三态判定：fabs(change)<0.0001 视为平盘 —— 去掉箭头、中性灰，绝不误显红色▲ */
    const bool is_flat = (fabsf(s->change) < 0.0001f);
    const int  trend_dir = is_flat ? 0 : (s->change > 0 ? 1 : -1);
    g_up = (trend_dir >= 0); /* 兼容旧字段：平盘归入非跌，仅用于无关紧要的兜底 */

    lv_color_t trend = is_flat ? C_MUTED : C_WHITE;   /* 红/绿填充胶囊上使用白字，保证对比度 */
    /* 胶囊：涨=纯红填充(0xFF453A) / 跌=薄荷绿填充(0x30D158) / 平盘=中性灰(0x1C1C1E)，无描边 */
    lv_color_t badge_bg = is_flat ? lv_color_hex(0x1C1C1E)
                                  : (trend_dir > 0 ? C_UP : C_DOWN);
    lv_color_t badge_bd = is_flat ? C_STROKE : badge_bg;

    if (s->name && s->name[0]) lv_label_set_text(lbl_name, s->name);

    /* 代码后缀：已带后缀则原样显示；6/9/5 开头沪市 .SH，0/1/2/3 开头深市 .SZ */
    char code_buf[20];
    const char * code = s->code ? s->code : "";
    if (strchr(code, '.')) {
        snprintf(code_buf, sizeof(code_buf), "%s", code);
    } else if (code[0] == '6' || code[0] == '9' || code[0] == '5') {
        snprintf(code_buf, sizeof(code_buf), "%s.SH", code);
    } else {
        snprintf(code_buf, sizeof(code_buf), "%s.SZ", code);
    }
    lv_label_set_text(lbl_code, code_buf);

    char buf[40];
    snprintf(buf, sizeof(buf), "%.2f", s->price);
    lv_label_set_text(lbl_price, buf);

    /* 箭头：涨▲ / 跌▼ / 平盘隐藏（空串，不占宽度） */
    lv_label_set_text(lbl_tri, is_flat ? "" : (trend_dir > 0 ? "▲" : "▼"));
    /* 平盘固定显示无符号 0.00 0.00%，涨跌才带 +/- 号 */
    if (is_flat) snprintf(buf, sizeof(buf), "0.00  0.00%%");
    else         snprintf(buf, sizeof(buf), "%+.2f  %+.2f%%", s->change, s->change_pct);
    lv_label_set_text(lbl_chg, buf);

    lv_obj_set_style_text_color(lbl_tri, trend, 0);
    lv_obj_set_style_text_color(lbl_chg, trend, 0);
    lv_obj_set_style_bg_color(badge, badge_bg, 0);
    lv_obj_set_style_border_color(badge, badge_bd, 0);

    snprintf(buf, sizeof(buf), "%.2f", s->high);   lv_label_set_text(pill_high, buf);
    snprintf(buf, sizeof(buf), "%.2f", s->low);    lv_label_set_text(pill_low, buf);
    fmt_volume(buf, sizeof(buf), s->volume);        lv_label_set_text(pill_vol, buf);

    /* 分时数据：桥端最多返回 60 点，这里最多取 64 点全部送入 Canvas（不再截断到前 24 点），
     * 保证曲线末端与最新价一致；无分时数据时用 现价/昨收 画一条两点的平直线兜底。 */
    float prev = s->prev_close > 0.0f ? s->prev_close : s->price;
    if (s->points && s->point_count > 1) {
        float src[64];
        int n = s->point_count > 64 ? 64 : s->point_count;
        for (int i = 0; i < n; ++i) src[i] = s->points[i];
        render_stock_canvas(src, n, prev, trend_dir);
    } else if (s->price > 0.0f) {
        float flat[2] = { prev > 0.0f ? prev : s->price, s->price };
        render_stock_canvas(flat, 2, prev, trend_dir);
    }

    /* 浮层 6 项 */
    char v[32];
    snprintf(v, sizeof(v), "%.2f", s->open);       lv_label_set_text(detail_labels[0], v);
    snprintf(v, sizeof(v), "%.2f", s->prev_close); lv_label_set_text(detail_labels[1], v);
    snprintf(v, sizeof(v), "%.2f", s->high);       lv_label_set_text(detail_labels[2], v);
    snprintf(v, sizeof(v), "%.2f", s->low);        lv_label_set_text(detail_labels[3], v);
    fmt_volume(v, sizeof(v), s->volume);           lv_label_set_text(detail_labels[4], v);
    fmt_amount(v, sizeof(v), s->amount);           lv_label_set_text(detail_labels[5], v);
}

void ui_stock_show_detail(bool show)
{
    if (!detail_box) return;
    if (show) lv_obj_remove_flag(detail_box, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(detail_box, LV_OBJ_FLAG_HIDDEN);
}

bool ui_stock_detail_is_visible(void)
{
    return detail_box && !lv_obj_has_flag(detail_box, LV_OBJ_FLAG_HIDDEN);
}
