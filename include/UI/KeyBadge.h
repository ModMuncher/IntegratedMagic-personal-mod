#pragma once

// 鼠标侧键（M4 / M5）在整套 UI 里的唯一事实来源。
//
// 绑定侧键时用的是原始键码 259 / 260（kMouseButtonBase + 3 / + 4），但显示要统一成
// 「M4」「M5」，并各有一张一体化键帽素材（M4_Key_Dark.svg / M5_Key_Dark.svg：
// 同一套键帽底图，图例由原版 M 与 4/5 的字形缩放拼成，见 tools/gen_sidekey_svg.py）。
// 菜单文字、悬停提示、修饰键列表都从这里取名，避免各处各写一套。

#include <Shared/InputConstants.h>

namespace IntegratedMagic::KeyBadge {

    inline constexpr int kSide1 = kMouseButtonBase + 3;  // XBUTTON1 → M4
    inline constexpr int kSide2 = kMouseButtonBase + 4;  // XBUTTON2 → M5

    // 紧凑名（菜单/提示用）：侧键返回 "M4" / "M5"，其它键返回 nullptr。
    [[nodiscard]] inline const char* CompactName(int code) {
        switch (code) {
            case kSide1: return "M4";
            case kSide2: return "M5";
            default:     return nullptr;
        }
    }

    // 键帽素材文件名：侧键返回对应的整键图案，其它键返回 nullptr（走通用查表）。
    [[nodiscard]] inline const char* IconFile(int code) {
        switch (code) {
            case kSide1: return "M4_Key_Dark.svg";
            case kSide2: return "M5_Key_Dark.svg";
            default:     return nullptr;
        }
    }

}  // namespace IntegratedMagic::KeyBadge
