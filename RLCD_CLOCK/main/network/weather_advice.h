// 预报解析与页面共用的本地天气建议规则，不依赖JSON或LVGL。
#pragma once
#include "weather_types.h"
#include <stdlib.h>
#include <string.h>
namespace weather_advice_detail {
constexpr int kWeatherAdviceHotTempC = 30;
constexpr int kWeatherAdviceColdTempC = 8;
constexpr int kWeatherAdviceLargeTempGapC = 10;
constexpr const char *kWeatherAdviceRainOrSnow = "Сегодня дождь/снег — возьмите зонт.";
constexpr const char *kWeatherAdviceHot = "Жарко — берегите от солнца, пейте воду.";
constexpr const char *kWeatherAdviceCold = "Прохладно — одевайтесь теплее.";
constexpr const char *kWeatherAdviceLargeTempGap = "Перепад температур — возьмите куртку.";
constexpr const char *kWeatherAdviceCalm = "Погода спокойная — можно гулять.";
inline int weather_text_to_int(const char *text, int fallback = 0)
{
    return text && text[0] ? atoi(text) : fallback;
}

}
inline const char *weather_advice_for_day(const WeatherForecastDay &today)
{
    using namespace weather_advice_detail;
    int temp_max = weather_text_to_int(today.temp_max);
    int temp_min = weather_text_to_int(today.temp_min, temp_max);
    const char *text = today.text;
    if (text && (strstr(text, "ожд") || strstr(text, "нег") || strstr(text, "гроз"))) {
        return kWeatherAdviceRainOrSnow;
    }
    if (temp_max >= kWeatherAdviceHotTempC) {
        return kWeatherAdviceHot;
    }
    if (temp_min <= kWeatherAdviceColdTempC) {
        return kWeatherAdviceCold;
    }
    if (temp_max - temp_min >= kWeatherAdviceLargeTempGapC) {
        return kWeatherAdviceLargeTempGap;
    }
    return kWeatherAdviceCalm;
}
