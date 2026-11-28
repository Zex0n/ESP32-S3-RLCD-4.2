// 生成网络、声音、显示和系统设置的二级菜单动态文案。
#include "ui_settings_content.h"

#include "app_metadata.h"
#include "custom_assets.h"
#include "manual_weather_city_state.h"
#include "offline_mode_state.h"
#include "ui_settings_confirmation_state.h"
#include "ui_gallery_rotation_state.h"
#include "ui_text_format.h"
#include "weather_city_contract.h"

#include <esp_log.h>
#include <stdarg.h>
#include <stdio.h>

namespace {
#define SETTINGS_SECONDARY_FORMAT_FAILED_FORMAT "settings secondary text format failed index=%d"
#define SETTINGS_SECONDARY_INDEX_OUT_OF_RANGE_FORMAT "settings secondary text index out of range: %d"

constexpr const char *kSettingsNetworkSyncTimeText = "Синхр. времени";
constexpr const char *kSettingsNetworkSyncWeatherText = "Синхр. погоды";
constexpr const char *kSettingsNetworkSayingText = "Обновить цитату";
constexpr const char *kSettingsWeatherCityManualFormat = "Город: %s";
constexpr const char *kSettingsWeatherCityAutoText = "Город: авто";
constexpr const char *kSettingsSoundVolumeFormat = "Громкость %d%%";
constexpr const char *kSettingsSoundChoiceFormat = "Звук %d";
constexpr const char *kSettingsHourlyText = "Почасовой 7:00-22:00";
constexpr const char *kSettingsAllDayText = "Весь день 0:00-24:00";
constexpr const char *kSettingsPageSwitchText = "Вкл. страниц";
constexpr const char *kSettingsPageOrderText = "Порядок страниц";
constexpr const char *kSettingsAlarmOffText = "Будильник --:--";
constexpr const char *kSettingsAlarmOnFormat = "Будильник %02d:%02d";
constexpr const char *kSettingsXiaozhiAutoReturnText = "Сяочжи эко";
constexpr const char *kSettingsGalleryRotationFormat = "Смена фото %s";
constexpr const char *kSettingsOfflineFormat = "Офлайн %s";
constexpr const char *kSettingsOfflineOnText = "вкл";
constexpr const char *kSettingsOfflineOffText = "выкл";
constexpr const char *kSettingsNetworkDiagText = "Диагностика сети";
constexpr const char *kSettingsFactoryResetConfirmText = "Подтвердить";
constexpr const char *kSettingsFactoryResetText = "Сброс настроек";
constexpr const char *kSettingsSystemInfoText = "О приборе";
constexpr const char *kSettingsCheckUpdateText = "Проверка обновлений";
static_assert(kSettingsSecondaryTextSize > 1,
              "settings secondary text buffer must fit text and NUL");
} // namespace

void set_secondary_text(char items[][kSettingsSecondaryTextSize],
                        int index,
                        const char *text)
{
    if (!settings_secondary_index_valid(index)) {
        ESP_LOGW(TAG, SETTINGS_SECONDARY_INDEX_OUT_OF_RANGE_FORMAT, index);
        return;
    }
    ui_text::copy(items[index], kSettingsSecondaryTextSize, text);
}

void format_secondary_text(char items[][kSettingsSecondaryTextSize],
                           int index,
                           const char *format,
                           ...)
{
    if (!settings_secondary_index_valid(index)) {
        ESP_LOGW(TAG, SETTINGS_SECONDARY_INDEX_OUT_OF_RANGE_FORMAT, index);
        return;
    }
    items[index][0] = '\0';
    va_list args;
    va_start(args, format);
    int written = vsnprintf(items[index],
                            kSettingsSecondaryTextSize,
                            format ? format : "",
                            args);
    va_end(args);
    if (ui_text::format_failed(written, kSettingsSecondaryTextSize)) {
        items[index][0] = '\0';
        ESP_LOGW(TAG, SETTINGS_SECONDARY_FORMAT_FAILED_FORMAT, index);
    }
}

bool settings_secondary_index_valid(int index)
{
    return index >= 0 && index < kSettingsSecondaryMaxCount;
}

void populate_settings_secondary_items(
    int primary,
    const SettingsSecondaryStateSnapshot &state,
    char secondary_items[][kSettingsSecondaryTextSize])
{
    if (primary == kSettingsPrimaryNetwork) {
        set_secondary_text(secondary_items, kNetworkSettingsNtpItem, kSettingsNetworkSyncTimeText);
        set_secondary_text(secondary_items, kNetworkSettingsWeatherItem, kSettingsNetworkSyncWeatherText);
        set_secondary_text(secondary_items, kNetworkSettingsSayingItem, kSettingsNetworkSayingText);
        char weather_city[kManualWeatherCityLen] = {};
        if (manual_weather_city_snapshot(weather_city, sizeof(weather_city))) {
            format_secondary_text(secondary_items,
                                  kNetworkSettingsWeatherCityItem,
                                  kSettingsWeatherCityManualFormat,
                                  weather_city);
        } else {
            set_secondary_text(secondary_items,
                               kNetworkSettingsWeatherCityItem,
                               kSettingsWeatherCityAutoText);
        }
    } else if (primary == kSettingsPrimarySound) {
        format_secondary_text(secondary_items,
                              kSoundSettingsVolumeItem,
                              kSettingsSoundVolumeFormat,
                              static_cast<int>(state.volume_percent));
        format_secondary_text(secondary_items,
                              kSoundSettingsSoundItem,
                              kSettingsSoundChoiceFormat,
                              static_cast<int>(state.sound_index) + 1);
        set_secondary_text(secondary_items, kSoundSettingsHourlyItem, kSettingsHourlyText);
        set_secondary_text(secondary_items, kSoundSettingsAllDayItem, kSettingsAllDayText);
    } else if (primary == kSettingsPrimaryDisplay) {
        set_secondary_text(secondary_items,
                           kDisplaySettingsPageSwitchItem,
                           kSettingsPageSwitchText);
        set_secondary_text(secondary_items,
                           kDisplaySettingsOrderItem,
                           kSettingsPageOrderText);
        if (state.alarm_enabled) {
            format_secondary_text(secondary_items,
                                  kDisplaySettingsAlarmItem,
                                  kSettingsAlarmOnFormat,
                                  state.alarm_hour,
                                  state.alarm_minute);
        } else {
            set_secondary_text(secondary_items,
                               kDisplaySettingsAlarmItem,
                               kSettingsAlarmOffText);
        }
        set_secondary_text(secondary_items,
                           kDisplaySettingsXiaozhiAutoReturnItem,
                           kSettingsXiaozhiAutoReturnText);
        format_secondary_text(
            secondary_items,
            kDisplaySettingsGalleryRotationItem,
            kSettingsGalleryRotationFormat,
            effective_gallery_rotation_label(gallery_rotation_period_load(),
                                             custom_assets_gallery_count()));
    } else {
        format_secondary_text(secondary_items,
                              kSystemSettingsOfflineItem,
                              kSettingsOfflineFormat,
                              offline_mode_enabled_load() ? kSettingsOfflineOnText
                                                          : kSettingsOfflineOffText);
        set_secondary_text(secondary_items,
                           kSystemSettingsNetworkDiagItem,
                           kSettingsNetworkDiagText);
        set_secondary_text(secondary_items,
                           kSystemSettingsFactoryResetItem,
                           settings_confirmation_pending(SettingsConfirmation::kFactoryReset)
                               ? kSettingsFactoryResetConfirmText
                               : kSettingsFactoryResetText);
        set_secondary_text(secondary_items,
                           kSystemSettingsInfoItem,
                           kSettingsSystemInfoText);
        set_secondary_text(secondary_items,
                           kSystemSettingsOtaItem,
                           kSettingsCheckUpdateText);
    }
}
