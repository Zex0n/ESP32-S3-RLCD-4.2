// 验证工作页 v4/v5/v6 到 v7 的 mask 与顺序迁移规则。
#include "network_page_storage_policy.h"

#include <cassert>
#include <cstring>

int main()
{
    static_assert(network_page_storage::kLegacyV4KnownPageMask == 0x3f);
    static_assert(network_page_storage::kLegacyV5KnownPageMask == 0x7f);
    static_assert(network_page_storage::kLegacyV6KnownPageMask == 0xff);
    static_assert(network_page_storage::kCurrentKnownPageMask == 0x1ff);
    static_assert(network_page_storage::migrate_v4_page_mask(0x00) == 0x40);
    static_assert(network_page_storage::migrate_v4_page_mask(0x3f) == 0x7f);
    static_assert(network_page_storage::migrate_v5_page_mask(0x00) == 0x180);
    static_assert(network_page_storage::migrate_v5_page_mask(0x7f) == 0x1ff);
    static_assert(network_page_storage::migrate_v6_page_mask(0x00) == 0x100);
    static_assert(network_page_storage::migrate_v6_page_mask(0xff) == 0x1ff);

    const uint8_t legacy_v4_order[] = {2, 0, 1, 3, 4, 5};
    const uint8_t expected_v4_order[] = {2, 0, 1, 3, 4, 5, 6, 7, 8};
    uint8_t current_order[kWorkPageCount] = {};
    assert(network_page_storage::migrate_v4_page_order(legacy_v4_order,
                                                       sizeof(legacy_v4_order),
                                                       current_order,
                                                       sizeof(current_order)));
    assert(memcmp(current_order, expected_v4_order, sizeof(expected_v4_order)) == 0);

    const uint8_t legacy_v5_order[] = {2, 0, 1, 3, 4, 5, 6};
    const uint8_t expected_v5_order[] = {2, 0, 1, 3, 4, 5, 6, 7, 8};
    assert(network_page_storage::migrate_v5_page_order(legacy_v5_order,
                                                       sizeof(legacy_v5_order),
                                                       current_order,
                                                       sizeof(current_order)));
    assert(memcmp(current_order, expected_v5_order, sizeof(expected_v5_order)) == 0);

    const uint8_t legacy_v6_order[] = {1, 0, 2, 3, 4, 5, 6, 7};
    const uint8_t expected_v6_order[] = {1, 0, 2, 3, 4, 5, 6, 7, 8};
    assert(network_page_storage::migrate_v6_page_order(legacy_v6_order,
                                                       sizeof(legacy_v6_order),
                                                       current_order,
                                                       sizeof(current_order)));
    assert(memcmp(current_order, expected_v6_order, sizeof(expected_v6_order)) == 0);

    uint8_t untouched[kWorkPageCount] = {9, 9, 9, 9, 9, 9, 9, 9, 9};
    assert(!network_page_storage::migrate_v4_page_order(nullptr,
                                                        sizeof(legacy_v4_order),
                                                        untouched,
                                                        sizeof(untouched)));
    assert(!network_page_storage::migrate_v4_page_order(legacy_v4_order,
                                                        sizeof(legacy_v4_order) - 1,
                                                        untouched,
                                                        sizeof(untouched)));
    assert(!network_page_storage::migrate_v4_page_order(legacy_v4_order,
                                                        sizeof(legacy_v4_order),
                                                        untouched,
                                                        sizeof(untouched) - 1));
    assert(!network_page_storage::migrate_v6_page_order(legacy_v6_order,
                                                        sizeof(legacy_v6_order) - 1,
                                                        untouched,
                                                        sizeof(untouched)));
    for (uint8_t value : untouched) {
        assert(value == 9);
    }
    return 0;
}
