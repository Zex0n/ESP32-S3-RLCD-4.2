// 实现 SDL 日历页面主体，集中维护月份布局和预览农历文本。
#include "sdl_preview_calendar.h"

#include <stdio.h>

#include <vector>

#include "core/app_constexpr.h"
#include "sdl_preview_widgets.h"
#include "ui_calendar_layout.h"

LV_FONT_DECLARE(zh_font_16);
LV_FONT_DECLARE(zh_calendar_11);

namespace {
using sdl_preview_widgets::canvas_fill_rect;
using namespace ui_calendar_view_layout;

constexpr int kPreviewTmYearOffset = 1900;
constexpr int kPreviewTmMonthOffset = 1;

std::vector<lv_color_t> g_calendar_canvas_pixels(kCanvasWidth * kCanvasHeight);

int preview_days_in_month(int year, int month)
{
    static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 2) {
        bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
        return leap ? 29 : 28;
    }
    return kDays[month - 1];
}

int preview_first_weekday(int year, int month)
{
    struct tm local = {};
    local.tm_year = year - kPreviewTmYearOffset;
    local.tm_mon = month - kPreviewTmMonthOffset;
    local.tm_mday = 1;
    local.tm_hour = 12;
    mktime(&local);
    return local.tm_wday;
}

void canvas_dot_rect(lv_obj_t *canvas, int x, int y, int w, int h)
{
    for (int yy = y; yy < y + h; yy += kDottedFillYStep) {
        for (int xx = x; xx < x + w; xx += kDottedFillXStep) {
            lv_canvas_set_px_color(canvas, xx, yy, lv_color_black());
        }
    }
    int right = x + w - 1;
    int bottom = y + h - 1;
    for (int yy = y; yy <= bottom; yy += kDottedFillYStep) {
        lv_canvas_set_px_color(canvas, right, yy, lv_color_black());
    }
    for (int xx = x; xx <= right; xx += kDottedFillXStep) {
        lv_canvas_set_px_color(canvas, xx, bottom, lv_color_black());
    }
    lv_canvas_set_px_color(canvas, right, bottom, lv_color_black());
}

void canvas_fill_round_rect(lv_obj_t *canvas,
                            int x,
                            int y,
                            int w,
                            int h,
                            int radius,
                            lv_color_t color)
{
    int r2 = radius * radius;
    for (int yy = 0; yy < h; ++yy) {
        for (int xx = 0; xx < w; ++xx) {
            int dx = 0;
            if (xx < radius) {
                dx = radius - xx;
            } else if (xx >= w - radius) {
                dx = xx - (w - radius - 1);
            }
            int dy = 0;
            if (yy < radius) {
                dy = radius - yy;
            } else if (yy >= h - radius) {
                dy = yy - (h - radius - 1);
            }
            if (dx == 0 || dy == 0 || dx * dx + dy * dy <= r2) {
                lv_canvas_set_px_color(canvas, x + xx, y + yy, color);
            }
        }
    }
}

void draw_preview_calendar_text(lv_obj_t *canvas,
                                const char *text,
                                int x,
                                int y,
                                int w,
                                const lv_font_t *font,
                                lv_color_t color,
                                lv_text_align_t align = LV_TEXT_ALIGN_CENTER)
{
    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.color = color;
    dsc.font = font;
    dsc.align = align;
    lv_canvas_draw_text(canvas, x, y, w, &dsc, text);
}
} // namespace

void build_calendar_preview_body(lv_obj_t *screen, const struct tm *local)
{
    if (!screen || !local) {
        return;
    }

    lv_obj_t *calendar = lv_canvas_create(screen);
    lv_obj_clear_flag(calendar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(calendar, kCanvasX, kCanvasY);
    lv_obj_set_size(calendar, kCanvasWidth, kCanvasHeight);
    lv_obj_set_style_border_width(calendar, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(calendar, 0, LV_PART_MAIN);
    lv_canvas_set_buffer(calendar,
                         g_calendar_canvas_pixels.data(),
                         kCanvasWidth,
                         kCanvasHeight,
                         LV_IMG_CF_TRUE_COLOR);
    lv_canvas_fill_bg(calendar, lv_color_white(), LV_OPA_COVER);

    static constexpr const char *kLunarPreview[] = {
        "М1", "Л2", "Л3", "Л4", "Л5", "Л6", "Л7", "Л8",
        "Л9", "Л10", "Л11", "Л12", "Л13", "Л14", "Л15", "Л16",
        "Л17", "Л18", "Л19", "Л20", "Л21", "Л22", "Л23", "Л24",
        "Л25", "Л26", "Л27", "Л28", "Л29", "Л30", "М1",
    };
    struct PreviewEvent {
        int day;
        const char *name;
    };
    static constexpr PreviewEvent kEventPreview[] = {
        {4, "Чистая ясность"},
        {19, "Хлебные дожди"},
    };
    canvas_fill_rect(calendar,
                     kGridX,
                     kHeaderY,
                     kCellWidth,
                     kHeaderHeight,
                     lv_color_black());
    canvas_fill_rect(calendar,
                     kGridX + kCellWidth * kSaturdayColumn,
                     kHeaderY,
                     kCellWidth,
                     kHeaderHeight,
                     lv_color_black());
    canvas_dot_rect(calendar,
                    kGridX + kCellWidth,
                    kHeaderY,
                    kCellWidth * (kCalendarWeekdayCount - 2),
                    kHeaderHeight);
    for (int col = 0; col < kCalendarWeekdayCount; ++col) {
        int x = kGridX + col * kCellWidth;
        lv_color_t color =
            (col == kSundayColumn || col == kSaturdayColumn) ? lv_color_white() : lv_color_black();
        draw_preview_calendar_text(calendar,
                                   kWeekdays[col],
                                   x,
                                   kHeaderY,
                                   kCellWidth,
                                   &zh_font_16,
                                   color);
    }

    int first = preview_first_weekday(local->tm_year + kPreviewTmYearOffset,
                                      local->tm_mon + kPreviewTmMonthOffset);
    int days = preview_days_in_month(local->tm_year + kPreviewTmYearOffset,
                                     local->tm_mon + kPreviewTmMonthOffset);
    for (int day = 1; day <= days; ++day) {
        int idx = first + day - 1;
        int col = idx % kCalendarWeekdayCount;
        int row = idx / kCalendarWeekdayCount;
        int x = kGridX + col * kCellWidth;
        int y = kCellY + row * kCellHeight;
        bool today = day == local->tm_mday;
        if (today) {
            canvas_fill_round_rect(calendar,
                                   x + kTodayInsetX,
                                   y + kTodayInsetTop,
                                   kCellWidth - kTodayInsetWidth,
                                   kCellHeight - kTodayInsetHeight,
                                   kTodayRadius,
                                   lv_color_black());
        }
        char day_text[4];
        snprintf(day_text, sizeof(day_text), "%d", day);
        lv_color_t text_color = today ? lv_color_white() : lv_color_black();
        draw_preview_calendar_text(calendar,
                                   day_text,
                                   x + kDayTextXInset,
                                   y + kDayTextY,
                                   kCellWidth - kDayTextWidthInset,
                                   &lv_font_montserrat_16,
                                   text_color);
        const PreviewEvent *event = nullptr;
        for (const auto &candidate : kEventPreview) {
            if (candidate.day == day) {
                event = &candidate;
                break;
            }
        }
        if (event) {
            canvas_fill_round_rect(calendar,
                                   x + kCellWidth - kEventCircleRightInset -
                                       kEventCircleSize,
                                   y + kEventCircleY,
                                   kEventCircleSize,
                                   kEventCircleSize,
                                   kEventCircleSize / 2,
                                   text_color);
        } else {
            draw_preview_calendar_text(calendar,
                                       kLunarPreview[(day - 1) % array_count(kLunarPreview)],
                                       x,
                                       y + kSupTextY,
                                       kCellWidth - kSupTextRightInset,
                                       &zh_calendar_11,
                                       text_color,
                                       LV_TEXT_ALIGN_RIGHT);
        }
    }

    for (int dot_x = kGridX; dot_x < kCanvasWidth; dot_x += kDottedFillXStep) {
        lv_canvas_set_px_color(calendar, dot_x, kLegendSeparatorY, lv_color_black());
    }
    for (size_t i = 0; i < array_count(kEventPreview); ++i) {
        int base_x = kGridX + (int)(i / kLegendMaxRows) * kLegendColumnWidth;
        int line_y = kLegendY + (int)(i % kLegendMaxRows) * kLegendLineHeight;
        canvas_fill_round_rect(calendar,
                               base_x + kLegendCircleX,
                               line_y + kLegendCircleY,
                               kEventCircleSize,
                               kEventCircleSize,
                               kEventCircleSize / 2,
                               lv_color_black());
        draw_preview_calendar_text(calendar,
                                   kEventPreview[i].name,
                                   base_x + kLegendTextX,
                                   line_y,
                                   kLegendColumnWidth - kLegendTextX - kLegendTextRightInset,
                                   &zh_calendar_11,
                                   lv_color_black(),
                                   LV_TEXT_ALIGN_LEFT);
    }
    lv_obj_invalidate(calendar);
}
