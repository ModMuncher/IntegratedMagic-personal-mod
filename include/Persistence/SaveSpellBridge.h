#pragma once
#include <string>

#include "PCH.h"
#include "Persistence/SaveSpellDB.h"

namespace IntegratedMagic {

    // 当前存档 key（无存档时为空）。供 MCM 预设导入等需要立即落盘栏位的地方使用。
    std::string GetCurrentSaveKey();

    // 把当前 ConfigAdapter 里的栏位快照立即写入当前存档的 SaveSpells.json。
    void SaveCurrentSlotsToCurrentSave();

    // 把给定栏位快照应用到当前配置（即时生效）并立即落盘到当前存档。
    void ApplyAndPersistSlots(const SaveSpellSlots& slots);
}
