#pragma once
#include <cstdint>

#include "PCH.h"

namespace IntegratedMagic {

    // 19 个自动切换条件：8 基础姿态 × 潜行开关 + 收起武器 + 狼人 + 吸血鬼领主。
    enum class StanceCondition : std::uint8_t {
        Fist = 0,            // 空手
        DualWield = 1,       // 双持
        SwordShield = 2,     // 剑盾
        SpellSword = 3,      // 法术剑（一手剑一手法术）
        DualSpell = 4,       // 双手法术
        Bow = 5,             // 弓/弩
        TwoHanded = 6,       // 双手武器
        Staff = 7,           // 法杖
        FistSneak = 8,       // 空手（潜行）
        DualWieldSneak = 9,
        SwordShieldSneak = 10,
        SpellSwordSneak = 11,
        DualSpellSneak = 12,
        BowSneak = 13,
        TwoHandedSneak = 14,
        StaffSneak = 15,
        Sheathed = 16,       // 收起武器
        Werewolf = 17,       // 狼人
        VampireLord = 18,    // 吸血鬼领主
        kCount = 19,
    };

    // 8 个基础武器姿态（不含潜行/特殊）。
    enum class BaseStance : std::uint8_t {
        Fist = 0,
        DualWield = 1,
        SwordShield = 2,
        SpellSword = 3,
        DualSpell = 4,
        Bow = 5,
        TwoHanded = 6,
        Staff = 7,
        kCount = 8,
    };

    inline bool IsSneakCondition(StanceCondition c) {
        const auto v = static_cast<std::uint8_t>(c);
        return v >= 8 && v <= 15;
    }

    inline BaseStance ToBaseStance(StanceCondition c) {
        auto v = static_cast<std::uint8_t>(c);
        if (v >= 8 && v <= 15) v -= 8;
        return static_cast<BaseStance>(v);
    }

    // 狼人 / 吸血鬼领主的 race（用插件名+本地 FormID 查找，避免加载顺序问题）。
    inline RE::TESRace* GetWerewolfRace() {
        static RE::TESRace* race = [&]() -> RE::TESRace* {
            if (auto* dh = RE::TESDataHandler::GetSingleton()) {
                return dh->LookupForm<RE::TESRace>(0xCDD84, "Skyrim.esm");
            }
            return nullptr;
        }();
        return race;
    }

    inline RE::TESRace* GetVampireLordRace() {
        static RE::TESRace* race = [&]() -> RE::TESRace* {
            if (auto* dh = RE::TESDataHandler::GetSingleton()) {
                return dh->LookupForm<RE::TESRace>(0x283A, "Dawnguard.esm");
            }
            return nullptr;
        }();
        return race;
    }

    inline bool IsWerewolfTransformed(RE::PlayerCharacter* pc) {
        if (!pc) return false;
        const auto* race = GetWerewolfRace();
        return race != nullptr && pc->GetRace() == race;
    }

    inline bool IsVampireLordTransformed(RE::PlayerCharacter* pc) {
        if (!pc) return false;
        const auto* race = GetVampireLordRace();
        return race != nullptr && pc->GetRace() == race;
    }

    // 基础武器姿态检测（方案B：右手为主，同 SpellHotbar2）。
    inline BaseStance DetectBaseStance(RE::PlayerCharacter* pc) {
        if (!pc) return BaseStance::Fist;

        auto* right = pc->GetEquippedObject(false);
        auto* left = pc->GetEquippedObject(true);

        if (!right) return BaseStance::Fist;

        const auto rightType = right->GetFormType();

        if (rightType == RE::FormType::Weapon) {
            auto* w = right->As<RE::TESObjectWEAP>();
            if (!w) return BaseStance::Fist;

            switch (w->GetWeaponType()) {
                case RE::WEAPON_TYPE::kHandToHandMelee:
                    return BaseStance::Fist;
                case RE::WEAPON_TYPE::kTwoHandSword:
                case RE::WEAPON_TYPE::kTwoHandAxe:
                    return BaseStance::TwoHanded;
                case RE::WEAPON_TYPE::kStaff:
                    return BaseStance::Staff;  // 方案B：右手法杖 = 法杖（不看左手）
                case RE::WEAPON_TYPE::kBow:
                case RE::WEAPON_TYPE::kCrossbow:
                    return BaseStance::Bow;
                case RE::WEAPON_TYPE::kOneHandSword:
                case RE::WEAPON_TYPE::kOneHandDagger:
                case RE::WEAPON_TYPE::kOneHandAxe:
                case RE::WEAPON_TYPE::kOneHandMace: {
                    if (!left) return BaseStance::DualWield;  // 单手空 → 归双持（同 SpellHotbar2）
                    const auto leftType = left->GetFormType();
                    if (leftType == RE::FormType::Weapon) {
                        auto* wl = left->As<RE::TESObjectWEAP>();
                        if (wl && wl->IsMelee()) return BaseStance::DualWield;
                        return BaseStance::SpellSword;  // 左手非法杖武器（实际是法杖）→ 法术剑
                    }
                    if (leftType == RE::FormType::Armor) return BaseStance::SwordShield;  // 盾
                    if (leftType == RE::FormType::Spell) return BaseStance::SpellSword;
                    return BaseStance::DualWield;
                }
                default:
                    return BaseStance::Fist;
            }
        }

        if (rightType == RE::FormType::Spell) return BaseStance::DualSpell;  // 方案B：右手法术 = 双手法术

        return BaseStance::Fist;
    }

    // 检测当前完整姿态条件（供自动切换匹配）。
    inline StanceCondition DetectCurrentStance() {
        auto* pc = RE::PlayerCharacter::GetSingleton();
        if (!pc) return StanceCondition::Fist;

        if (IsWerewolfTransformed(pc)) return StanceCondition::Werewolf;
        if (IsVampireLordTransformed(pc)) return StanceCondition::VampireLord;

        if (!pc->AsActorState()->IsWeaponDrawn()) return StanceCondition::Sheathed;

        const bool sneak = pc->IsSneaking();
        const auto base = static_cast<std::uint8_t>(DetectBaseStance(pc));
        return static_cast<StanceCondition>(sneak ? base + 8 : base);
    }
}
