#pragma once
#include <array>

#include "Config/InputConstants.h"
#include "Config/Limits.h"
#include "Config/ModifierBinding.h"

namespace Input {

    struct SlotHotkeys {
        std::array<int, 3> kb{-1, -1, -1};
        std::array<int, 3> gp{-1, -1, -1};
    };

    struct HotkeyCacheStore {
        std::array<SlotHotkeys, kInputMaxSlots> slots{};
        SlotHotkeys hud{};
        std::array<IntegratedMagic::Config::ModifierBinding, IntegratedMagic::Config::kMaxModifiers> modifierKb{};
        std::array<IntegratedMagic::Config::ModifierBinding, IntegratedMagic::Config::kMaxModifiers> modifierGp{};
    };

}