// 验证设置页共享布局坐标、容量和越界保护保持稳定。
#include "ui_settings_layout.h"

#include <assert.h>

int main()
{
    using namespace ui_settings_layout;

    static_assert(kSettingsListRowCount == 9,
                  "settings list must cover every secondary slot");
    static_assert(kSettingsGridCapacity == 10,
                  "settings compact grid must remain five rows by two columns");

    assert(kSettingsPrimaryX == 12);
    assert(kSettingsPrimaryW == 112);
    assert(kSettingsSecondaryX == 150);
    assert(kSettingsSecondaryW == 228);
    assert(kSettingsSecondaryH == 30);
    assert(kSettingsGridSwitchLabelRightPadding >=
           kSettingsGridColW - kSettingsGridSwitchDotXOffset +
               kSettingsGridSwitchLabelDotGap);

    const GridCell first = settings_grid_cell(0);
    const GridCell second = settings_grid_cell(1);
    const GridCell ninth = settings_grid_cell(8);
    assert(first.x == 150 && first.y == 66);
    assert(second.x == 267 && second.y == 66);
    assert(ninth.x == 150 && ninth.y == 222);

    assert(!settings_grid_index_valid(-1));
    assert(!settings_grid_index_valid(kSettingsGridCapacity));
    const GridCell invalid = settings_grid_cell(kSettingsGridCapacity);
    assert(invalid.x == -1 && invalid.y == -1);
    return 0;
}
