#pragma once

#include <array>
#include <cstdint>

#include "Config/Limits.h"

namespace RE {
    class SpellItem;
    class TESForm;
}

namespace IntegratedMagic::HUD {

    inline constexpr int kMaxViewSlots = 64;

    enum class HoveredMagicType : int {
        None = 0,
        Spell,
        TwoHandedSpell,
        RightOnlySpell,
        LeftOnlySpell,
        Shout,
        Power,
    };

    struct SlotView {
        RE::SpellItem const* rightSpell{};
        RE::SpellItem const* leftSpell{};
        std::uint32_t rightSpellID{};
        std::uint32_t leftSpellID{};
        std::uint32_t shoutFormID{};
        RE::TESForm const* labelForm{};
        bool isTwoHanded{};

        bool hasSpells{};
        bool canCast{};
        bool onCooldown{};
        bool justFinishedCooldown{};
        float cooldownProgress{};

        std::array<int, 3> kbCodes{-1, -1, -1};
        std::array<int, 3> gpCodes{-1, -1, -1};

        // Modifier keys that gate this slot (scancodes / gamepad button indices).
        std::array<int, IntegratedMagic::Config::kMaxModifiers> gatingKbCodes{-1, -1, -1, -1};
        int gatingKbCount{0};
        std::array<int, IntegratedMagic::Config::kMaxModifiers> gatingGpCodes{-1, -1, -1, -1};
        int gatingGpCount{0};

        // Whether a modifier that gates this slot is currently held.
        bool modifierDown{false};
    };

    struct HudView {
        int slotCount{};
        int activeSlot{-1};
        bool spellSystemActive{};
        bool modifierHeld{};

        // Global modifier scancodes / gamepad buttons (used to suppress a modifier that is
        // also bound as a normal combo key, so it isn't drawn twice).
        std::array<int, IntegratedMagic::Config::kMaxModifiers> modifierKbCodes{-1, -1, -1, -1};
        std::array<int, IntegratedMagic::Config::kMaxModifiers> modifierGpCodes{-1, -1, -1, -1};

        HoveredMagicType hoveredMagicType{HoveredMagicType::None};

        std::array<SlotView, kMaxViewSlots> slots{};
    };
}