// 声明 AI 图片页运行态：状态机、版本号、错误文本和 PSRAM 位图所有权。
#pragma once

#include <stddef.h>
#include <stdint.h>

enum class AiImageStatus {
    kEmpty = 0,
    kLoading,
    kReady,
    kError,
};

inline constexpr size_t kAiImageErrorTextLen = 48;

struct AiImageSnapshot {
    AiImageStatus status = AiImageStatus::kEmpty;
    uint32_t version = 0;
    char error[kAiImageErrorTextLen] = {};
};

bool ai_image_state_init();
uint32_t ai_image_state_version_load();
bool ai_image_snapshot_load(AiImageSnapshot *out);
// 仅在 ready 状态下复制 packed 1-bit 位图，调用方负责按契约尺寸准备缓冲。
bool ai_image_copy_bitmap(uint8_t *out, size_t out_len);
bool ai_image_publish_loading();
bool ai_image_publish_error(const char *error);
// 成功时接管 bits 的 PSRAM 所有权并递增版本，失败时释放 bits。
bool ai_image_publish_ready(uint8_t *bits);
