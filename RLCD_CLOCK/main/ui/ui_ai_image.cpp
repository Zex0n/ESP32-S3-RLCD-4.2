// 构建和刷新 AI 图片页：全屏 1-bit 画布加上下载状态文本。
#include "ui_ai_image.h"

#include "active_work_page_state_internal.h"
#include "ai_image_contract.h"
#include "ai_image_state.h"
#include "app_display_config.h"
#include "app_metadata.h"
#include "ui_bitmap.h"
#include "ui_canvas_primitives.h"
#include "ui_fonts.h"
#include "ui_page_state.h"
#include "ui_widgets.h"
#include "work_page_ids.h"

#include <esp_attr.h>
#include <esp_log.h>
#include <cstdio>
#include <stdint.h>

#define AI_IMAGE_CANVAS_CREATE_FAILED_LOG "ai image canvas create failed"
#define AI_IMAGE_STATUS_LABEL_CREATE_FAILED_LOG "ai image status label create failed"
#define AI_IMAGE_BITMAP_COPY_FAILED_LOG "ai image bitmap copy failed"

namespace {
constexpr const char *kAiImageEmptyText = "Нет изображения";
constexpr const char *kAiImageLoadingText = "Загрузка изображения…";
constexpr const char *kAiImageErrorPrefix = "Ошибка: ";
constexpr size_t kAiImageStatusTextLen = 96;

struct AiImageRuntimeState {
    uint32_t last_version;
    AiImageStatus last_status;
    lv_obj_t *canvas;
    lv_obj_t *status_label;
    lv_color_t *canvas_buffer;
};

EXT_RAM_BSS_ATTR AiImageRuntimeState s_ai_image_runtime;
EXT_RAM_BSS_ATTR uint8_t s_ai_image_bitmap_copy[ai_image::kBitmapBytes];

void invalidate_ai_image_draw_cache()
{
    s_ai_image_runtime.last_version = UINT32_MAX;
    s_ai_image_runtime.last_status = AiImageStatus::kEmpty;
}

void style_ai_image_status_label(lv_obj_t *label)
{
    if (!label) {
        return;
    }
    lv_obj_set_style_text_font(label, &zh_font_16, LV_PART_MAIN);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
}

void format_ai_image_status_text(const AiImageSnapshot &snapshot,
                                 char *text,
                                 size_t text_len)
{
    if (!text || text_len == 0) {
        return;
    }
    switch (snapshot.status) {
    case AiImageStatus::kLoading:
        snprintf(text, text_len, "%s", kAiImageLoadingText);
        break;
    case AiImageStatus::kError:
        snprintf(text, text_len, "%s%s", kAiImageErrorPrefix, snapshot.error);
        break;
    default:
        snprintf(text, text_len, "%s", kAiImageEmptyText);
        break;
    }
}

bool update_ai_image_canvas(const AiImageSnapshot &snapshot)
{
    if (!s_ai_image_runtime.canvas || !s_ai_image_runtime.canvas_buffer) {
        return false;
    }
    if (!ai_image_copy_bitmap(s_ai_image_bitmap_copy,
                              sizeof(s_ai_image_bitmap_copy))) {
        ESP_LOGW(TAG, "%s", AI_IMAGE_BITMAP_COPY_FAILED_LOG);
        return false;
    }
    lv_canvas_fill_bg(s_ai_image_runtime.canvas, lv_color_white(), LV_OPA_COVER);
    draw_1bit_icon(s_ai_image_runtime.canvas,
                   ai_image::kBitmapWidth,
                   ai_image::kBitmapHeight,
                   ai_image::kBitmapBytesPerRow,
                   s_ai_image_bitmap_copy,
                   lv_color_black(),
                   lv_color_white());
    return true;
}

bool apply_ai_image_state(const AiImageSnapshot &snapshot, bool force)
{
    const bool content_changed = force ||
        snapshot.version != s_ai_image_runtime.last_version ||
        snapshot.status != s_ai_image_runtime.last_status;
    if (!content_changed) {
        return false;
    }
    bool changed = false;
    if (snapshot.status == AiImageStatus::kReady) {
        changed |= set_obj_visible(s_ai_image_runtime.canvas, true);
        changed |= set_obj_visible(s_ai_image_runtime.status_label, false);
        changed |= update_ai_image_canvas(snapshot);
    } else {
        char text[kAiImageStatusTextLen] = {};
        format_ai_image_status_text(snapshot, text, sizeof(text));
        changed |= set_label_text_if_changed(s_ai_image_runtime.status_label, text);
        changed |= set_obj_visible(s_ai_image_runtime.canvas, false);
        changed |= set_obj_visible(s_ai_image_runtime.status_label, true);
    }
    s_ai_image_runtime.last_version = snapshot.version;
    s_ai_image_runtime.last_status = snapshot.status;
    return changed || force;
}
} // namespace

void build_ai_image_page()
{
    lv_obj_t *screen = work_page_root(kWorkPageAiImage);
    bool recovered = false;
    if (!screen) {
        screen = create_page_root();
        if (!screen) {
            return;
        }
        set_work_page_root(kWorkPageAiImage, screen);
        lv_obj_add_flag(screen, LV_OBJ_FLAG_HIDDEN);
        recovered = true;
    }
    if (!s_ai_image_runtime.canvas &&
        ensure_canvas_buffer(&s_ai_image_runtime.canvas_buffer,
                             ai_image::kBitmapWidth,
                             ai_image::kBitmapHeight)) {
        s_ai_image_runtime.canvas = lv_canvas_create(screen);
        if (!s_ai_image_runtime.canvas) {
            ESP_LOGW(TAG, "%s", AI_IMAGE_CANVAS_CREATE_FAILED_LOG);
        } else {
            configure_canvas_base(s_ai_image_runtime.canvas,
                                  s_ai_image_runtime.canvas_buffer,
                                  0,
                                  0,
                                  ai_image::kBitmapWidth,
                                  ai_image::kBitmapHeight);
            lv_canvas_fill_bg(s_ai_image_runtime.canvas,
                              lv_color_white(),
                              LV_OPA_COVER);
            recovered = true;
        }
    }
    if (!s_ai_image_runtime.status_label) {
        s_ai_image_runtime.status_label =
            make_centered_label(screen, 0, 130, kDisplayWidth, 40, kAiImageEmptyText,
                                AI_IMAGE_STATUS_LABEL_CREATE_FAILED_LOG);
        style_ai_image_status_label(s_ai_image_runtime.status_label);
        recovered |= s_ai_image_runtime.status_label != nullptr;
    }
    if (recovered) {
        invalidate_ai_image_draw_cache();
    }
}

bool update_ai_image_page()
{
    build_ai_image_page();
    AiImageSnapshot snapshot = {};
    if (!ai_image_snapshot_load(&snapshot)) {
        return false;
    }
    return apply_ai_image_state(snapshot, false);
}

void clear_ai_image_object_refs()
{
    s_ai_image_runtime.canvas = nullptr;
    s_ai_image_runtime.status_label = nullptr;
    invalidate_ai_image_draw_cache();
}
