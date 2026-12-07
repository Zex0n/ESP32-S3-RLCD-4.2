// 实现 SDL AI 图片页主体：用演示渐变走固件的 letterbox + Bayer 抖动渲染。
#include "sdl_preview_ai_image.h"

#include "ai_image_contract.h"
#include "sdl_preview_widgets.h"

#include <vector>

namespace {
std::vector<lv_color_t> g_ai_image_canvas_pixels(
    ai_image::kBitmapWidth * ai_image::kBitmapHeight);
std::vector<uint8_t> g_ai_image_bits(ai_image::kBitmapBytes);
} // namespace

void build_ai_image_preview_body(lv_obj_t *screen)
{
    if (!screen) {
        return;
    }
    // 演示渐变：水平方向从黑到白，并叠加竖向条纹方便检查抖动。
    std::vector<uint8_t> gradient(96 * 96);
    for (int y = 0; y < 96; ++y) {
        for (int x = 0; x < 96; ++x) {
            const int base = x * 255 / 95;
            const int stripe = ((x / 12) + (y / 12)) % 2 == 0 ? 0 : 40;
            gradient[y * 96 + x] = static_cast<uint8_t>(base + stripe > 255 ? 255 : base + stripe);
        }
    }
    ai_image::render_1bit(gradient.data(),
                          96,
                          96,
                          g_ai_image_bits.data(),
                          ai_image::kBitmapWidth,
                          ai_image::kBitmapHeight);
    lv_obj_t *canvas = lv_canvas_create(screen);
    if (!canvas) {
        return;
    }
    lv_obj_clear_flag(canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(canvas, 0, 0);
    lv_obj_set_size(canvas, ai_image::kBitmapWidth, ai_image::kBitmapHeight);
    lv_obj_set_style_border_width(canvas, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(canvas, 0, LV_PART_MAIN);
    lv_canvas_set_buffer(canvas,
                         g_ai_image_canvas_pixels.data(),
                         ai_image::kBitmapWidth,
                         ai_image::kBitmapHeight,
                         LV_IMG_CF_TRUE_COLOR);
    lv_canvas_fill_bg(canvas, lv_color_white(), LV_OPA_COVER);
    sdl_preview_widgets::draw_1bit_icon(canvas,
                                        ai_image::kBitmapWidth,
                                        ai_image::kBitmapHeight,
                                        ai_image::kBitmapBytesPerRow,
                                        g_ai_image_bits.data(),
                                        lv_color_black(),
                                        lv_color_white());
}
