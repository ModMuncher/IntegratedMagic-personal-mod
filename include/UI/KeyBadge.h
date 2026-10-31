#pragma once

#include "Shared/InputConstants.h"

// 快捷键显示层的小工具：把「一个键码」翻译成栏位里要画的东西。
//
// 鼠标侧键（XBUTTON1/2，键码 259/260）在图标资源里没有独立键帽，这里复用
// M_Key_Dark.svg，由绘制层在键帽右侧补一个数字，读作 M4 / M5 —— 于是
// 「M5+1」「M5+B」这类组合的排布和 Shift+1 完全一样（一排键帽，宽度按各自占位累计）。
// 菜单里的文字名字同样统一成 M4 / M5，避免出现「Mouse Side 2」或裸数字 260。
namespace IntegratedMagic::KeyBadge {
    // 鼠标侧键（M4/M5）的键码。
    inline constexpr int kSide1 = kMouseButtonBase + 3;  // XBUTTON1 → M4
    inline constexpr int kSide2 = kMouseButtonBase + 4;  // XBUTTON2 → M5

    // 需要在 M 键帽右侧补的数字；其它键返回 nullptr。
    inline const char* SideDigit(int code) noexcept {
        if (code == kSide1) return "4";
        if (code == kSide2) return "5";
        return nullptr;
    }

    // 紧凑键名（菜单文本用）："M4" / "M5"；其它键返回 nullptr，由调用方走原本的名字。
    inline const char* CompactName(int code) noexcept {
        if (code == kSide1) return "M4";
        if (code == kSide2) return "M5";
        return nullptr;
    }

    // 数字（含与键帽之间的间隙）占键帽宽度的比例。
    inline constexpr float kDigitSlotRatio = 0.42f;
    // 数字字号占键帽高度的比例。
    inline constexpr float kDigitHeightRatio = 0.62f;

    // 该键在图标行里占的宽度：普通键帽就是一个 iconSize，侧键多出数字那一段。
    inline float EntryWidth(int code, float iconSize) noexcept {
        return SideDigit(code) ? iconSize * (1.f + kDigitSlotRatio) : iconSize;
    }
}
