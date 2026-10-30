#pragma once
#include <algorithm>
#include <array>
#include <ranges>

#include "Config/InputConstants.h"
#include "Input/HotkeyCacheStore.h"
#include "Input/KeyStateStore.h"
#include "Input/SlotEdgeStore.h"

namespace Input::detail {

    [[nodiscard]] inline bool AnyEnabled(const std::array<int, 3>& a) {
        return (a[0] != -1) || (a[1] != -1) || (a[2] != -1);
    }

    [[nodiscard]] inline bool ComboContains(const std::array<int, 3>& combo, int code) {
        return std::ranges::find(combo, code) != combo.end();
    }

    template <class DownArr>
    [[nodiscard]] bool ComboDown(const std::array<int, 3>& combo, const DownArr& down) {
        if (!AnyEnabled(combo)) return false;
        return std::ranges::all_of(combo, [&](int code) {
            if (code == -1) return true;
            if (code < 0 || code >= kMaxCode) return false;
            return down[static_cast<std::size_t>(code)].load(std::memory_order_relaxed);
        });
    }

    template <class DownArr>
    [[nodiscard]] bool AnyComboKeyDown(const std::array<int, 3>& combo, const DownArr& down) {
        return std::ranges::any_of(combo, [&](int code) {
            if (code < 0 || code >= kMaxCode) return false;
            return down[static_cast<std::size_t>(code)].load(std::memory_order_relaxed);
        });
    }

    template <class DownArr, class AllowedFn>
    [[nodiscard]] bool ComboExclusiveNow(const std::array<int, 3>& combo, const DownArr& down,
                                         AllowedFn isAllowedExtra) {
        if (!AnyEnabled(combo)) return false;
        for (int code = 0; code < kMaxCode; ++code) {
            if (!down[static_cast<std::size_t>(code)].load(std::memory_order_relaxed)) continue;
            if (ComboContains(combo, code)) continue;
            if (isAllowedExtra(code)) continue;
            return false;
        }
        return true;
    }

    [[nodiscard]] inline bool SlotInModifierRange(int slotIndex, const IntegratedMagic::Config::ModifierBinding& m) {
        if (m.rangeStart < 0) return true;  // -1 = whole HUD
        return slotIndex >= m.rangeStart && slotIndex <= m.rangeEnd;
    }

    [[nodiscard]] inline bool IsModifierCode(
        int code, const std::array<IntegratedMagic::Config::ModifierBinding,
                                   IntegratedMagic::Config::kMaxModifiers>& mods) {
        if (code < 0) return false;
        for (const auto& m : mods)
            if (m.code == code) return true;
        return false;
    }

    // Gating rule: a combo fires when its non-modifier keys are held AND, for every valid
    // modifier, the modifier is held iff the slot is inside its range (so a held modifier
    // freezes out-of-range slots, and an in-range slot requires its modifier held). Modifier
    // codes that also appear inside the combo are skipped here — their held state is decided
    // by the modifier loop below, not by the combo itself.
    template <class DownArr>
    [[nodiscard]] bool SlotGated(const std::array<int, 3>& combo, const DownArr& down,
                                 const std::array<IntegratedMagic::Config::ModifierBinding,
                                                  IntegratedMagic::Config::kMaxModifiers>& mods,
                                 int slotIndex) {
        bool anyNonModifier = false;
        for (int code : combo) {
            if (code == -1) continue;
            if (IsModifierCode(code, mods)) continue;  // modifier — handled by the loop below
            anyNonModifier = true;
            if (code < 0 || code >= kMaxCode) return false;
            if (!down[static_cast<std::size_t>(code)].load(std::memory_order_relaxed)) return false;
        }
        if (!anyNonModifier) return false;  // combo has no non-modifier key

        for (const auto& m : mods) {
            if (m.code < 0 || m.code >= kMaxCode) continue;
            const bool inRange = SlotInModifierRange(slotIndex, m);
            const bool modDown = down[static_cast<std::size_t>(m.code)].load(std::memory_order_relaxed);
            if (inRange != modDown) return false;
        }
        return true;
    }

    void LoadHotkeyCache_FromConfig(HotkeyCacheStore& cache, SlotEdgeStore& slots);
    bool ConsumeHotkeyReloadRequest();

    [[nodiscard]] bool SlotComboDown(int slot, const HotkeyCacheStore& cache, const KeyStateStore& keys,
                                     const SlotEdgeStore& slots);
}