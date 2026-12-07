// 使用静态互斥发布 AI 图片页状态与 PSRAM 位图，全程不写 flash。
#include "ai_image_state.h"

#include "ai_image_contract.h"
#include "app_metadata.h"
#include "scoped_semaphore_lock.h"
#include "ui_task_notify.h"

#include <esp_heap_caps.h>
#include <esp_log.h>

#include <atomic>
#include <string.h>

#define AI_IMAGE_PUBLISH_READY_INVALID_SIZE_LOG "ai image publish ready rejected: bitmap is null"

namespace {
StaticTaskMutex s_state_mutex;
AiImageSnapshot s_snapshot = {};
uint8_t *s_bitmap = nullptr;
std::atomic<uint32_t> s_version{0};

bool publish_locked(AiImageStatus status, const char *error)
{
    ScopedSemaphoreLock lock(s_state_mutex);
    if (!lock) {
        return false;
    }
    s_snapshot.status = status;
    if (status != AiImageStatus::kError || !error) {
        s_snapshot.error[0] = '\0';
    } else {
        strncpy(s_snapshot.error, error, sizeof(s_snapshot.error) - 1);
        s_snapshot.error[sizeof(s_snapshot.error) - 1] = '\0';
    }
    ++s_snapshot.version;
    s_version.store(s_snapshot.version, std::memory_order_release);
    notify_ui_task();
    return true;
}
} // namespace

bool ai_image_state_init()
{
    return s_state_mutex.init();
}

uint32_t ai_image_state_version_load()
{
    return s_version.load(std::memory_order_acquire);
}

bool ai_image_snapshot_load(AiImageSnapshot *out)
{
    if (!out) {
        return false;
    }
    ScopedSemaphoreLock lock(s_state_mutex);
    if (!lock) {
        return false;
    }
    *out = s_snapshot;
    return true;
}

bool ai_image_copy_bitmap(uint8_t *out, size_t out_len)
{
    if (!out || out_len < ai_image::kBitmapBytes) {
        return false;
    }
    ScopedSemaphoreLock lock(s_state_mutex);
    if (!lock || s_snapshot.status != AiImageStatus::kReady || !s_bitmap) {
        return false;
    }
    memcpy(out, s_bitmap, ai_image::kBitmapBytes);
    return true;
}

bool ai_image_publish_loading()
{
    return publish_locked(AiImageStatus::kLoading, nullptr);
}

bool ai_image_publish_error(const char *error)
{
    return publish_locked(AiImageStatus::kError, error);
}

bool ai_image_publish_ready(uint8_t *bits)
{
    if (!bits) {
        ESP_LOGW(TAG, "%s", AI_IMAGE_PUBLISH_READY_INVALID_SIZE_LOG);
        return false;
    }
    ScopedSemaphoreLock lock(s_state_mutex);
    if (!lock) {
        heap_caps_free(bits);
        return false;
    }
    heap_caps_free(s_bitmap);
    s_bitmap = bits;
    s_snapshot.status = AiImageStatus::kReady;
    s_snapshot.error[0] = '\0';
    ++s_snapshot.version;
    s_version.store(s_snapshot.version, std::memory_order_release);
    notify_ui_task();
    return true;
}
