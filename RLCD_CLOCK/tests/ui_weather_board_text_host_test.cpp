// 验证天气看板日期、温度范围和多预警文本的既有格式规则。
#include "ui_weather_board_text.h"
#include "weather_provider.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int main()
{
    setenv("TZ", "Asia/Shanghai", 1);
    tzset();

    assert(strcmp(text_or_dash(nullptr), kWeatherBoardDash) == 0);
    assert(strcmp(text_or_dash(""), kWeatherBoardDash) == 0);
    assert(strcmp(text_or_dash("晴"), "晴") == 0);

    WeatherForecastDay day = {};
    strcpy(day.date, "2026-07-12");
    strcpy(day.temp_min, "17");
    strcpy(day.temp_max, "26");
    char out[128] = {};
    format_forecast_date_line(day, out, sizeof(out));
    assert(strcmp(out, "Вс\n12") == 0);
    format_forecast_temp_range(day, out, sizeof(out));
    assert(strcmp(out, "17/26") == 0);
    format_today_range(day, out, sizeof(out));
    assert(strcmp(out, "Сег. 17/26 C") == 0);

    strcpy(day.date, "invalid");
    day.temp_min[0] = '\0';
    day.temp_max[0] = '\0';
    format_forecast_date_line(day, out, sizeof(out));
    assert(strcmp(out, "--\n--/--") == 0);
    format_forecast_temp_range(day, out, sizeof(out));
    assert(strcmp(out, "--/--") == 0);
    format_today_range(day, out, sizeof(out));
    assert(strcmp(out, kWeatherBoardTodayRangePlaceholder) == 0);

    WeatherAlertData alert = {};
    format_weather_board_alert_line(alert, out, sizeof(out));
    assert(strcmp(out, kWeatherBoardAlertPlaceholder) == 0);
    alert.active = true;
    alert.count = 4;
    strcpy(alert.titles[0], "Шторм красн");
    strcpy(alert.titles[1], "Жара оранж");
    strcpy(alert.titles[2], "Дождь син");
    strcpy(alert.titles[3], "Гроза жёлтый");
    format_weather_board_alert_line(alert, out, sizeof(out));
    assert(strcmp(out,
                  "Внимание: Шторм красн / Жара оранж / Дождь син") == 0);
    alert.titles[0][0] = '\0';
    format_weather_board_alert_line(alert, out, sizeof(out));
    assert(strcmp(out, kWeatherBoardAlertPlaceholder) == 0);

    WeatherAirData air = {};
    format_weather_board_air_line(air, out, sizeof(out));
    assert(strcmp(out, kWeatherBoardAirPlaceholder) == 0);
    air.ready = true;
    strcpy(air.aqi, "42");
    strcpy(air.category, "Хорошо");
    format_weather_board_air_line(air, out, sizeof(out));
    assert(strcmp(out, "42 Хорошо") == 0);
    air.us_aqi=true;
    format_weather_board_air_line(air,out,sizeof(out));
    assert(strcmp(out,"US AQI 42")==0);
    weather_provider_store(WeatherProvider::kOpenMeteo);
    format_weather_board_alert_line(alert,out,sizeof(out));
    assert(strstr(out,"нет предупреждений")!=nullptr);
    weather_provider_store(WeatherProvider::kQweather);

    WeatherData weather = {};
    strcpy(weather.humidity, "58");
    format_weather_board_humidity_line(weather, nullptr, out, sizeof(out));
    assert(strcmp(out, "Влажн. 58%") == 0);
    strcpy(day.humidity, "61");
    format_weather_board_humidity_line(weather, &day, out, sizeof(out));
    assert(strcmp(out, "Влажн. 61%") == 0);

    format_weather_board_wind_line(nullptr, out, sizeof(out));
    assert(strcmp(out, kWeatherBoardWindPlaceholder) == 0);
    strcpy(day.wind_dir, "СВ");
    strcpy(day.wind_scale, "3");
    format_weather_board_wind_line(&day, out, sizeof(out));
    assert(strcmp(out, "СВ 3 бал.") == 0);

    format_weather_board_sunrise_line(nullptr, out, sizeof(out));
    assert(strcmp(out, kWeatherBoardSunrisePlaceholder) == 0);
    format_weather_board_sunset_line(nullptr, out, sizeof(out));
    assert(strcmp(out, kWeatherBoardSunsetPlaceholder) == 0);
    strcpy(day.sunrise, "05:12");
    strcpy(day.sunset, "18:47");
    format_weather_board_sunrise_line(&day, out, sizeof(out));
    assert(strcmp(out, "Восход 05:12") == 0);
    format_weather_board_sunset_line(&day, out, sizeof(out));
    assert(strcmp(out, "Закат 18:47") == 0);

    WeatherForecastData forecast = {};
    struct tm today={}; today.tm_year=126;today.tm_mon=6;today.tm_mday=12;
    assert(strcmp(weather_board_advice_text(forecast,today), kWeatherBoardAdvicePlaceholder) == 0);
    forecast.ready = true;
    forecast.count=2;
    forecast.days[0].valid=true;
    strcpy(forecast.days[0].date,"2026-07-11");
    strcpy(forecast.days[0].text,"Дождь");
    strcpy(forecast.advice,"Устаревшее напоминание про зонт");
    forecast.days[1].valid=true;
    strcpy(forecast.days[1].date,"2026-07-12");
    strcpy(forecast.days[1].text,"Ясно");
    strcpy(forecast.days[1].temp_max,"26");
    strcpy(forecast.days[1].temp_min,"20");
    assert(strcmp(weather_board_advice_text(forecast,today),"Погода спокойная — можно гулять.")==0);
    strcpy(forecast.days[1].text,"Гроза");
    assert(strcmp(weather_board_advice_text(forecast,today),"Сегодня дождь/снег — возьмите зонт.")==0);
    today.tm_mday=13;
    assert(strcmp(weather_board_advice_text(forecast,today),kWeatherBoardAdvicePlaceholder)==0);
    today.tm_mday=11;
    assert(strcmp(weather_board_advice_text(forecast,today),"Сегодня дождь/снег — возьмите зонт.")==0);
    today.tm_year=70;
    assert(strcmp(weather_board_advice_text(forecast,today),kWeatherBoardAdvicePlaceholder)==0);

    format_today_range(day, nullptr, 0);
    format_forecast_date_line(day, nullptr, 0);
    format_forecast_temp_range(day, nullptr, 0);
    format_weather_board_alert_line(alert, nullptr, 0);
    format_weather_board_air_line(air, nullptr, 0);
    format_weather_board_humidity_line(weather, &day, nullptr, 0);
    format_weather_board_wind_line(&day, nullptr, 0);
    format_weather_board_sunrise_line(&day, nullptr, 0);
    format_weather_board_sunset_line(&day, nullptr, 0);
    return 0;
}
