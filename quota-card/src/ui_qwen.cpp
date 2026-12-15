/**
 * Qwen Token Plan 额度卡（LVGL v9）
 *  - 448x448 ARGB8888 lv_canvas 距离场渲染整个圆环（底轨 + 渐变弧 + 两端半圆盖同一坐标系相切，零接缝）
 *  - 不再使用 lv_arc / ring_grad / cap_start / cap_end 拼接
 *  - 官方 qwen-color.svg 渲染的抗锯齿 Logo
 *  - 保留 <15% 低额告警与 ui_qwen_set_data / ui_qwen_set_quota_anim 接口
 */
#include "ui_qwen.h"
#include "fonts/fonts.h"
#include <esp_heap_caps.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

LV_IMAGE_DECLARE(qwen_logo);

static constexpr int RING_SIZE = 448;

static uint32_t * ring_buf = nullptr;
static lv_obj_t * ring_canvas = nullptr;
static lv_obj_t * lbl_pct_val = nullptr;
static lv_obj_t * lbl_used = nullptr;
static lv_obj_t * lbl_total = nullptr;
static lv_obj_t * lbl_reset = nullptr;
static float current_pct = 44.71f;   /* 当前屏幕上的百分比（动画驱动） */
static int32_t g_target_x100 = 4471; /* 数据目标值（pct*100） */
static bool  g_animating = false;

/* 低额阈值：剩余额度 < 15% 时前景转为 #FF453A */
#define QWEN_LOW_THRESHOLD_PCT 15.0f

static const lv_color_t C_BLACK  = lv_color_hex(0x000000);
static const lv_color_t C_MUTED  = lv_color_hex(0x8E8E93);
static const lv_color_t C_WHITE  = lv_color_hex(0xFFFFFF);
static const lv_color_t C_GREY   = lv_color_hex(0x6E6E73);
static const lv_color_t C_PILL   = lv_color_hex(0x1C1C1E);
static const lv_color_t C_STROKE = lv_color_hex(0x2C2C2E);

/* 像素级渲染无接缝圆环（深蓝底轨 + 青蓝到电光蓝渐变弧 + 精确相切半圆端盖）
 * 低额告警时前景统一转为 #FF453A。 */
static void render_quota_ring(float pct)
{
    if (!ring_buf) return;
    memset(ring_buf, 0, RING_SIZE * RING_SIZE * sizeof(uint32_t));

    const float cx     = (RING_SIZE - 1) * 0.5f; /* 223.5 */
    const float cy     = (RING_SIZE - 1) * 0.5f;
    const float r_mid  = 206.0f;                 /* 中心半径 */
    const float half_w = 17.0f;                  /* 线宽 34px -> 半宽 17px（外径 223，内径 189） */
    const float r_min  = r_mid - half_w - 1.5f;
    const float r_max  = r_mid + half_w + 1.5f;
    const float two_pi = 6.283185307f;

    if (pct < 0.0f) pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    float ratio = pct / 100.0f;
    float sweep = ratio * two_pi;

    /* 起点 (12 点钟) 与终点圆盖中心坐标（与轨道中心线严格重合） */
    const float sx = cx;
    const float sy = cy - r_mid;
    const float ex = cx + r_mid * sinf(sweep);
    const float ey = cy - r_mid * cosf(sweep);

    /* 底轨颜色 #0D1F33 */
    const float bg_r = 13.0f, bg_g = 31.0f, bg_b = 51.0f;

    /* 低额判定跟随“当前渲染值”，动画跨越 15% 时会自然过渡为红色 */
    const bool low = (pct < QWEN_LOW_THRESHOLD_PCT);
    /* 前景渐变：#32ADE6 (50,173,230) -> #0A84FF (10,132,255)；低额 #FF453A */
    const float c0_r = low ? 255.0f : 50.0f;
    const float c0_g = low ? 69.0f  : 173.0f;
    const float c0_b = low ? 58.0f  : 230.0f;
    const float c1_r = low ? 255.0f : 10.0f;
    const float c1_g = low ? 69.0f  : 132.0f;
    const float c1_b = low ? 58.0f  : 255.0f;

    for (int y = 0; y < RING_SIZE; y++) {
        float dy = y - cy;
        for (int x = 0; x < RING_SIZE; x++) {
            float dx = x - cx;
            float dist = sqrtf(dx * dx + dy * dy);
            if (dist < r_min || dist > r_max) continue;

            /* 1. 深蓝底轨抗锯齿覆盖率 */
            float d_ring = fabsf(dist - r_mid);
            float bg_cov = LV_CLAMP(0.0f, half_w + 0.75f - d_ring, 1.0f);
            if (bg_cov <= 0.0f) continue;

            /* 2. 前景进度弧与两端半圆盖覆盖率 */
            float fg_cov = 0.0f;
            float t_grad = 0.0f;

            if (ratio >= 0.9999f) {
                fg_cov = bg_cov;
                float theta = atan2f(dx, -dy);
                if (theta < 0.0f) theta += two_pi;
                t_grad = theta / two_pi;
            } else if (ratio > 0.0001f) {
                float theta = atan2f(dx, -dy); /* 12 点钟为 0，顺时针 [0, 2pi) */
                if (theta < 0.0f) theta += two_pi;

                float in_arc = (theta <= sweep) ? bg_cov : 0.0f;

                float d_start = hypotf(x - sx, y - sy);
                float cap_s = LV_CLAMP(0.0f, half_w + 0.75f - d_start, 1.0f);

                float d_end = hypotf(x - ex, y - ey);
                float cap_e = LV_CLAMP(0.0f, half_w + 0.75f - d_end, 1.0f);

                fg_cov = fmaxf(in_arc, fmaxf(cap_s, cap_e));

                /* 沿已填充弧段映射渐变，确保两端半圆盖颜色与弧身 100% 连续无接缝 */
                if (theta <= sweep) {
                    t_grad = theta / sweep;
                } else {
                    t_grad = (d_end < d_start) ? 1.0f : 0.0f;
                }
            }

            float fg_r = c0_r + (c1_r - c0_r) * t_grad;
            float fg_g = c0_g + (c1_g - c0_g) * t_grad;
            float fg_b = c0_b + (c1_b - c0_b) * t_grad;

            /* Porter-Duff source-over 混合：前景蓝环叠加在深蓝底轨上 */
            float a_out = fg_cov + bg_cov * (1.0f - fg_cov);
            if (a_out > 0.001f) {
                float inv_a = 1.0f / a_out;
                uint8_t r = (uint8_t)LV_CLAMP(0.0f, (fg_r * fg_cov + bg_r * bg_cov * (1.0f - fg_cov)) * inv_a, 255.0f);
                uint8_t g = (uint8_t)LV_CLAMP(0.0f, (fg_g * fg_cov + bg_g * bg_cov * (1.0f - fg_cov)) * inv_a, 255.0f);
                uint8_t b = (uint8_t)LV_CLAMP(0.0f, (fg_b * fg_cov + bg_b * bg_cov * (1.0f - fg_cov)) * inv_a, 255.0f);
                uint8_t a = (uint8_t)LV_CLAMP(0.0f, a_out * 255.0f, 255.0f);
                /* LVGL ARGB8888 小端序：bit24=A, bit16=R, bit8=G, bit0=B */
                ring_buf[y * RING_SIZE + x] = ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
            }
        }
    }

    /* 注意：不要调用 Cache_WriteBack_Addr()。LVGL canvas 由 CPU 写入 PSRAM、
     * CPU 读回后 blend 进内部 SRAM 的 draw buffer，再由 DMA 推屏 —— DMA 从不
     * 直接读 PSRAM canvas。IDF 还标注 S3 的 ROM writeback 有
     * ESP_ROM_HAS_CACHE_WRITEBACK_BUG，强制回写反而破坏 cache 一致性导致花屏。 */
    if (ring_canvas) lv_obj_invalidate(ring_canvas);
}

lv_obj_t * ui_qwen_create(lv_obj_t * parent)
{
    lv_obj_set_style_bg_color(parent, C_BLACK, 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_remove_flag(parent, LV_OBJ_FLAG_SCROLLABLE);

    /* 1. 448x448 ARGB8888 圆环画布（PSRAM，彻底替代 lv_arc 拼接）
     * RING_SIZE=448：448*4=1792 字节/行，严格 64 字节整除，满足 LVGL v9 stride 对齐。 */
    if (!ring_buf) {
        ring_buf = (uint32_t *)heap_caps_malloc(RING_SIZE * RING_SIZE * sizeof(uint32_t),
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (ring_buf) {
        ring_canvas = lv_canvas_create(parent);
        /* 只关边框，不 remove_style_all —— canvas 依赖主题样式做尺寸/变换 */
        lv_obj_set_style_border_width(ring_canvas, 0, 0);
        lv_obj_set_style_outline_width(ring_canvas, 0, 0);
        lv_obj_remove_flag(ring_canvas, LV_OBJ_FLAG_CLICKABLE);
        lv_canvas_set_buffer(ring_canvas, ring_buf, RING_SIZE, RING_SIZE, LV_COLOR_FORMAT_ARGB8888);
        lv_obj_center(ring_canvas);
        render_quota_ring(current_pct);
    }

    /* 2. 顶部 Logo（48x48 渐变丝带）+ 标题 */
    lv_obj_t * img_logo = lv_image_create(parent);
    lv_image_set_src(img_logo, &qwen_logo);
    lv_obj_align(img_logo, LV_ALIGN_TOP_MID, 0, 82);

    lv_obj_t * lbl_brand = lv_label_create(parent);
    lv_label_set_text(lbl_brand, "QWEN PLAN");
    lv_obj_set_style_text_font(lbl_brand, &font_ui_17, 0);
    lv_obj_set_style_text_color(lbl_brand, C_MUTED, 0);
    lv_obj_set_style_text_letter_space(lbl_brand, 1, 0);
    lv_obj_align(lbl_brand, LV_ALIGN_TOP_MID, 0, 144);

    /* 3. 核心大数字（92px 圆体 + 32px %） */
    lv_obj_t * cont_num = lv_obj_create(parent);
    lv_obj_remove_style_all(cont_num);
    lv_obj_set_size(cont_num, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(cont_num, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(cont_num, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(cont_num, LV_ALIGN_CENTER, 0, -12);

    lbl_pct_val = lv_label_create(cont_num);
    lv_label_set_text(lbl_pct_val, "44.71");
    lv_obj_set_style_text_font(lbl_pct_val, &font_num_92, 0);
    lv_obj_set_style_text_color(lbl_pct_val, C_WHITE, 0);

    lv_obj_t * lbl_pct_sym = lv_label_create(cont_num);
    lv_label_set_text(lbl_pct_sym, "%");
    lv_obj_set_style_text_font(lbl_pct_sym, &font_pct_32, 0);
    lv_obj_set_style_text_color(lbl_pct_sym, C_MUTED, 0);
    lv_obj_set_style_pad_left(lbl_pct_sym, 4, 0);
    lv_obj_set_style_pad_bottom(lbl_pct_sym, 10, 0);

    /* 4. 严格居中的用量胶囊（220x46，中心偏移 +76） */
    lv_obj_t * pill = lv_obj_create(parent);
    lv_obj_remove_style_all(pill);
    lv_obj_set_size(pill, 220, 46);
    lv_obj_align(pill, LV_ALIGN_CENTER, 0, 76);
    lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(pill, C_PILL, 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(pill, 1, 0);
    lv_obj_set_style_border_color(pill, C_STROKE, 0);
    lv_obj_set_style_border_opa(pill, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(pill, LV_OBJ_FLAG_SCROLLABLE);

    lbl_used = lv_label_create(pill);
    lv_obj_set_width(lbl_used, LV_SIZE_CONTENT);
    lv_label_set_text(lbl_used, "20,119 /");
    lv_obj_set_style_text_font(lbl_used, &font_ui_22, 0);
    lv_obj_set_style_text_color(lbl_used, C_WHITE, 0);

    lbl_total = lv_label_create(pill);
    lv_obj_set_width(lbl_total, LV_SIZE_CONTENT);
    lv_label_set_text(lbl_total, " 45,000");
    lv_obj_set_style_text_font(lbl_total, &font_ui_22, 0);
    lv_obj_set_style_text_color(lbl_total, C_GREY, 0);

    /* 5. 底部重置提示（-82px，远离底部圆环；背景显式透明，杜绝文字外框压出横线） */
    lbl_reset = lv_label_create(parent);
    lv_label_set_text(lbl_reset, "16天后重置");
    lv_obj_set_style_text_font(lbl_reset, &font_zh_19, 0);
    lv_obj_set_style_text_color(lbl_reset, C_GREY, 0);
    lv_obj_set_style_bg_opa(lbl_reset, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(lbl_reset, 0, 0);
    lv_obj_align(lbl_reset, LV_ALIGN_BOTTOM_MID, 0, -82);

    return parent;
}

/* 千分位格式化：18643 -> "18,643" */
static void fmt_thousands(char * out, size_t n, int32_t v)
{
    char tmp[24];
    snprintf(tmp, sizeof(tmp), "%d", v < 0 ? 0 : v);
    int len = (int)strlen(tmp);
    int p = 0;
    for (int i = 0; i < len && p < (int)n - 1; ++i) {
        out[p++] = tmp[i];
        if ((len - 1 - i) % 3 == 0 && i < len - 1) out[p++] = ',';
    }
    out[p] = 0;
}

void ui_qwen_set_data(int32_t pct_x100, int32_t remain, int32_t total, int days_left)
{
    char buf[64];
    if (pct_x100 < 0) pct_x100 = 0;
    if (pct_x100 > 10000) pct_x100 = 10000;
    g_target_x100 = pct_x100;

    if (lbl_pct_val) {
        snprintf(buf, sizeof(buf), "%d.%02d", pct_x100 / 100, pct_x100 % 100);
        lv_label_set_text(lbl_pct_val, buf);
    }

    if (lbl_used) {
        fmt_thousands(buf, sizeof(buf), remain);
        strncat(buf, " /", sizeof(buf) - strlen(buf) - 1);
        lv_label_set_text(lbl_used, buf);
    }

    if (lbl_total) {
        char total_str[24];
        fmt_thousands(total_str, sizeof(total_str), total);
        snprintf(buf, sizeof(buf), " %s", total_str);
        lv_label_set_text(lbl_total, buf);
    }

    if (lbl_reset) {
        snprintf(buf, sizeof(buf), "%d天后重置", days_left < 0 ? 0 : days_left);
        lv_label_set_text(lbl_reset, buf);
    }

    /* 若当前没有动画在跑，立即重绘；否则交给动画逐帧过渡（低额红色由 render 内动态判定） */
    if (!g_animating) {
        current_pct = pct_x100 / 100.0f;
        render_quota_ring(current_pct);
    }
}

void ui_qwen_set_quota_anim(int32_t new_val_x100)
{
    if (new_val_x100 < 0) new_val_x100 = 0;
    if (new_val_x100 > 10000) new_val_x100 = 10000;
    g_target_x100 = new_val_x100;

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &current_pct);
    lv_anim_set_exec_cb(&a, [](void * var, int32_t v) {
        float p = v / 100.0f;
        *(float *)var = p;
        render_quota_ring(p);
    });
    lv_anim_set_values(&a, (int32_t)(current_pct * 100.0f + 0.5f), new_val_x100);
    lv_anim_set_duration(&a, 650);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, [](lv_anim_t * anim) {
        (void)anim;
        g_animating = false;
        current_pct = g_target_x100 / 100.0f;
        render_quota_ring(current_pct); /* 收尾对齐目标值 */
    });
    g_animating = true;
    lv_anim_start(&a);
}
