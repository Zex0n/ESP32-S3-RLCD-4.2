// 定义工作页 NVS 版本迁移使用的纯计算规则。
#pragma once

#include "work_page_ids.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace network_page_storage {
inline constexpr size_t kLegacyV4WorkPageCount = kWorkPageHistory + 1;
inline constexpr size_t kLegacyV5WorkPageCount = kWorkPageXiaozhiAI + 1;
inline constexpr size_t kLegacyV6WorkPageCount = kWorkPageAggregateClock + 1;
inline constexpr uint8_t kLegacyV4KnownPageMask =
    static_cast<uint8_t>((1U << kLegacyV4WorkPageCount) - 1U);
inline constexpr uint8_t kLegacyV5KnownPageMask =
    static_cast<uint8_t>((1U << kLegacyV5WorkPageCount) - 1U);
inline constexpr uint8_t kLegacyV6KnownPageMask =
    static_cast<uint8_t>((1U << kLegacyV6WorkPageCount) - 1U);
inline constexpr uint16_t kCurrentKnownPageMask =
    static_cast<uint16_t>((1U << kWorkPageCount) - 1U);

constexpr uint8_t migrate_v4_page_mask(uint8_t legacy_mask)
{
    return static_cast<uint8_t>(legacy_mask | (1U << kWorkPageXiaozhiAI));
}

constexpr uint16_t migrate_v5_page_mask(uint8_t legacy_mask)
{
    return static_cast<uint16_t>(legacy_mask | (1U << kWorkPageAggregateClock) |
                                 (1U << kWorkPageAiImage));
}

constexpr uint16_t migrate_v6_page_mask(uint8_t legacy_mask)
{
    return static_cast<uint16_t>(legacy_mask | (1U << kWorkPageAiImage));
}

inline bool migrate_v4_page_order(const uint8_t *legacy_order,
                                  size_t legacy_order_size,
                                  uint8_t *current_order,
                                  size_t current_order_size)
{
    if (!legacy_order || legacy_order_size != kLegacyV4WorkPageCount ||
        !current_order || current_order_size != kWorkPageCount) {
        return false;
    }
    memcpy(current_order, legacy_order, legacy_order_size);
    current_order[kWorkPageXiaozhiAI] = kWorkPageXiaozhiAI;
    current_order[kWorkPageAggregateClock] = kWorkPageAggregateClock;
    current_order[kWorkPageAiImage] = kWorkPageAiImage;
    return true;
}

inline bool migrate_v5_page_order(const uint8_t *legacy_order,
                                  size_t legacy_order_size,
                                  uint8_t *current_order,
                                  size_t current_order_size)
{
    if (!legacy_order || legacy_order_size != kLegacyV5WorkPageCount ||
        !current_order || current_order_size != kWorkPageCount) {
        return false;
    }
    memcpy(current_order, legacy_order, legacy_order_size);
    current_order[kWorkPageAggregateClock] = kWorkPageAggregateClock;
    current_order[kWorkPageAiImage] = kWorkPageAiImage;
    return true;
}

inline bool migrate_v6_page_order(const uint8_t *legacy_order,
                                  size_t legacy_order_size,
                                  uint8_t *current_order,
                                  size_t current_order_size)
{
    if (!legacy_order || legacy_order_size != kLegacyV6WorkPageCount ||
        !current_order || current_order_size != kWorkPageCount) {
        return false;
    }
    memcpy(current_order, legacy_order, legacy_order_size);
    current_order[kWorkPageAiImage] = kWorkPageAiImage;
    return true;
}

static_assert(kWorkPageXiaozhiAI == static_cast<int>(kLegacyV4WorkPageCount),
              "v5 migration expects Xiaozhi AI after every v4 page");
static_assert(kWorkPageAggregateClock == static_cast<int>(kLegacyV5WorkPageCount),
              "v6 migration expects aggregate clock after every v5 page");
static_assert(kWorkPageAiImage == static_cast<int>(kLegacyV6WorkPageCount),
              "v7 migration expects the AI image page after every v6 page");
static_assert(kWorkPageCount == kWorkPageAiImage + 1,
              "v7 storage expects the AI image page to be the final page");
static_assert((kLegacyV4KnownPageMask & (1U << kWorkPageXiaozhiAI)) == 0,
              "v4 mask must not contain the Xiaozhi AI page");
static_assert((kLegacyV5KnownPageMask & (1U << kWorkPageAggregateClock)) == 0,
              "v5 mask must not contain the aggregate clock page");
static_assert((kLegacyV6KnownPageMask & (1U << kWorkPageAiImage)) == 0,
              "v6 mask must not contain the AI image page");
} // namespace network_page_storage
