// 提供当月日历固定五行视口和第六行动态上移的纯布局计算。
#pragma once

#include <stddef.h>
#include <time.h>

inline constexpr int kCalendarWeekdayCount = 7;
inline constexpr int kCalendarVisibleRowCount = 5;

namespace ui_calendar_view_layout {

inline constexpr int kCanvasWidth = 364;
inline constexpr int kCanvasHeight = 232;
inline constexpr int kCanvasX = 18;
inline constexpr int kCanvasY = 63;
inline constexpr int kSundayColumn = 0;
inline constexpr int kSaturdayColumn = kCalendarWeekdayCount - 1;
inline constexpr int kHeaderY = 2;
inline constexpr int kHeaderHeight = 18;
inline constexpr int kCellY = 24;
inline constexpr int kCellWidth = 52;
inline constexpr int kCellHeight = 32;
inline constexpr int kGridX = 0;
inline constexpr int kDottedFillYStep = 3;
inline constexpr int kDottedFillXStep = 4;
inline constexpr int kTodayInsetX = 4;
inline constexpr int kTodayInsetTop = 1;
inline constexpr int kTodayInsetWidth = 8;
inline constexpr int kTodayInsetHeight = 2;
inline constexpr int kTodayRadius = 5;
inline constexpr int kDayTextXInset = 2;
inline constexpr int kDayTextY = 12;
inline constexpr int kDayTextWidthInset = 4;
inline constexpr int kDayTextHeight = 16;
inline constexpr int kSupTextY = 1;
inline constexpr int kSupTextHeight = 11;
inline constexpr int kSupTextRightInset = 4;
inline constexpr int kSupTextSize = 8;
inline constexpr int kEventCircleY = 2;
inline constexpr int kEventCircleSize = 9;
inline constexpr int kEventCircleRightInset = 3;
inline constexpr int kLegendSeparatorY = 188;
inline constexpr int kLegendY = 191;
inline constexpr int kLegendLineHeight = 14;
inline constexpr int kLegendMaxRows = 3;
inline constexpr int kLegendColumns = 2;
inline constexpr int kLegendMaxEntries = kLegendMaxRows * kLegendColumns;
inline constexpr int kLegendColumnWidth = kCanvasWidth / kLegendColumns;
inline constexpr int kLegendCircleX = 4;
inline constexpr int kLegendCircleY = 2;
inline constexpr int kLegendTextX = 17;
inline constexpr int kLegendTextRightInset = 4;
inline constexpr int kDayTextSize = 4;
inline constexpr const char *kWeekdays[kCalendarWeekdayCount] = {
    "Вс", "Пн", "Вт", "Ср", "Чт", "Пт", "Сб",
};

static_assert(kCanvasWidth > 0 && kCanvasHeight > 0,
              "calendar canvas size must be positive");
static_assert(kGridX + kCellWidth * kCalendarWeekdayCount == kCanvasWidth,
              "calendar columns must fill canvas width");
static_assert(kCellY + kCalendarVisibleRowCount * kCellHeight <=
                  kLegendSeparatorY,
              "calendar grid must not overlap the festival legend");
static_assert(kLegendY + (kLegendMaxRows - 1) * kLegendLineHeight +
                      kSupTextHeight <=
                  kCanvasHeight,
              "calendar festival legend must fit canvas height");
static_assert(kCellY + (kCalendarVisibleRowCount - 1) * kCellHeight +
                      kTodayInsetTop + kCellHeight - kTodayInsetHeight <=
                  kCanvasHeight,
              "calendar last visible row highlight must fit canvas height");
static_assert(kSupTextY + kSupTextHeight <= kDayTextY,
              "calendar superscript must not overlap the day number vertically");
static_assert(kTodayInsetTop <= kSupTextY &&
                  kSupTextY + kSupTextHeight <=
                      kCellHeight - kTodayInsetHeight + kTodayInsetTop,
              "calendar superscript must stay inside the today highlight");
static_assert(kTodayRadius > 0 &&
                  kTodayRadius * 2 <= kCellWidth - kTodayInsetWidth &&
                  kTodayRadius * 2 <= kCellHeight - kTodayInsetHeight,
              "calendar today radius must fit highlight box");
static_assert(kEventCircleSize <= kCellWidth && kEventCircleY + kEventCircleSize <= kCellHeight,
              "calendar event circle must fit the day cell");

} // namespace ui_calendar_view_layout

struct CalendarMonthLayout {
    int first_weekday = 0;
    int day_count = 0;
    int row_offset = 0;
};

bool calculate_calendar_month_layout(int first_weekday,
                                     int day_count,
                                     int today,
                                     CalendarMonthLayout *out);

bool calendar_day_display_position(const CalendarMonthLayout &layout,
                                   int day,
                                   int *display_row,
                                   int *column);
int calendar_month_key(const struct tm &local);
void format_calendar_day_text(char *out, size_t out_len, int day);
