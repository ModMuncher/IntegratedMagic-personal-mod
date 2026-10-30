#pragma once
#include <cstdint>
#include <unordered_set>

#include "PCH.h"

namespace IntegratedMagic {

    // 收集玩家"已知"法术/龙吼的 FormID 集合（SpellHotbar2 的 get_player_known_spells 方法）：
    // race 的 actor effects(SPLO) + actor base 的法术列表 + 运行时 addedSpells。
    // 与 pc->HasSpell / pc->HasShout 不同，此方法包含种族法术与基础法术，
    // 能正确识别建档即会的新手法术（如火舌术 Flames）。
    inline std::unordered_set<RE::FormID> CollectKnownFormIDs() {
        std::unordered_set<RE::FormID> out;
        auto* pc = RE::PlayerCharacter::GetSingleton();
        if (!pc) return out;

        auto add = [&](RE::TESForm* form) {
            if (form) out.insert(form->GetFormID());
        };

        if (auto* race = pc->GetRace()) {
            if (auto* fx = race->actorEffects) {
                for (std::uint32_t i = 0; i < fx->numSpells; ++i) add(fx->spells[i]);
                for (std::uint32_t i = 0; i < fx->numShouts; ++i) add(fx->shouts[i]);
            }
        }

        if (auto* base = pc->GetActorBase()) {
            if (auto* list = base->GetSpellList()) {
                for (std::uint32_t i = 0; i < list->numSpells; ++i) add(list->spells[i]);
                for (std::uint32_t i = 0; i < list->numShouts; ++i) add(list->shouts[i]);
            }
        }

        for (auto* spell : pc->GetActorRuntimeData().addedSpells) add(spell);

        return out;
    }

}  // namespace IntegratedMagic
