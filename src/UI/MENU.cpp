#include "UI/Menu.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "Config/ConfigAdapter.h"
#include "Config/Limits.h"
#include "Config/ModifierBinding.h"
#include "Config/Notifications.h"
#include "Config/StyleConfig.h"
#include "PCH.h"
#include "Persistence/PresetDB.h"
#include "Persistence/SaveSpellBridge.h"
#include "Persistence/SpellSettingsDB.h"
#include "SKSEMenuFramework.h"
#include "Shared/CaptureState.h"
#include "Shared/InputConstants.h"
#include "Shared/KnownSpells.h"
#include "Shared/SpellSettings.h"
#include "Shared/SpellType.h"
#include "Shared/StanceType.h"
#include "UI/KeyBadge.h"
#include "UI/PinyinInitials.h"
#include "UI/PolyFill.h"
#include "UI/SlotLayout.h"
#include "UI/Strings.h"
#include "UI/TextureManager.h"

namespace {
    // 把法术名（UTF-8）转成"可搜索串"：汉字→拼音首字母（小写），
    // ASCII 字母/数字原样保留（字母转小写），其余字符跳过。
    // 这样玩家输入英文字母（拼音首字母，如 "hs"→火舌术、"zy"→治愈术）
    // 即可搜索，无需中文输入法。
    std::string ToPinyinSearchKey(const std::string& utf8) {
        std::string out;
        out.reserve(utf8.size());
        for (std::size_t i = 0; i < utf8.size();) {
            const unsigned char c = static_cast<unsigned char>(utf8[i]);
            if (c < 0x80) {
                if (c >= 'A' && c <= 'Z') out += static_cast<char>(c + 32);
                else if (c >= 'a' && c <= 'z') out += static_cast<char>(c);
                else if (c >= '0' && c <= '9') out += static_cast<char>(c);
                ++i;
                continue;
            }
            char32_t cp = 0;
            int len = 0;
            if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; len = 1; }
            else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; len = 2; }
            else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; len = 3; }
            else { ++i; continue; }
            bool ok = true;
            for (int k = 1; k <= len; ++k) {
                if (i + k >= utf8.size() || (static_cast<unsigned char>(utf8[i + k]) & 0xC0) != 0x80) { ok = false; break; }
                cp = static_cast<char32_t>((cp << 6) | (static_cast<unsigned char>(utf8[i + k]) & 0x3F));
            }
            if (!ok) { ++i; continue; }
            i += static_cast<std::size_t>(len + 1);
            const char init = IntegratedMagic::UI::PinyinInitial(cp);
            if (init != 0) out += init;
        }
        return out;
    }

    struct FieldCaptureState {
        std::atomic<int>* field{nullptr};
        bool wantKeyboard{true};
        bool active{false};
    };

    bool g_pending = false;
    constexpr int kHudPopupSlot = -1;
    constexpr int kModifierSlot = -2;
    int g_selectedSlot = 0;
    FieldCaptureState g_fieldCapture{};

    struct ModifierRangePickerState {
        bool active = false;
        bool wantKeyboard = true;
        int pendingCode = -1;
        int firstPick = -1;
        int editIndex = -1;  // -1 = add new modifier; >=0 = edit the modifier at this index
    };
    ModifierRangePickerState g_rangePicker{};
    bool g_rangePickerFocusRequested = false;  // 点击设置修饰键/编辑范围时置位，弹窗 Begin 后聚焦到最前

    bool g_conflictPopupOpen = false;
    std::string g_conflictMessage;

    // 预设栏状态
    char g_presetNameBuf[64] = "";
    bool g_presetMessageOpen = false;
    std::string g_presetMessage;
    bool g_exportPopupOpen = false;
    bool g_exportFocusRequested = false;  // 点击"导出预设"时置位，弹窗 Begin 后聚焦到最前
    bool g_previewOpen = false;
    std::string g_previewPresetName;
    bool g_previewFocusRequested = false;  // 点击"预览"时置位，弹窗 Begin 后聚焦到最前

    inline void ShowPresetMessage(const std::string& msg) {
        g_presetMessage = msg;
        g_presetMessageOpen = true;
    }

    // 19 个自动切换条件的本地化显示名。
    std::string StanceConditionName(IntegratedMagic::StanceCondition c) {
        namespace S = IntegratedMagic::Strings;
        switch (c) {
            case IntegratedMagic::StanceCondition::Fist: return S::Get("Stance_Fist", "Fists");
            case IntegratedMagic::StanceCondition::DualWield: return S::Get("Stance_DualWield", "Dual wield");
            case IntegratedMagic::StanceCondition::SwordShield: return S::Get("Stance_SwordShield", "Sword & shield");
            case IntegratedMagic::StanceCondition::SpellSword: return S::Get("Stance_SpellSword", "Spell & sword");
            case IntegratedMagic::StanceCondition::DualSpell: return S::Get("Stance_DualSpell", "Dual spells");
            case IntegratedMagic::StanceCondition::Bow: return S::Get("Stance_Bow", "Bow / Crossbow");
            case IntegratedMagic::StanceCondition::TwoHanded: return S::Get("Stance_TwoHanded", "Two-handed");
            case IntegratedMagic::StanceCondition::Staff: return S::Get("Stance_Staff", "Staff");
            case IntegratedMagic::StanceCondition::FistSneak: return S::Get("Stance_FistSneak", "Fists (sneak)");
            case IntegratedMagic::StanceCondition::DualWieldSneak: return S::Get("Stance_DualWieldSneak", "Dual wield (sneak)");
            case IntegratedMagic::StanceCondition::SwordShieldSneak: return S::Get("Stance_SwordShieldSneak", "Sword & shield (sneak)");
            case IntegratedMagic::StanceCondition::SpellSwordSneak: return S::Get("Stance_SpellSwordSneak", "Spell & sword (sneak)");
            case IntegratedMagic::StanceCondition::DualSpellSneak: return S::Get("Stance_DualSpellSneak", "Dual spells (sneak)");
            case IntegratedMagic::StanceCondition::BowSneak: return S::Get("Stance_BowSneak", "Bow / Crossbow (sneak)");
            case IntegratedMagic::StanceCondition::TwoHandedSneak: return S::Get("Stance_TwoHandedSneak", "Two-handed (sneak)");
            case IntegratedMagic::StanceCondition::StaffSneak: return S::Get("Stance_StaffSneak", "Staff (sneak)");
            case IntegratedMagic::StanceCondition::Sheathed: return S::Get("Stance_Sheathed", "Weapon sheathed");
            case IntegratedMagic::StanceCondition::Werewolf: return S::Get("Stance_Werewolf", "Werewolf");
            case IntegratedMagic::StanceCondition::VampireLord: return S::Get("Stance_VampireLord", "Vampire lord");
            default: return "?";
        }
    }

    // 组装 19 条件下拉框的字符串（用 \0 分隔）。
    std::string BuildStanceComboNames() {
        std::string out;
        for (int i = 0; i < static_cast<int>(IntegratedMagic::StanceCondition::kCount); ++i) {
            out += StanceConditionName(static_cast<IntegratedMagic::StanceCondition>(i));
            out += '\0';
        }
        return out;
    }

    inline int ClampMinusOne(int v) { return (v < -1) ? -1 : v; }

    inline bool IsModifierKey(const IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int code) {
        if (code < 0) return false;
        const auto& mods = wantKeyboard ? cfg.modifierKeyboard : cfg.modifierGamepad;
        return std::any_of(mods.begin(), mods.end(), [&](const auto& m) { return m.code == code; });
    }

    // Localize a key name: "Left Stick" -> Key_Left_Stick -> Strings.txt lookup.
    [[nodiscard]] std::string LocKey(const std::string& english) {
        std::string key;
        key.reserve(english.size() + 4);
        for (char c : english) {
            if (c == ' ')      key += '_';
            else if (c == '*') key += "Star";
            else if (c == '-') key += "Minus";
            else if (c == '+') key += "Plus";
            else if (c == '.') key += "Dot";
            else if (c == '/') key += "Slash";
            else               key += c;
        }
        return IntegratedMagic::Strings::Get("Key_" + key, english);
    }

    std::string KeyNameFromCode(int code, bool wantKeyboard) {
        if (!wantKeyboard) {
            const int idx = -code - 2;
            static constexpr const char* kNames[] = {"Up", "Down", "Left", "Right", "Start", "Back", "Left Stick", "Right Stick",
                                                     "LB", "RB", "A",   "B",   "X",     "Y",   "LT",    "RT"};
            if (idx >= 0 && idx < 16) return LocKey(kNames[idx]);
            return std::format("Button {}", code);
        }

        if (code >= kMouseButtonBase) {
            // 鼠标侧键 1/2（259/260）统一叫 M4 / M5，与栏位里「M 键帽 + 数字」的显示一致。
            if (const char* compact = IntegratedMagic::KeyBadge::CompactName(code)) return compact;
            static constexpr const char* kMouse[] = {"Mouse Left", "Mouse Right", "Mouse Middle"};
            const int idx = code - kMouseButtonBase;
            if (idx >= 0 && idx < 3) return LocKey(kMouse[idx]);
            return std::format("Mouse {}", code - kMouseButtonBase);
        }

        if (code >= 0x3B && code <= 0x44) return std::format("F{}", code - 0x3B + 1);

        switch (code) {
            // Letters (DIK scancodes follow keyboard layout order, not ASCII order).
            case 0x10: return "Q";
            case 0x11: return "W";
            case 0x12: return "E";
            case 0x13: return "R";
            case 0x14: return "T";
            case 0x15: return "Y";
            case 0x16: return "U";
            case 0x17: return "I";
            case 0x18: return "O";
            case 0x19: return "P";
            case 0x1E: return "A";
            case 0x1F: return "S";
            case 0x20: return "D";
            case 0x21: return "F";
            case 0x22: return "G";
            case 0x23: return "H";
            case 0x24: return "J";
            case 0x25: return "K";
            case 0x26: return "L";
            case 0x2C: return "Z";
            case 0x2D: return "X";
            case 0x2E: return "C";
            case 0x2F: return "V";
            case 0x30: return "B";
            case 0x31: return "N";
            case 0x32: return "M";
            // Number row.
            case 0x02: return "1";
            case 0x03: return "2";
            case 0x04: return "3";
            case 0x05: return "4";
            case 0x06: return "5";
            case 0x07: return "6";
            case 0x08: return "7";
            case 0x09: return "8";
            case 0x0A: return "9";
            case 0x0B: return "0";
            case 0x01: return "Esc";
            case 0x0C: return "-";
            case 0x0D: return "=";
            case 0x0E: return LocKey("Backspace");
            case 0x0F: return "Tab";
            case 0x1A: return "[";
            case 0x1B: return "]";
            case 0x1C: return LocKey("Enter");
            case 0x1D: return "Ctrl";
            case 0x27: return ";";
            case 0x28: return "'";
            case 0x29: return "`";
            case 0x2A: return "Shift";
            case 0x2B: return "\\";
            case 0x33: return ",";
            case 0x34: return ".";
            case 0x35: return "/";
            case 0x36: return "Shift";
            case 0x37: return LocKey("Numpad *");
            case 0x38: return "Alt";
            case 0x39: return LocKey("Space");
            case 0x3A: return "CapsLock";
            case 0x45: return "NumLock";
            case 0x46: return "ScrollLock";
            case 0x47: return LocKey("Numpad 7");
            case 0x48: return LocKey("Numpad 8");
            case 0x49: return LocKey("Numpad 9");
            case 0x4A: return LocKey("Numpad -");
            case 0x4B: return LocKey("Numpad 4");
            case 0x4C: return LocKey("Numpad 5");
            case 0x4D: return LocKey("Numpad 6");
            case 0x4E: return LocKey("Numpad +");
            case 0x4F: return LocKey("Numpad 1");
            case 0x50: return LocKey("Numpad 2");
            case 0x51: return LocKey("Numpad 3");
            case 0x52: return LocKey("Numpad 0");
            case 0x53: return LocKey("Numpad .");
            case 0x57: return "F11";
            case 0x58: return "F12";
            case 0x9C: return LocKey("Numpad Enter");
            case 0x9D: return "Ctrl";
            case 0xB5: return LocKey("Numpad /");
            case 0xB8: return "Alt";
            case 0xC7: return "Home";
            case 0xC8: return LocKey("Up");
            case 0xC9: return "PgUp";
            case 0xCB: return LocKey("Left");
            case 0xCD: return LocKey("Right");
            case 0xCF: return "End";
            case 0xD0: return LocKey("Down");
            case 0xD1: return "PgDn";
            case 0xD2: return "Insert";
            case 0xD3: return "Delete";
            default: return std::format("Key {}", code);
        }
    }

    inline void DrawAtomicIntInput(const std::string& label, std::atomic<int>& atom, bool& dirty,
                                   float width = 150.0f) {
        int v = atom.load(std::memory_order_relaxed);
        ImGuiMCP::SetNextItemWidth(width);
        if (ImGuiMCP::InputInt(label.c_str(), &v)) {
            v = ClampMinusOne(v);
            atom.store(v, std::memory_order_relaxed);
            dirty = true;
        }
    }

    void ClearSlotData(IntegratedMagic::MagicConfig& cfg, int slot) {
        auto& adapter = IntegratedMagic::Config::MagicConfigAdapter::Get();
        adapter.SetSpell(slot, true, 0u);
        adapter.SetSpell(slot, false, 0u);
        adapter.SetShout(slot, 0u);

        const auto idx = static_cast<std::size_t>(slot);
        auto& icfg = cfg.slotInput[idx];
        icfg.KeyboardScanCode1.store(-1, std::memory_order_relaxed);
        icfg.KeyboardScanCode2.store(-1, std::memory_order_relaxed);
        icfg.KeyboardScanCode3.store(-1, std::memory_order_relaxed);
        icfg.GamepadButton1.store(-1, std::memory_order_relaxed);
        icfg.GamepadButton2.store(-1, std::memory_order_relaxed);
        icfg.GamepadButton3.store(-1, std::memory_order_relaxed);
    }

    bool SlotHasHotkey(const IntegratedMagic::InputConfig& icfg) {
        return icfg.KeyboardScanCode1.load(std::memory_order_relaxed) != -1 ||
               icfg.GamepadButton1.load(std::memory_order_relaxed) != -1;
    }

    // 清除某个键的全部修饰记录——连同它整段管理范围（覆盖或清除修饰键时按此处理）。
    void UnmarkKeyModifier(IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int code) {
        if (code < 0) return;
        auto& mods = wantKeyboard ? cfg.modifierKeyboard : cfg.modifierGamepad;
        for (auto& m : mods) {
            if (m.code != code) continue;
            m.code = -1;
            m.rangeStart = -1;
            m.rangeEnd = -1;
        }
    }

    // 该键所有管理范围的可读文本（栏位从 1 起算；整条 HUD 显示 1-N）。
    std::string ModifierRangeText(const IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int code) {
        const auto& mods = wantKeyboard ? cfg.modifierKeyboard : cfg.modifierGamepad;
        const int n = static_cast<int>(cfg.SlotCount());
        std::string out;
        for (const auto& m : mods) {
            if (m.code != code) continue;
            const int a = (m.rangeStart < 0) ? 1 : m.rangeStart + 1;
            const int b = (m.rangeStart < 0) ? n : m.rangeEnd + 1;
            if (!out.empty()) out += "、";
            out += std::format("{}-{}", a, b);
        }
        return out;
    }

    // 控制页左侧列表只在「修饰键的起点栏位」上金色，所以要看 rangeStart 而不是覆盖范围。
    inline bool SlotIsModifierStart(const IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int slot) {
        if (slot < 0) return false;
        const auto& mods = wantKeyboard ? cfg.modifierKeyboard : cfg.modifierGamepad;
        for (const auto& m : mods)
            if (m.code >= 0 && m.rangeStart == slot) return true;
        return false;
    }

    void AppendSlotIfBound(std::string& out, int slot, const std::atomic<int>* exceptField,
                           const std::atomic<int>& f0, const std::atomic<int>& f1, const std::atomic<int>& f2,
                           int code) {
        const bool hit = (&f0 != exceptField && f0.load(std::memory_order_relaxed) == code) ||
                         (&f1 != exceptField && f1.load(std::memory_order_relaxed) == code) ||
                         (&f2 != exceptField && f2.load(std::memory_order_relaxed) == code);
        if (!hit) return;
        if (!out.empty()) out += "、";
        out += std::to_string(slot + 1);
    }

    // 这个键还作为普通键绑在哪些**别的**栏位上。
    // 本魔法栏（exceptSlot）整栏跳过：玩家在某个栏位上绑普通键再点修饰，本身就是这栏的键，
    // 不应该弹确认；只有别的栏位也用了这个键才需要问。
    std::string OtherBindingSlotText(const IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int code,
                                     const std::atomic<int>* exceptField, int exceptSlot) {
        std::string out;
        const int n = static_cast<int>(cfg.SlotCount());
        for (int i = 0; i < n; ++i) {
            if (i == exceptSlot) continue;
            const auto& s = cfg.slotInput[static_cast<std::size_t>(i)];
            if (wantKeyboard)
                AppendSlotIfBound(out, i, exceptField, s.KeyboardScanCode1, s.KeyboardScanCode2, s.KeyboardScanCode3,
                                  code);
            else
                AppendSlotIfBound(out, i, exceptField, s.GamepadButton1, s.GamepadButton2, s.GamepadButton3, code);
        }
        return out;
    }

    // 修饰键独占优先级更高：确认后把该键在其它栏位的普通键绑定全部解除（保留本栏位）。
    void ClearOtherBindings(IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int code,
                            const std::atomic<int>* exceptField, int exceptSlot) {
        const int n = static_cast<int>(cfg.SlotCount());
        for (int i = 0; i < n; ++i) {
            if (i == exceptSlot) continue;
            auto& s = cfg.slotInput[static_cast<std::size_t>(i)];
            if (wantKeyboard) {
                if (&s.KeyboardScanCode1 != exceptField && s.KeyboardScanCode1.load(std::memory_order_relaxed) == code)
                    s.KeyboardScanCode1.store(-1, std::memory_order_relaxed);
                if (&s.KeyboardScanCode2 != exceptField && s.KeyboardScanCode2.load(std::memory_order_relaxed) == code)
                    s.KeyboardScanCode2.store(-1, std::memory_order_relaxed);
                if (&s.KeyboardScanCode3 != exceptField && s.KeyboardScanCode3.load(std::memory_order_relaxed) == code)
                    s.KeyboardScanCode3.store(-1, std::memory_order_relaxed);
            } else {
                if (&s.GamepadButton1 != exceptField && s.GamepadButton1.load(std::memory_order_relaxed) == code)
                    s.GamepadButton1.store(-1, std::memory_order_relaxed);
                if (&s.GamepadButton2 != exceptField && s.GamepadButton2.load(std::memory_order_relaxed) == code)
                    s.GamepadButton2.store(-1, std::memory_order_relaxed);
                if (&s.GamepadButton3 != exceptField && s.GamepadButton3.load(std::memory_order_relaxed) == code)
                    s.GamepadButton3.store(-1, std::memory_order_relaxed);
            }
        }
    }

    // 把某个键在指定栏位上的普通键绑定清成未绑定（槽位行里 D 按钮的语义）。
    // 用于「清除修饰键」时彻底还原：修饰关系没了，原来那个绑定槽也不该留下一个普通键。
    // slot < 0 表示老配置里没有起点信息的"整条 HUD"修饰键，此时按全栏位清该键。
    void ClearBindingOfCodeAtSlot(IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int code, int slot) {
        if (code < 0) return;
        const int n = static_cast<int>(cfg.SlotCount());
        const int first = (slot >= 0 && slot < n) ? slot : 0;
        const int last = (slot >= 0 && slot < n) ? slot : n - 1;
        for (int i = first; i <= last; ++i) {
            auto& s = cfg.slotInput[static_cast<std::size_t>(i)];
            if (wantKeyboard) {
                if (s.KeyboardScanCode1.load(std::memory_order_relaxed) == code)
                    s.KeyboardScanCode1.store(-1, std::memory_order_relaxed);
                if (s.KeyboardScanCode2.load(std::memory_order_relaxed) == code)
                    s.KeyboardScanCode2.store(-1, std::memory_order_relaxed);
                if (s.KeyboardScanCode3.load(std::memory_order_relaxed) == code)
                    s.KeyboardScanCode3.store(-1, std::memory_order_relaxed);
            } else {
                if (s.GamepadButton1.load(std::memory_order_relaxed) == code)
                    s.GamepadButton1.store(-1, std::memory_order_relaxed);
                if (s.GamepadButton2.load(std::memory_order_relaxed) == code)
                    s.GamepadButton2.store(-1, std::memory_order_relaxed);
                if (s.GamepadButton3.load(std::memory_order_relaxed) == code)
                    s.GamepadButton3.store(-1, std::memory_order_relaxed);
            }
        }
    }

    // 需要玩家二次确认的动作：覆盖/清除带管理范围的修饰键、把已绑普通键的键改成修饰键。
    struct PendingConfirm {
        enum class Kind { None, OverwriteModifier, ClearModifier, MarkModifier } kind = Kind::None;
        std::atomic<int>* field = nullptr;
        bool wantKeyboard = true;
        int oldCode = -1;
        int newCode = -1;
        int slot = -1;  // 触发确认的魔法栏位（MarkModifier 用它跳过本栏）
        std::string message;
    };
    PendingConfirm g_pendingConfirm{};

    void RequestConfirm(PendingConfirm::Kind kind, std::atomic<int>* field, bool wantKeyboard, int oldCode,
                        int newCode, std::string message) {
        g_pendingConfirm.kind = kind;
        g_pendingConfirm.field = field;
        g_pendingConfirm.wantKeyboard = wantKeyboard;
        g_pendingConfirm.oldCode = oldCode;
        g_pendingConfirm.newCode = newCode;
        g_pendingConfirm.slot = g_selectedSlot;
        g_pendingConfirm.message = std::move(message);
    }

    void CancelFieldCapture() {
        if (g_fieldCapture.active) {
            CaptureState::Get().Cancel();
            CaptureState::Get().captureActive.store(false, std::memory_order_relaxed);
            g_fieldCapture = {};
        }
    }

    void DrawKeyValueCapture(std::atomic<int>& field, bool wantKeyboard, bool& dirty, int rowPos = 0,
                             IntegratedMagic::MagicConfig* cfg = nullptr) {
        ImGuiMCP::PushID(static_cast<void*>(&field));

        ImGuiMCP::SetNextItemWidth(70.0f);
        const int boundBefore = field.load(std::memory_order_relaxed);
        if (int v = boundBefore; ImGuiMCP::InputInt("##v", &v, 0, 0)) {
            v = ClampMinusOne(v);
            if (v != -1 && cfg && IsModifierKey(*cfg, wantKeyboard, v)) {
                g_conflictMessage = IntegratedMagic::Strings::Get("Conflict_ModifierKey",
                                                                  "This key is a modifier; it cannot also be a normal binding.");
                g_conflictPopupOpen = true;
            } else if (cfg && v != boundBefore && boundBefore != -1 && IsModifierKey(*cfg, wantKeyboard, boundBefore)) {
                // 这个栏位本身就是一个带管理范围的修饰键：覆盖它必须把该键连同它的整段管理范围
                // 一起清掉，所以先弹确认，玩家点确定后才真正写入新键。
                const std::string oldName = KeyNameFromCode(boundBefore, wantKeyboard);
                const std::string ranges = ModifierRangeText(*cfg, wantKeyboard, boundBefore);
                const std::string format = IntegratedMagic::Strings::Get(
                    "Confirm_RebindModifier", "This binding slot holds modifier {} (range {}); overwrite it?");
                RequestConfirm(PendingConfirm::Kind::OverwriteModifier, &field, wantKeyboard, boundBefore, v,
                               std::vformat(format, std::make_format_args(oldName, ranges)));
            } else {
                field.store(v, std::memory_order_relaxed);
                dirty = true;
            }
        }
        if (ImGuiMCP::IsItemHovered()) {
            // 数字框只能显示原始键码（鼠标侧键即 259/260）；悬停时补一句可读键名（M4/M5）。
            if (const int cur = field.load(std::memory_order_relaxed); cur != -1)
                ImGuiMCP::SetTooltip("%s", KeyNameFromCode(cur, wantKeyboard).c_str());
        }
        ImGuiMCP::SameLine();

        if (const bool isThis = g_fieldCapture.active && g_fieldCapture.field == &field; isThis) {
            if (const int encoded = CaptureState::Get().Poll(); encoded != -1) {
                const bool gotKb = (encoded >= 0);
                if (gotKb == wantKeyboard) {
                    const int val = wantKeyboard ? encoded : -(encoded + 2);
                    if (val != -1 && cfg && IsModifierKey(*cfg, wantKeyboard, val)) {
                        g_conflictMessage = IntegratedMagic::Strings::Get("Conflict_ModifierKey",
                                                                          "This key is a modifier; it cannot also be a normal binding.");
                        g_conflictPopupOpen = true;
                    } else {
                        const int oldVal = field.load(std::memory_order_relaxed);
                        if (cfg && val != oldVal && oldVal != -1 && IsModifierKey(*cfg, wantKeyboard, oldVal)) {
                            // 同输入框路径：覆盖修饰键栏位要先确认，确定后连它的管理范围一起清掉。
                            const std::string oldName = KeyNameFromCode(oldVal, wantKeyboard);
                            const std::string ranges = ModifierRangeText(*cfg, wantKeyboard, oldVal);
                            const std::string format = IntegratedMagic::Strings::Get(
                                "Confirm_RebindModifier",
                                "This binding slot holds modifier {} (range {}); overwrite it?");
                            RequestConfirm(PendingConfirm::Kind::OverwriteModifier, &field, wantKeyboard, oldVal, val,
                                           std::vformat(format, std::make_format_args(oldName, ranges)));
                        } else {
                            field.store(val, std::memory_order_relaxed);
                            dirty = true;
                        }
                    }
                    g_fieldCapture = {};
                    CaptureState::Get().captureActive.store(false, std::memory_order_relaxed);
                } else {
                    CaptureState::Get().Request();
                    CaptureState::Get().captureActive.store(true, std::memory_order_relaxed);
                }
            }

            ImGuiMCP::TextDisabled("...");
            ImGuiMCP::SameLine();
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Btn_CancelCapture", "X").c_str())) {
                CancelFieldCapture();
            }
        } else {
            // 快照点击前的状态：按钮会把 g_fieldCapture.active 置为 true，若 Begin/End 前后各读一次，
            // 点击那一帧就会只 pop 不 push，逐帧吃掉 Style.Alpha，菜单越点越透明。
            const bool capBlocked = g_fieldCapture.active;
            if (capBlocked) ImGuiMCP::BeginDisabled(true);
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Btn_Cap", "Cap").c_str())) {
                g_fieldCapture = {&field, wantKeyboard, true};
                CaptureState::Get().Request();
                CaptureState::Get().captureActive.store(true, std::memory_order_relaxed);
            }
            if (ImGuiMCP::IsItemHovered()) {
                ImGuiMCP::SetTooltip("%s",
                                     IntegratedMagic::Strings::Get("Tooltip_Cap", "Click, then press a key to bind").c_str());
            }
            if (capBlocked) ImGuiMCP::EndDisabled();
        }

        if (cfg && rowPos > 0) {
            ImGuiMCP::SameLine();
            const int curVal = field.load(std::memory_order_relaxed);
            // 金色就代表「这个键是修饰键」：修饰键本体带管理范围，一个键只能挂一处。
            const bool isMod = (curVal != -1 && IsModifierKey(*cfg, wantKeyboard, curVal));
            if (isMod) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, IM_COL32(180, 120, 30, 220));
            ImGuiMCP::PushID(wantKeyboard ? "kbm" : "gpm");
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Btn_Modifier", "M").c_str())) {
                if (isMod) {
                    // 再点一次取消修饰：整个键连同它的管理范围一起解除，键位保留成普通按键。
                    UnmarkKeyModifier(*cfg, wantKeyboard, curVal);
                    dirty = true;
                } else if (curVal != -1) {
                    // 这个键还是别的栏位的普通键时，修饰键独占优先级更高：先确认，确认后解除那些绑定。
                    const std::string others =
                        OtherBindingSlotText(*cfg, wantKeyboard, curVal, &field, g_selectedSlot);
                    if (!others.empty()) {
                        const std::string keyName = KeyNameFromCode(curVal, wantKeyboard);
                        const std::string format = IntegratedMagic::Strings::Get(
                            "Confirm_MarkModifier",
                            "{} is also bound to slot(s) {} as a normal key; marking it a modifier clears those. Continue?");
                        RequestConfirm(PendingConfirm::Kind::MarkModifier, &field, wantKeyboard, curVal, curVal,
                                       std::vformat(format, std::make_format_args(keyName, others)));
                    } else {
                        g_rangePicker.active = true;
                        g_rangePickerFocusRequested = true;
                        g_rangePicker.wantKeyboard = wantKeyboard;
                        g_rangePicker.pendingCode = curVal;
                        // Anchor the range start at the slot where the modifier was marked, so the
                        // player only needs to click the end slot (original M-button behavior).
                        g_rangePicker.firstPick = g_selectedSlot;
                        g_rangePicker.editIndex = -1;
                    }
                }
            }
            if (ImGuiMCP::IsItemHovered()) {
                const auto tip = isMod ? IntegratedMagic::Strings::Get("Tooltip_UnmarkModifier", "Unmark as modifier")
                                       : IntegratedMagic::Strings::Get("Tooltip_MarkModifier", "Mark as modifier");

                ImGuiMCP::SetTooltip("%s", tip.c_str());
            }
            ImGuiMCP::PopID();
            if (isMod) ImGuiMCP::PopStyleColor();
        }

        // Default/reset button: clears this binding back to -1, and also clears the
        // modifier binding (and any combo key) if this key was marked as a modifier.
        ImGuiMCP::SameLine();
        if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Btn_Default", "D").c_str())) {
            const int curVal = field.load(std::memory_order_relaxed);
            if (curVal != -1) {
                if (cfg && IsModifierKey(*cfg, wantKeyboard, curVal)) {
                    // 清空一个带管理范围的修饰键同样要确认：确定后该键连同整段范围一起消失。
                    const std::string name = KeyNameFromCode(curVal, wantKeyboard);
                    const std::string ranges = ModifierRangeText(*cfg, wantKeyboard, curVal);
                    const std::string format = IntegratedMagic::Strings::Get(
                        "Confirm_ClearModifier", "{} is a modifier (range {}); clear it?");
                    RequestConfirm(PendingConfirm::Kind::ClearModifier, &field, wantKeyboard, curVal, -1,
                                   std::vformat(format, std::make_format_args(name, ranges)));
                } else {
                    field.store(-1, std::memory_order_relaxed);
                    dirty = true;
                }
            }
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip("%s",
                                 IntegratedMagic::Strings::Get("Tooltip_Default",
                                                              "Clear this binding (cancels the modifier too if set)").c_str());
        }

        ImGuiMCP::PopID();
    }

    void DrawInputDetailRow(const char* kbLabel, std::atomic<int>& kbField, const char* gpLabel,
                            std::atomic<int>& gpField, bool& dirty, int rowPos, IntegratedMagic::MagicConfig& cfg) {
        ImGuiMCP::TableNextRow();

        ImGuiMCP::TableSetColumnIndex(0);
        ImGuiMCP::TextUnformatted(kbLabel);

        ImGuiMCP::TableSetColumnIndex(1);
        {
            DrawKeyValueCapture(kbField, true, dirty, rowPos, &cfg);
        }

        ImGuiMCP::TableSetColumnIndex(2);
        ImGuiMCP::TextUnformatted(gpLabel);

        ImGuiMCP::TableSetColumnIndex(3);
        {
            DrawKeyValueCapture(gpField, false, dirty, rowPos, &cfg);
        }
    }

    void DrawDetailPanel(IntegratedMagic::InputConfig& icfg, const char* title, bool& dirty,
                         IntegratedMagic::MagicConfig& cfg, bool showModifier = true) {
        ImGuiMCP::TextUnformatted(title);
        ImGuiMCP::Separator();
        ImGuiMCP::Spacing();

        if (const ImGuiMCP::ImGuiTableFlags kTableFlags =
                ImGuiMCP::ImGuiTableFlags_BordersOuter | ImGuiMCP::ImGuiTableFlags_BordersInnerV |
                ImGuiMCP::ImGuiTableFlags_RowBg | ImGuiMCP::ImGuiTableFlags_SizingFixedFit;
            ImGuiMCP::BeginTable("##InputDetail", 4, kTableFlags)) {
            ImGuiMCP::TableSetupColumn(IntegratedMagic::Strings::Get("Col_Keyboard", "Keyboard").c_str(),
                                       ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 80.0f);
            ImGuiMCP::TableSetupColumn("##kbv", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 290.0f);
            ImGuiMCP::TableSetupColumn(IntegratedMagic::Strings::Get("Col_Gamepad", "Gamepad").c_str(),
                                       ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 80.0f);
            ImGuiMCP::TableSetupColumn("##gpv", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 290.0f);
            ImGuiMCP::TableHeadersRow();

            DrawInputDetailRow(IntegratedMagic::Strings::Get("Item_Key1", "Key 1").c_str(), icfg.KeyboardScanCode1,
                               IntegratedMagic::Strings::Get("Item_Btn1", "Btn 1").c_str(), icfg.GamepadButton1, dirty,
                               showModifier ? 1 : 0, cfg);
            DrawInputDetailRow(IntegratedMagic::Strings::Get("Item_Key2", "Key 2").c_str(), icfg.KeyboardScanCode2,
                               IntegratedMagic::Strings::Get("Item_Btn2", "Btn 2").c_str(), icfg.GamepadButton2, dirty,
                               showModifier ? 2 : 0, cfg);
            DrawInputDetailRow(IntegratedMagic::Strings::Get("Item_Key3", "Key 3").c_str(), icfg.KeyboardScanCode3,
                               IntegratedMagic::Strings::Get("Item_Btn3", "Btn 3").c_str(), icfg.GamepadButton3, dirty,
                               showModifier ? 3 : 0, cfg);

            ImGuiMCP::EndTable();
        }

        if (g_fieldCapture.active) {
            ImGuiMCP::Spacing();
            const auto msg = std::format(
                "{}...", g_fieldCapture.wantKeyboard
                             ? IntegratedMagic::Strings::Get("Capture_WaitKb", "Press a keyboard key or mouse button")
                             : IntegratedMagic::Strings::Get("Capture_WaitGp", "Press a gamepad button"));
            ImGuiMCP::TextDisabled("%s", msg.c_str());
        }
    }

    void DrawGeneralTab(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        ImGuiMCP::Spacing();

        const auto oldCount = static_cast<int>(cfg.SlotCount());
        int n = oldCount;
        ImGuiMCP::SetNextItemWidth(180.0f);
        if (ImGuiMCP::InputInt(IntegratedMagic::Strings::Get("Item_SlotCount", "Slot count").c_str(), &n)) {
            if (n < 1) n = 1;
            if (n > static_cast<int>(IntegratedMagic::Config::kMaxSlots)) {
                n = static_cast<int>(IntegratedMagic::Config::kMaxSlots);
            }
            cfg.slotCount.store(static_cast<std::uint32_t>(n), std::memory_order_relaxed);
            dirty = true;
            if (n < oldCount) {
                for (int slot = n; slot < oldCount; ++slot) {
                    ClearSlotData(cfg, slot);
                }

                if (g_selectedSlot >= n) {
                    CancelFieldCapture();
                    g_selectedSlot = n > 0 ? 0 : kHudPopupSlot;
                }
            }
        }

        ImGuiMCP::Spacing();
        ImGuiMCP::SeparatorText(IntegratedMagic::Strings::Get("HUD_Visibility_Label", "HUD Visibility").c_str());

        using F = IntegratedMagic::HudVisibilityFlag;
        auto flagCheck = [&](F flag, const char* strKey, const char* fallback) {
            bool v = cfg.HudFlagSet(flag);
            if (ImGuiMCP::Checkbox(IntegratedMagic::Strings::Get(strKey, fallback).c_str(), &v)) {
                if (v)
                    cfg.hudVisibilityFlags |= static_cast<std::byte>(std::to_underlying(flag));
                else
                    cfg.hudVisibilityFlags &= ~static_cast<std::byte>(std::to_underlying(flag));
                dirty = true;
            }
        };

        flagCheck(F::Always, "HUD_Show_Always", "Always");
        flagCheck(F::SlotActive, "HUD_Show_SlotActive", "Slot Active");
        flagCheck(F::InCombat, "HUD_Show_InCombat", "In Combat");
        flagCheck(F::WeaponDrawn, "HUD_Show_WeaponDrawn", "Weapon Drawn");

        if (cfg.hudVisibilityFlags == std::byte{0}) {
            ImGuiMCP::SameLine();
            ImGuiMCP::TextDisabled("(%s)", IntegratedMagic::Strings::Get("HUD_Show_Never_Hint", "HUD hidden").c_str());
        }

        ImGuiMCP::Spacing();
        ImGuiMCP::Separator();
        ImGuiMCP::Spacing();

        {
            auto& st = IntegratedMagic::StyleConfig::Get();
            const std::string iconTypeNames =
                IntegratedMagic::Strings::Get("Item_ButtonIcon_Keyboard", "Keyboard") + '\0' +
                IntegratedMagic::Strings::Get("Item_ButtonIcon_PlayStation", "PlayStation") + '\0' +
                IntegratedMagic::Strings::Get("Item_ButtonIcon_Xbox", "Xbox") + '\0';
            auto iconTypeIdx = static_cast<int>(std::to_underlying(st.buttonIconType));
            ImGuiMCP::SetNextItemWidth(180.0f);
            if (ImGuiMCP::Combo(
                    IntegratedMagic::Strings::Get("Item_ButtonIconType", "Button icons##buttonicons").c_str(),
                    &iconTypeIdx, iconTypeNames.c_str())) {
                st.buttonIconType = static_cast<IntegratedMagic::ButtonIconType>(iconTypeIdx);
                dirty = true;
            }
        }

        ImGuiMCP::SeparatorText(
            IntegratedMagic::Strings::Get("Section_SpellTypeDefaults", "Default spell behavior").c_str());

        struct TypeEntry {
            IntegratedMagic::SpellType type;
            const char* labelKey;
            const char* labelFallback;
        };
        constexpr TypeEntry kTypeEntries[] = {
            {IntegratedMagic::SpellType::Concentration, "SpellType_Concentration", "Concentration"},
            {IntegratedMagic::SpellType::Cast, "SpellType_Cast", "Cast"},
            {IntegratedMagic::SpellType::Bound, "SpellType_Bound", "Bound weapon"},
            {IntegratedMagic::SpellType::Power, "SpellType_Power", "Power"},
            {IntegratedMagic::SpellType::Shout, "SpellType_Shout", "Shout"},
        };

        const std::string modeComboItems = IntegratedMagic::Strings::Get("Mode_Hold", "Hold") + '\0' +
                                           IntegratedMagic::Strings::Get("Mode_Press", "Press") + '\0' +
                                           IntegratedMagic::Strings::Get("Mode_Automatic", "Automatic") + '\0';

        for (const auto& e : kTypeEntries) {
            auto& d = cfg.spellTypeDefaults[static_cast<int>(std::to_underlying(e.type))];
            const std::string label = IntegratedMagic::Strings::Get(e.labelKey, e.labelFallback);

            ImGuiMCP::PushID(e.labelKey);

            ImGuiMCP::Text("%s", label.c_str());
            ImGuiMCP::SameLine(180.f);

            auto modeIdx = static_cast<int>(std::to_underlying(d.mode));
            ImGuiMCP::SetNextItemWidth(120.f);
            if (ImGuiMCP::Combo(IntegratedMagic::Strings::Get("Item_Mode", "Mode##mode").c_str(), &modeIdx,
                                modeComboItems.c_str())) {
                d.mode = static_cast<IntegratedMagic::ActivationMode>(modeIdx);
                dirty = true;
            }

            if (d.mode == IntegratedMagic::ActivationMode::Hold || d.mode == IntegratedMagic::ActivationMode::Press) {
                ImGuiMCP::SameLine();
                bool aa = d.autoAttack;
                if (ImGuiMCP::Checkbox(IntegratedMagic::Strings::Get("Item_AutoCast", "Auto-cast##autocast").c_str(),
                                       &aa)) {
                    d.autoAttack = aa;
                    dirty = true;
                }
            }

            ImGuiMCP::PopID();
        }
    }

    void DrawModifierDetailPanel(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        ImGuiMCP::TextUnformatted(IntegratedMagic::Strings::Get("Detail_Modifier", "Modifiers").c_str());
        ImGuiMCP::Separator();
        ImGuiMCP::Spacing();

        bool any = false;
        const auto drawGroup = [&](bool wantKeyboard, auto& mods) {
            for (std::size_t i = 0; i < mods.size(); ++i) {
                auto& m = mods[i];
                if (m.code == -1) continue;
                any = true;

                const std::string keyName = KeyNameFromCode(m.code, wantKeyboard);
                // 整条 HUD 也按实际栏位数显示成 1-N，与确认弹窗里的写法保持一致。
                const int wholeEnd = static_cast<int>(cfg.SlotCount());
                std::string rangeStr;
                if (m.rangeStart < 0)
                    rangeStr = std::format("{}-{}", 1, wholeEnd);
                else
                    rangeStr = std::format("{}-{}", m.rangeStart + 1, m.rangeEnd + 1);

                const std::string label = std::format("{}  |  {} {}", keyName,
                                                      IntegratedMagic::Strings::Get("ModRange_Label", "Range"),
                                                      rangeStr);
                ImGuiMCP::PushID(static_cast<int>(i));
                ImGuiMCP::TextUnformatted(label.c_str());
                ImGuiMCP::SameLine();
                if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Btn_EditRange", "Edit Range").c_str())) {
                    g_rangePicker.active = true;
                    g_rangePickerFocusRequested = true;
                    g_rangePicker.wantKeyboard = wantKeyboard;
                    g_rangePicker.pendingCode = m.code;
                    g_rangePicker.firstPick = -1;
                    g_rangePicker.editIndex = static_cast<int>(i);
                }
                ImGuiMCP::SameLine();
                if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Btn_Clear", "Clear").c_str())) {
                    // 和栏位行的 D 按钮同一套语义：修饰关系与它所在的绑定槽一起清成未绑定，
                    // 不留下"修饰键没了却还挂着一个普通键"的残留。
                    const int code = m.code;
                    const int start = m.rangeStart;
                    m.code = -1;
                    m.rangeStart = -1;
                    m.rangeEnd = -1;
                    ClearBindingOfCodeAtSlot(cfg, wantKeyboard, code, start);
                    dirty = true;
                }
                ImGuiMCP::PopID();
            }
        };

        drawGroup(true, cfg.modifierKeyboard);
        drawGroup(false, cfg.modifierGamepad);

        if (!any) {
            ImGuiMCP::TextUnformatted(IntegratedMagic::Strings::Get("ModList_Empty", "No modifiers set").c_str());
        }
    }

    void DrawControlsTab(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        const auto n = static_cast<int>(cfg.SlotCount());

        if (g_selectedSlot >= n) {
            CancelFieldCapture();
            g_selectedSlot = n > 0 ? 0 : kHudPopupSlot;
        }

        ImGuiMCP::BeginChild("##CtrlList", ImGuiMCP::ImVec2{145.0f, 0.0f}, true);

        for (int slot = 0; slot < n; ++slot) {
            const auto& icfg = cfg.slotInput[static_cast<std::size_t>(slot)];
            const bool hasKey = SlotHasHotkey(icfg);

            const auto label = std::format(
                "{}  {}",
                std::format("{} {}", IntegratedMagic::Strings::Get("List_Magic_Template", "Magic"), slot + 1),
                hasKey ? "*" : "-");

            // 只在「修饰键的起点栏位」上金色：一眼看出修饰键挂在哪个栏位，而不是整段范围都亮。
            const bool isModded = (SlotIsModifierStart(cfg, true, slot) || SlotIsModifierStart(cfg, false, slot));
            if (isModded) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Text, IM_COL32(255, 180, 0, 255));
            const bool clicked = ImGuiMCP::Selectable(label.c_str(), g_selectedSlot == slot);
            if (isModded) ImGuiMCP::PopStyleColor();
            if (clicked && (g_selectedSlot != slot)) {
                CancelFieldCapture();
                g_selectedSlot = slot;
            }
        }

        ImGuiMCP::Separator();

        {
            const bool hasKey = SlotHasHotkey(cfg.hudPopupInput);
            const auto label =
                std::format("{}  {}", IntegratedMagic::Strings::Get("List_HudPopup", "HUD Popup"), hasKey ? "*" : "-");
            if (ImGuiMCP::Selectable(label.c_str(), g_selectedSlot == kHudPopupSlot) &&
                (g_selectedSlot != kHudPopupSlot)) {
                CancelFieldCapture();
                g_selectedSlot = kHudPopupSlot;
            }
        }

        // Modifier list entry (like a magic slot) — select to inspect/clear modifiers on the right.
        {
            bool hasAny = false;
            for (const auto& m : cfg.modifierKeyboard)
                if (m.code != -1) { hasAny = true; break; }
            if (!hasAny)
                for (const auto& m : cfg.modifierGamepad)
                    if (m.code != -1) { hasAny = true; break; }

            const auto label = std::format("{}  {}",
                                           IntegratedMagic::Strings::Get("List_Modifier", "Modifiers"),
                                           hasAny ? "*" : "-");
            if (ImGuiMCP::Selectable(label.c_str(), g_selectedSlot == kModifierSlot) &&
                (g_selectedSlot != kModifierSlot)) {
                CancelFieldCapture();
                g_selectedSlot = kModifierSlot;
            }
        }

        ImGuiMCP::EndChild();
        ImGuiMCP::SameLine();

        ImGuiMCP::BeginChild("##CtrlDetail", ImGuiMCP::ImVec2{0.0f, 0.0f}, true);

        if (g_selectedSlot == kModifierSlot) {
            DrawModifierDetailPanel(cfg, dirty);
        } else if (g_selectedSlot == kHudPopupSlot) {
            DrawDetailPanel(cfg.hudPopupInput, IntegratedMagic::Strings::Get("Detail_HudPopup", "HUD Popup").c_str(),
                            dirty, cfg, false);
        } else if (g_selectedSlot >= 0 && g_selectedSlot < n) {
            const auto title = std::format("{} {}", IntegratedMagic::Strings::Get("Detail_Magic_Template", "Magic"),
                                           g_selectedSlot + 1);
            DrawDetailPanel(cfg.slotInput[static_cast<std::size_t>(g_selectedSlot)], title.c_str(), dirty, cfg);
        }

        ImGuiMCP::EndChild();
    }

    void DrawAnchorWidget(bool& dirty) {
        using Anchor = IntegratedMagic::HudAnchor;
        struct AnchorCell {
            Anchor anchor;
            const char* label;
        };
        static constexpr AnchorCell kGrid[3][3] = {
            {{Anchor::TopLeft, "##TL"}, {Anchor::TopCenter, "##TC"}, {Anchor::TopRight, "##TR"}},
            {{Anchor::MiddleLeft, "##ML"}, {Anchor::Center, "##CC"}, {Anchor::MiddleRight, "##MR"}},
            {{Anchor::BottomLeft, "##BL"}, {Anchor::BottomCenter, "##BC"}, {Anchor::BottomRight, "##BR"}},
        };
        auto& st = IntegratedMagic::StyleConfig::Get();
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                if (col > 0) ImGuiMCP::SameLine(0.f, 2.f);
                const auto& cell = kGrid[row][col];
                const bool active = (st.hudAnchor == cell.anchor);
                if (active) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, IM_COL32(180, 120, 30, 220));
                if (ImGuiMCP::Button(cell.label, {28.f, 20.f})) {
                    st.hudAnchor = cell.anchor;
                    dirty = true;
                }
                if (active) ImGuiMCP::PopStyleColor();
            }
        }
    }

    void DrawShapeEditor(bool& dirty) {
        namespace S = IntegratedMagic::Strings;
        auto& shape = IntegratedMagic::StyleConfig::Get().slotShape;
        auto& verts = shape.vertices;

        constexpr float kCanvasSize = 200.f;
        constexpr float kRadius = 80.f;

        ImGuiMCP::ImVec2 origin{};
        ImGuiMCP::GetCursorScreenPos(&origin);
        const ImGuiMCP::ImVec2 center = {origin.x + kCanvasSize * 0.5f, origin.y + kCanvasSize * 0.5f};
        const ImGuiMCP::ImVec2 canvasEnd = {origin.x + kCanvasSize, origin.y + kCanvasSize};

        ImGuiMCP::InvisibleButton("##shapeeditorcanvas", {kCanvasSize, kCanvasSize});
        const bool canvasHovered = ImGuiMCP::IsItemHovered();

        ImGuiMCP::ImDrawList* dl = ImGuiMCP::GetWindowDrawList();
        namespace DL = ImGuiMCP::ImDrawListManager;

        DL::AddRectFilled(dl, origin, canvasEnd, IM_COL32(25, 25, 25, 220), 4.f, 0);
        DL::AddRect(dl, origin, canvasEnd, IM_COL32(80, 80, 80, 180), 4.f, 0, 1.f);
        DL::AddCircle(dl, center, kRadius, IM_COL32(55, 55, 55, 255), 48, 1.f);
        DL::AddLine(dl, {center.x - kRadius, center.y}, {center.x + kRadius, center.y}, IM_COL32(50, 50, 50, 200), 1.f);
        DL::AddLine(dl, {center.x, center.y - kRadius}, {center.x, center.y + kRadius}, IM_COL32(50, 50, 50, 200), 1.f);

        if (verts.size() >= 3) {
            for (const auto& t : IntegratedMagic::PolyFill::Triangulate(verts, center.x, center.y, kRadius))
                DL::AddTriangleFilled(dl, {t.ax, t.ay}, {t.bx, t.by}, {t.cx, t.cy}, IM_COL32(100, 160, 255, 50));

            for (const auto& v : verts) DL::PathLineTo(dl, {center.x + v.x * kRadius, center.y + v.y * kRadius});
            DL::PathStroke(dl, IM_COL32(100, 160, 255, 200), ImGuiMCP::ImDrawFlags_Closed, 1.5f);
        }

        const ImGuiMCP::ImVec2 mousePos = ImGuiMCP::GetIO()->MousePos;
        static int s_dragging = -1;

        for (int i = 0; i < static_cast<int>(verts.size()); ++i) {
            const ImGuiMCP::ImVec2 vp = {center.x + verts[i].x * kRadius, center.y + verts[i].y * kRadius};
            const float dx = mousePos.x - vp.x;
            const float dy = mousePos.y - vp.y;
            const bool hovered = canvasHovered && (dx * dx + dy * dy) < 64.f;

            if (hovered && ImGuiMCP::IsMouseClicked(0)) s_dragging = i;

            if (s_dragging == i && ImGuiMCP::IsMouseDown(0)) {
                verts[i].x = std::clamp((mousePos.x - center.x) / kRadius, -1.f, 1.f);
                verts[i].y = std::clamp((mousePos.y - center.y) / kRadius, -1.f, 1.f);
                shape.useCustomShape = true;
                dirty = true;
            }

            const ImGuiMCP::ImU32 col =
                (hovered || s_dragging == i) ? IM_COL32(255, 200, 80, 255) : IM_COL32(200, 200, 200, 220);
            DL::AddCircleFilled(dl, vp, 6.f, col, 12);
            DL::AddCircle(dl, vp, 6.f, IM_COL32(0, 0, 0, 180), 12, 1.f);

            if (hovered) ImGuiMCP::SetTooltip("%.2f, %.2f", verts[i].x, verts[i].y);
        }

        if (!ImGuiMCP::IsMouseDown(0)) s_dragging = -1;

        ImGuiMCP::Spacing();

        if (ImGuiMCP::Button(S::Get("Shape_AddVertex", "+ Vertex").c_str())) {
            if (verts.size() >= 2) {
                const auto& a = verts[verts.size() - 1];
                const auto& b = verts[0];
                verts.push_back({(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f});
            } else {
                verts.push_back({0.f, -1.f});
            }
            shape.useCustomShape = true;
            dirty = true;
        }
        ImGuiMCP::SameLine();
        ImGuiMCP::BeginDisabled(verts.size() <= 3);
        if (ImGuiMCP::Button(S::Get("Shape_RemoveVertex", "- Vertex").c_str())) {
            verts.pop_back();
            shape.useCustomShape = true;
            dirty = true;
        }
        ImGuiMCP::EndDisabled();

        ImGuiMCP::Spacing();
        ImGuiMCP::SeparatorText(S::Get("Shape_Presets", "Presets").c_str());
        ImGuiMCP::Spacing();

        if (ImGuiMCP::Button(S::Get("Shape_Circle", "Circle").c_str())) {
            shape.SetCircle(16);
            shape.useCustomShape = true;
            dirty = true;
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(S::Get("Shape_Square", "Square").c_str())) {
            shape.SetSquare();
            shape.useCustomShape = true;
            dirty = true;
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(S::Get("Shape_Diamond", "Diamond").c_str())) {
            shape.SetDiamond();
            shape.useCustomShape = true;
            dirty = true;
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(S::Get("Shape_Star5", "Star (5)").c_str())) {
            shape.SetStar(5, 0.45f);
            shape.useCustomShape = true;
            dirty = true;
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(S::Get("Shape_Star6", "Star (6)").c_str())) {
            shape.SetStar(6, 0.45f);
            shape.useCustomShape = true;
            dirty = true;
        }
    }

    void DrawHudTab(bool& dirty) {
        namespace S = IntegratedMagic::Strings;
        auto& st = IntegratedMagic::StyleConfig::Get();

        auto colorEdit = [&](const char* label, std::uint32_t& col) {
            float c[4];
            c[0] = ((col >> 0) & 0xFF) / 255.f;
            c[1] = ((col >> 8) & 0xFF) / 255.f;
            c[2] = ((col >> 16) & 0xFF) / 255.f;
            c[3] = ((col >> 24) & 0xFF) / 255.f;
            if (ImGuiMCP::ColorEdit4(
                    label, c, ImGuiMCP::ImGuiColorEditFlags_AlphaBar | ImGuiMCP::ImGuiColorEditFlags_AlphaPreview)) {
                col = (static_cast<std::uint32_t>(c[3] * 255.f + .5f) << 24) |
                      (static_cast<std::uint32_t>(c[2] * 255.f + .5f) << 16) |
                      (static_cast<std::uint32_t>(c[1] * 255.f + .5f) << 8) |
                      static_cast<std::uint32_t>(c[0] * 255.f + .5f);
                dirty = true;
            }
        };
        auto u8Edit = [&](const char* label, std::uint8_t& val) {
            auto v = static_cast<int>(val);
            ImGuiMCP::SetNextItemWidth(150.f);
            if (ImGuiMCP::InputInt(label, &v, 5, 20)) {
                val = static_cast<std::uint8_t>(std::clamp(v, 0, 255));
                dirty = true;
            }
        };

        if (ImGuiMCP::CollapsingHeader(S::Get("HUD_Section_InGame", "In-game HUD").c_str())) {
            ImGuiMCP::SeparatorText(S::Get("HUD_Section_Layout", "Layout").c_str());
            ImGuiMCP::Spacing();

            {
                using LT = IntegratedMagic::HudLayoutType;
                const std::string layoutNames =
                    S::Get("HUD_Layout_Circular", "Circular") + '\0' + S::Get("HUD_Layout_Horizontal", "Horizontal") +
                    '\0' + S::Get("HUD_Layout_Vertical", "Vertical") + '\0' + S::Get("HUD_Layout_Grid", "Grid") + '\0';
                auto layoutIdx = static_cast<int>(std::to_underlying(st.hudLayout));
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::Combo(S::Get("HUD_Layout_Label", "Layout##hudlayout").c_str(), &layoutIdx,
                                    layoutNames.c_str())) {
                    st.hudLayout = static_cast<LT>(layoutIdx);
                    dirty = true;
                }

                {
                    ImGuiMCP::SameLine();
                    ImGuiMCP::SetNextItemWidth(90.f);
                    float spacing = st.slotSpacing;
                    if (ImGuiMCP::InputFloat(S::Get("HUD_Spacing_Label", "Spacing##slotspacing").c_str(), &spacing, 1.f,
                                             5.f, "%.1f")) {
                        st.slotSpacing = spacing;
                        dirty = true;
                    }

                    ImGuiMCP::SameLine();
                    ImGuiMCP::SetNextItemWidth(90.f);
                    float spacingX = st.slotSpacingX;
                    if (ImGuiMCP::InputFloat(S::Get("HUD_SpacingX_Label", "Spacing X##slotspacingx").c_str(), &spacingX,
                                             1.f, 5.f, "%.1f")) {
                        st.slotSpacingX = spacingX;
                        dirty = true;
                    }

                    ImGuiMCP::SameLine();
                    ImGuiMCP::SetNextItemWidth(90.f);
                    float spacingY = st.slotSpacingY;
                    if (ImGuiMCP::InputFloat(S::Get("HUD_SpacingY_Label", "Spacing Y##slotspacingy").c_str(), &spacingY,
                                             1.f, 5.f, "%.1f")) {
                        st.slotSpacingY = spacingY;
                        dirty = true;
                    }
                }
                if (st.hudLayout == LT::Grid) {
                    ImGuiMCP::SetNextItemWidth(150.f);
                    int cols = st.gridColumns;
                    if (ImGuiMCP::InputInt(S::Get("HUD_Columns_Label", "Columns##gridcols").c_str(), &cols, 1, 1)) {
                        st.gridColumns = std::max(1, cols);
                        dirty = true;
                    }
                }
                if (st.hudLayout == LT::Circular) {
                    ImGuiMCP::SetNextItemWidth(150.f);
                    float rr = st.ringRadius;
                    if (ImGuiMCP::InputFloat(S::Get("HUD_RingRadius_Label", "Ring R##ringradius").c_str(), &rr, 1.f,
                                             5.f, "%.1f")) {
                        st.ringRadius = rr;
                        dirty = true;
                    }
                }
            }

            ImGuiMCP::Spacing();

            ImGuiMCP::SeparatorText(S::Get("HUD_Section_Position", "Position").c_str());
            ImGuiMCP::Spacing();

            DrawAnchorWidget(dirty);

            ImGuiMCP::SameLine(0.f, 16.f);
            ImGuiMCP::BeginGroup();
            ImGuiMCP::SetNextItemWidth(150.f);
            if (float ox = st.hudOffsetX;
                ImGuiMCP::InputFloat(S::Get("HUD_OffsetX_Label", "X##hudox").c_str(), &ox, 1.f, 5.f, "%.0f")) {
                st.hudOffsetX = ox;
                dirty = true;
            }
            ImGuiMCP::SetNextItemWidth(150.f);
            if (float oy = st.hudOffsetY;
                ImGuiMCP::InputFloat(S::Get("HUD_OffsetY_Label", "Y##hudoy").c_str(), &oy, 1.f, 5.f, "%.0f")) {
                st.hudOffsetY = oy;
                dirty = true;
            }
            ImGuiMCP::EndGroup();

            ImGuiMCP::Spacing();

            ImGuiMCP::SeparatorText(S::Get("HUD_Section_Slots", "Slots").c_str());
            ImGuiMCP::Spacing();

            {
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float sr = st.slotRadius; ImGuiMCP::InputFloat(
                        S::Get("HUD_SlotRadius_Label", "Radius##slotradius").c_str(), &sr, 1.f, 5.f, "%.1f")) {
                    st.slotRadius = sr;
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float rw = st.slotRingWidth; ImGuiMCP::InputFloat(
                        S::Get("HUD_RingWidth_Label", "Ring Width##ringwidth").c_str(), &rw, 0.5f, 1.f, "%.1f")) {
                    st.slotRingWidth = std::max(0.f, rw);
                    dirty = true;
                }
                ImGuiMCP::Spacing();

                ImGuiMCP::SetNextItemWidth(150.f);
                if (float as = st.slotActiveScale; ImGuiMCP::InputFloat(
                        S::Get("HUD_ActiveScale_Label", "Active##activescale").c_str(), &as, 0.05f, 0.1f, "%.2f")) {
                    st.slotActiveScale = as;
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float ms = st.slotModifierScale; ImGuiMCP::InputFloat(
                        S::Get("HUD_ModifierScale_Label", "Modifier##modscale").c_str(), &ms, 0.05f, 0.1f, "%.2f")) {
                    st.slotModifierScale = ms;
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float ns = st.slotNeighborScale;
                    ImGuiMCP::InputFloat(S::Get("HUD_NeighborScale_Label", "Neighbor##neighborscale").c_str(), &ns,
                                         0.05f, 0.1f, "%.2f")) {
                    st.slotNeighborScale = ns;
                    dirty = true;
                }
                ImGuiMCP::Spacing();

                ImGuiMCP::SetNextItemWidth(150.f);
                if (float et = st.slotExpandTime; ImGuiMCP::InputFloat(
                        S::Get("HUD_ExpandTime_Label", "Expand##expandtime").c_str(), &et, 0.01f, 0.05f, "%.2f")) {
                    st.slotExpandTime = std::max(0.f, et);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                float rt = st.slotRetractTime;
                if (ImGuiMCP::InputFloat(S::Get("HUD_RetractTime_Label", "Retract##retracttime").c_str(), &rt, 0.01f,
                                         0.05f, "%.2f")) {
                    st.slotRetractTime = std::max(0.f, rt);
                    dirty = true;
                }
            }

            ImGuiMCP::Spacing();

            {
                bool showNames = st.showSpellNamesInHud;
                if (ImGuiMCP::Checkbox(S::Get("HUD_ShowSpellNames", "Show spell names##showspellnames").c_str(),
                                       &showNames)) {
                    st.showSpellNamesInHud = showNames;
                    dirty = true;
                }
            }

            if (st.showSpellNamesInHud) {
                ImGuiMCP::Spacing();

                static const char* kCornerNames[] = {"Top",  "Right",         "Bottom",
                                                     "Left", "Toward Center", "Away from Center"};
                auto posIdx = static_cast<int>(st.spellNamePosition);
                ImGuiMCP::SetNextItemWidth(180.f);
                if (ImGuiMCP::Combo(S::Get("HUD_SpellNamePos", "Position##spellnamepos").c_str(), &posIdx, kCornerNames,
                                    6)) {
                    st.spellNamePosition = static_cast<IntegratedMagic::ButtonLabelCorner>(posIdx);
                    dirty = true;
                }

                ImGuiMCP::SetNextItemWidth(150.f);
                float snp = st.spellNamePadding;
                if (ImGuiMCP::InputFloat(S::Get("HUD_SpellNamePadding", "Padding##spellnamepadding").c_str(), &snp, 1.f,
                                         5.f, "%.1f")) {
                    st.spellNamePadding = std::max(0.f, snp);
                    dirty = true;
                }

                // Font scale：减号 + 输入框 + 加号（点击步进，也可手动输入）。
                ImGuiMCP::TextUnformatted(IntegratedMagic::Strings::Get("HUD_SpellNameFontScale", "Font scale").c_str());
                ImGuiMCP::SameLine();
                if (ImGuiMCP::SmallButton("-##spellnamefontscale_minus")) {
                    st.spellNameFontScale = std::max(0.5f, st.spellNameFontScale - 0.05f);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(64.f);
                if (ImGuiMCP::InputFloat("##spellnamefontscale", &st.spellNameFontScale, 0.05f, 0.1f, "%.2f")) {
                    st.spellNameFontScale = std::clamp(st.spellNameFontScale, 0.5f, 2.f);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                if (ImGuiMCP::SmallButton("+##spellnamefontscale_plus")) {
                    st.spellNameFontScale = std::min(2.f, st.spellNameFontScale + 0.05f);
                    dirty = true;
                }
            }

            ImGuiMCP::Spacing();

            ImGuiMCP::SeparatorText(S::Get("HUD_Section_Icons", "Icons").c_str());
            ImGuiMCP::Spacing();

            {
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float isf = st.iconSizeFactor; ImGuiMCP::InputFloat(
                        S::Get("HUD_IconSize_Label", "Size##iconsizefactor").c_str(), &isf, 0.05f, 0.1f, "%.2f")) {
                    st.iconSizeFactor = std::clamp(isf, 0.1f, 2.f);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                float iof = st.iconOffsetFactor;
                if (ImGuiMCP::InputFloat(S::Get("HUD_IconOffset_Label", "Offset##iconoffsetfactor").c_str(), &iof,
                                         0.05f, 0.1f, "%.2f")) {
                    st.iconOffsetFactor = std::clamp(iof, 0.f, 1.f);
                    dirty = true;
                }
            }

            ImGuiMCP::Spacing();
            colorEdit(S::Get("HUD_Icon_TintColor", "Tint Color##icontintcolor").c_str(), st.iconTintColor);

            ImGuiMCP::Spacing();
            {
                auto sat = static_cast<int>(st.iconSaturation);
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::InputInt(S::Get("HUD_Icon_Saturation", "Saturation##iconsat").c_str(), &sat, 5, 20)) {
                    st.iconSaturation = static_cast<std::uint8_t>(std::clamp(sat, 0, 255));
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                auto bri = static_cast<int>(st.iconBrightness);
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::InputInt(S::Get("HUD_Icon_Brightness", "Brightness##iconbri").c_str(), &bri, 5, 20)) {
                    st.iconBrightness = static_cast<std::uint8_t>(std::clamp(bri, 0, 255));
                    dirty = true;
                }
            }
            {
                float ts = st.iconTintStrength;
                ImGuiMCP::SetNextItemWidth(200.f);
                if (ImGuiMCP::SliderFloat(S::Get("HUD_Icon_TintStrength", "Tint Strength##icontintstrength").c_str(),
                                          &ts, 0.f, 1.f, "%.2f")) {
                    st.iconTintStrength = ts;
                    dirty = true;
                }
                if (ImGuiMCP::IsItemHovered())
                    ImGuiMCP::SetTooltip(
                        S::Get("HUD_Icon_TintStrength_Tip",
                               "0 = sem tint  |  1 = força máxima (controlada pelo alpha da Tint Color)")
                            .c_str());
            }

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(S::Get("HUD_Section_Text", "Text").c_str());
            ImGuiMCP::Spacing();

            colorEdit(S::Get("HUD_Text_Color", "Text Color##textcolor").c_str(), st.textColor);

            ImGuiMCP::Spacing();

            {
                bool tsEnabled = st.textShadowEnabled;
                if (ImGuiMCP::Checkbox(S::Get("HUD_TextShadow_Enabled", "Text shadow##textshadowenabled").c_str(),
                                       &tsEnabled)) {
                    st.textShadowEnabled = tsEnabled;
                    dirty = true;
                }
            }
            if (st.textShadowEnabled) {
                colorEdit(S::Get("HUD_TextShadow_Color", "Shadow Color##textshadowcol").c_str(), st.textShadowColor);
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float tsx = st.textShadowOffsetX; ImGuiMCP::InputFloat(
                        S::Get("HUD_TextShadow_OffsetX", "Offset X##textshadowox").c_str(), &tsx, 0.5f, 1.f, "%.1f")) {
                    st.textShadowOffsetX = tsx;
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                float tsy = st.textShadowOffsetY;
                if (ImGuiMCP::InputFloat(S::Get("HUD_TextShadow_OffsetY", "Offset Y##textshadowoy").c_str(), &tsy, 0.5f,
                                         1.f, "%.1f")) {
                    st.textShadowOffsetY = tsy;
                    dirty = true;
                }
            }

            ImGuiMCP::Spacing();
        }

        ImGuiMCP::Spacing();

        if (ImGuiMCP::CollapsingHeader(S::Get("HUD_Section_Popup", "Popup").c_str())) {
            ImGuiMCP::Spacing();

            {
                const std::string popupLayoutNames =
                    S::Get("HUD_Layout_Circular", "Circular") + '\0' + S::Get("HUD_Layout_Horizontal", "Horizontal") +
                    '\0' + S::Get("HUD_Layout_Vertical", "Vertical") + '\0' + S::Get("HUD_Layout_Grid", "Grid") + '\0' +
                    S::Get("HUD_Layout_Follow", "Follow HUD") + '\0';
                auto popupLayoutIdx = static_cast<int>(std::to_underlying(st.popupLayout));
                ImGuiMCP::SetNextItemWidth(180.f);
                if (ImGuiMCP::Combo(S::Get("HUD_PopupLayout_Label", "Layout##popuplayout").c_str(), &popupLayoutIdx,
                                    popupLayoutNames.c_str())) {
                    st.popupLayout = static_cast<IntegratedMagic::HudLayoutType>(popupLayoutIdx);
                    dirty = true;
                }
                ImGuiMCP::Spacing();
            }

            {
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float psr = st.popupSlotRadius; ImGuiMCP::InputFloat(
                        S::Get("HUD_PopupSlotR_Label", "Slot R##popupslotradius").c_str(), &psr, 1.f, 5.f, "%.0f")) {
                    st.popupSlotRadius = std::max(1.f, psr);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float prr = st.popupRingRadius; ImGuiMCP::InputFloat(
                        S::Get("HUD_PopupRingR_Label", "Ring R##popupringradius").c_str(), &prr, 1.f, 5.f, "%.0f")) {
                    st.popupRingRadius = std::max(1.f, prr);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float psg = st.popupSlotGap; ImGuiMCP::InputFloat(
                        S::Get("HUD_PopupGap_Label", "Gap##popupslotgap").c_str(), &psg, 1.f, 5.f, "%.0f")) {
                    st.popupSlotGap = psg;
                    dirty = true;
                }
                ImGuiMCP::Spacing();

                ImGuiMCP::SetNextItemWidth(150.f);
                if (float mww = st.modeWidgetW; ImGuiMCP::InputFloat(
                        S::Get("HUD_ModeWidgetW_Label", "Widget W##modewidgetw").c_str(), &mww, 1.f, 5.f, "%.0f")) {
                    st.modeWidgetW = std::max(1.f, mww);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                if (auto oa = static_cast<int>(st.overlayAlpha); ImGuiMCP::InputInt(
                        S::Get("HUD_OverlayAlpha_Label", "Overlay Alpha##overlayalpha").c_str(), &oa, 5, 20)) {
                    st.overlayAlpha = static_cast<std::uint8_t>(std::clamp(oa, 0, 255));
                    dirty = true;
                }

                ImGuiMCP::Spacing();

                ImGuiMCP::SetNextItemWidth(150.f);
                if (float pox = st.popupOffsetX; ImGuiMCP::InputFloat(
                        S::Get("HUD_PopupOffsetX_Label", "Offset X##popupox").c_str(), &pox, 1.f, 5.f, "%.0f")) {
                    st.popupOffsetX = pox;
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                float poy = st.popupOffsetY;
                if (ImGuiMCP::InputFloat(S::Get("HUD_PopupOffsetY_Label", "Offset Y##popupoy").c_str(), &poy, 1.f, 5.f,
                                         "%.0f")) {
                    st.popupOffsetY = poy;
                    dirty = true;
                }
            }

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(S::Get("HUD_Section_Overlay", "Overlay").c_str());
            ImGuiMCP::Spacing();

            colorEdit(S::Get("HUD_Overlay_Color", "Color##overlaycolor").c_str(), st.overlayColor);
            {
                float vs = st.vignetteStrength;
                ImGuiMCP::SetNextItemWidth(200.f);
                if (ImGuiMCP::SliderFloat(S::Get("HUD_Vignette_Strength", "Vignette##vignettestrength").c_str(), &vs,
                                          0.f, 1.f, "%.2f")) {
                    st.vignetteStrength = vs;
                    dirty = true;
                }
            }
            if (st.vignetteStrength > 0.f) {
                colorEdit(S::Get("HUD_Vignette_Color", "Vignette Color##vignettecolor").c_str(), st.vignetteColor);
            }

            ImGuiMCP::Spacing();
        }

        ImGuiMCP::Spacing();

        if (ImGuiMCP::CollapsingHeader(S::Get("HUD_Section_SlotShape", "Slot Shape").c_str())) {
            ImGuiMCP::Spacing();

            if (auto& shape = st.slotShape; !shape.useCustomShape) {
                ImGuiMCP::SeparatorText(S::Get("HUD_Section_Corner", "Corner Style").c_str());
                ImGuiMCP::Spacing();

                {
                    const std::string cornerNames = S::Get("HUD_Corner_Round", "Round") + '\0' +
                                                    S::Get("HUD_Corner_Square", "Square") + '\0' +
                                                    S::Get("HUD_Corner_Notched", "Notched") + '\0' +
                                                    S::Get("HUD_Corner_Chamfered", "Chamfered") + '\0';
                    auto csi = static_cast<int>(std::to_underlying(st.slotCornerStyle));
                    ImGuiMCP::SetNextItemWidth(160.f);
                    if (ImGuiMCP::Combo(S::Get("HUD_CornerStyle_Label", "Style##cornerstyle").c_str(), &csi,
                                        cornerNames.c_str())) {
                        st.slotCornerStyle = static_cast<IntegratedMagic::CornerStyle>(csi);
                        dirty = true;
                    }
                    if (st.slotCornerStyle != IntegratedMagic::CornerStyle::Square) {
                        ImGuiMCP::SameLine();
                        float cs = st.slotCornerSize;
                        ImGuiMCP::SetNextItemWidth(150.f);
                        if (ImGuiMCP::InputFloat(S::Get("HUD_CornerSize_Label", "Size##cornersize").c_str(), &cs, 1.f,
                                                 5.f, "%.1f")) {
                            st.slotCornerSize = std::clamp(cs, 0.f, 32.f);
                            dirty = true;
                        }
                    }
                }

                ImGuiMCP::Spacing();
                if (ImGuiMCP::Button(S::Get("Shape_SwitchCustom", "Usar forma customizada...##switchcustom").c_str())) {
                    shape.useCustomShape = true;
                    dirty = true;
                }
            } else {
                ImGuiMCP::SeparatorText(S::Get("Shape_CustomShape", "Forma Customizada").c_str());
                ImGuiMCP::Spacing();

                if (ImGuiMCP::Button(
                        S::Get("Shape_SwitchCorner", "< Voltar para Corner Style##switchtocorner").c_str())) {
                    shape.useCustomShape = false;
                    dirty = true;
                }
                ImGuiMCP::Spacing();

                DrawShapeEditor(dirty);
            }

            ImGuiMCP::Spacing();
        }

        ImGuiMCP::Spacing();

        if (ImGuiMCP::CollapsingHeader(S::Get("HUD_Section_ButtonLabels", "Button Labels").c_str())) {
            ImGuiMCP::Spacing();

            const std::string lblVisNames = S::Get("HUD_BtnLbl_Never", "Never") + '\0' +
                                            S::Get("HUD_BtnLbl_Always", "Always") + '\0' +
                                            S::Get("HUD_BtnLbl_OnModifier", "On modifier") + '\0';
            auto lblVisIdx = static_cast<int>(std::to_underlying(st.buttonLabelVisibility));
            ImGuiMCP::SetNextItemWidth(180.f);
            if (ImGuiMCP::Combo(S::Get("HUD_BtnLbl_Visibility", "Visibility##btnlblvis").c_str(), &lblVisIdx,
                                lblVisNames.c_str())) {
                st.buttonLabelVisibility = static_cast<IntegratedMagic::ButtonLabelVisibility>(lblVisIdx);
                dirty = true;
            }

            ImGuiMCP::Spacing();

            {
                using C = IntegratedMagic::ButtonLabelCorner;
                ImGuiMCP::TextDisabled("%s", S::Get("HUD_BtnLbl_Corner", "Corner").c_str());

                constexpr float kBtnSz = 28.f;
                constexpr float kGap = 2.f;
                constexpr float kInvis = kBtnSz + kGap;

                auto cornerBtn = [&](C corner, const char* id) {
                    const bool active = (st.buttonLabelCorner == corner);
                    if (active) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, IM_COL32(180, 120, 30, 220));
                    if (ImGuiMCP::Button(id, {kBtnSz, kBtnSz})) {
                        st.buttonLabelCorner = corner;
                        dirty = true;
                    }
                    if (active) ImGuiMCP::PopStyleColor();
                };

                ImGuiMCP::Dummy({kInvis, kBtnSz});
                ImGuiMCP::SameLine(0.f, kGap);
                cornerBtn(C::Top, "##BL_T");
                ImGuiMCP::SameLine(0.f, kGap);
                ImGuiMCP::Dummy({kInvis, kBtnSz});

                cornerBtn(C::Left, "##BL_L");
                ImGuiMCP::SameLine(0.f, kGap);
                ImGuiMCP::Dummy({kBtnSz, kBtnSz});
                ImGuiMCP::SameLine(0.f, kGap);
                cornerBtn(C::Right, "##BL_R");

                ImGuiMCP::Dummy({kInvis, kBtnSz});
                ImGuiMCP::SameLine(0.f, kGap);
                cornerBtn(C::Bottom, "##BL_B");

                ImGuiMCP::SameLine(0.f, 20.f);
                ImGuiMCP::BeginGroup();
                {
                    const bool tc = (st.buttonLabelCorner == C::TowardCenter);
                    if (tc) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, IM_COL32(180, 120, 30, 220));
                    if (ImGuiMCP::Button(S::Get("HUD_BtnLbl_TowardCenter", "Inward##tc").c_str(),
                                         {0.f, kBtnSz * 1.5f})) {
                        st.buttonLabelCorner = C::TowardCenter;
                        dirty = true;
                    }
                    if (tc) ImGuiMCP::PopStyleColor();
                }
                {
                    const bool ac = (st.buttonLabelCorner == C::AwayFromCenter);
                    if (ac) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, IM_COL32(180, 120, 30, 220));
                    if (ImGuiMCP::Button(S::Get("HUD_BtnLbl_AwayFromCenter", "Outward##ac").c_str(),
                                         {0.f, kBtnSz * 1.5f})) {
                        st.buttonLabelCorner = C::AwayFromCenter;
                        dirty = true;
                    }
                    if (ac) ImGuiMCP::PopStyleColor();
                }
                ImGuiMCP::EndGroup();
            }

            ImGuiMCP::Spacing();

            ImGuiMCP::SetNextItemWidth(150.f);
            if (float iconSz = st.buttonLabelIconSize; ImGuiMCP::InputFloat(
                    S::Get("HUD_BtnLbl_IconSize", "Icon size##btnlblsz").c_str(), &iconSz, 1.f, 5.f, "%.0f")) {
                st.buttonLabelIconSize = std::max(4.f, iconSz);
                dirty = true;
            }
            ImGuiMCP::SameLine();
            ImGuiMCP::SetNextItemWidth(150.f);
            if (float iconSpc = st.buttonLabelIconSpacing; ImGuiMCP::InputFloat(
                    S::Get("HUD_BtnLbl_IconSpacing", "Spacing##btnlblspc").c_str(), &iconSpc, 1.f, 5.f, "%.0f")) {
                st.buttonLabelIconSpacing = iconSpc;
                dirty = true;
            }
            ImGuiMCP::SameLine();
            ImGuiMCP::SetNextItemWidth(150.f);
            if (float margin = st.buttonLabelMargin; ImGuiMCP::InputFloat(
                    S::Get("HUD_BtnLbl_Margin", "Margin##btnlblmar").c_str(), &margin, 1.f, 5.f, "%.0f")) {
                st.buttonLabelMargin = margin;
                dirty = true;
            }

            ImGuiMCP::SetNextItemWidth(150.f);
            if (float ox2 = st.buttonLabelOffsetX;
                ImGuiMCP::InputFloat(S::Get("HUD_BtnLbl_OffsetX", "X##btnlblox").c_str(), &ox2, 1.f, 5.f, "%.0f")) {
                st.buttonLabelOffsetX = ox2;
                dirty = true;
            }
            ImGuiMCP::SameLine();
            ImGuiMCP::SetNextItemWidth(150.f);
            if (float oy2 = st.buttonLabelOffsetY;
                ImGuiMCP::InputFloat(S::Get("HUD_BtnLbl_OffsetY", "Y##btnlbloy").c_str(), &oy2, 1.f, 5.f, "%.0f")) {
                st.buttonLabelOffsetY = oy2;
                dirty = true;
            }
            ImGuiMCP::SameLine();
            ImGuiMCP::SetNextItemWidth(150.f);
            float ft = st.buttonLabelFadeTime;
            if (ImGuiMCP::InputFloat(S::Get("HUD_BtnLbl_FadeTime", "Fade##btnlblft").c_str(), &ft, 0.01f, 0.05f,
                                     "%.2f")) {
                st.buttonLabelFadeTime = std::max(0.f, ft);
                dirty = true;
            }
        }

        ImGuiMCP::Spacing();

        if (ImGuiMCP::CollapsingHeader(S::Get("HUD_Section_Colors", "Colors").c_str())) {
            ImGuiMCP::Spacing();

            ImGuiMCP::SeparatorText(S::Get("HUD_Colors_Slots", "Slots").c_str());
            colorEdit(S::Get("HUD_Color_BgActive", "Bg Active##slotbgactive").c_str(), st.slotBgActive);
            colorEdit(S::Get("HUD_Color_BgInactive", "Bg Inactive##slotbginactive").c_str(), st.slotBgInactive);
            colorEdit(S::Get("HUD_Color_RingInactive", "Ring Inactive##slotringinactive").c_str(), st.slotRingInactive);
            colorEdit(S::Get("HUD_Color_RingActive", "Ring Active##slotringactive").c_str(), st.slotRingActive);
            u8Edit(S::Get("HUD_Color_RingActiveAlpha", "Ring Active Alpha##slotringactivealpha").c_str(),
                   st.slotRingActiveAlpha);
            {
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float rw = st.slotRingWidth; ImGuiMCP::InputFloat(
                        S::Get("HUD_Color_RingWidth", "Ring Width##slotrw").c_str(), &rw, 0.5f, 1.f, "%.1f")) {
                    st.slotRingWidth = std::clamp(rw, 0.f, 10.f);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                float rwa = st.slotRingWidthActive;
                if (ImGuiMCP::InputFloat(S::Get("HUD_Color_RingWidthActive", "Active Width##slotringwa").c_str(), &rwa,
                                         0.5f, 1.f, "%.1f")) {
                    st.slotRingWidthActive = std::clamp(rwa, 0.f, 10.f);
                    dirty = true;
                }
            }
            colorEdit(S::Get("HUD_Color_OuterRing", "Outer Ring##slotouterring").c_str(), st.slotOuterRingColor);
            {
                float orw = st.slotOuterRingWidth;
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::InputFloat(S::Get("HUD_Color_OuterRingWidth", "Outer Ring Width##slotouterrw").c_str(),
                                         &orw, 0.5f, 1.f, "%.1f")) {
                    st.slotOuterRingWidth = std::clamp(orw, 0.f, 10.f);
                    dirty = true;
                }
            }
            u8Edit(S::Get("HUD_Color_IconAlpha", "Icon Alpha##iconalpha").c_str(), st.iconAlpha);
            colorEdit(S::Get("HUD_Color_EmptySlot", "Empty Slot##emptyslotcolor").c_str(), st.emptySlotColor);

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(S::Get("HUD_Colors_Gradient", "Background Gradient").c_str());
            ImGuiMCP::Spacing();

            {
                const std::string gradNames = S::Get("HUD_Grad_None", "None") + '\0' +
                                              S::Get("HUD_Grad_Radial", "Radial") + '\0' +
                                              S::Get("HUD_Grad_Linear", "Linear") + '\0';
                auto gti = static_cast<int>(std::to_underlying(st.slotGradientType));
                ImGuiMCP::SetNextItemWidth(140.f);
                if (ImGuiMCP::Combo(S::Get("HUD_Grad_Type", "Type##gradtype").c_str(), &gti, gradNames.c_str())) {
                    st.slotGradientType = static_cast<IntegratedMagic::GradientType>(gti);
                    dirty = true;
                }
            }
            if (st.slotGradientType != IntegratedMagic::GradientType::None) {
                colorEdit(S::Get("HUD_Grad_Start", "Start Color##gradstart").c_str(), st.slotGradientStart);
                colorEdit(S::Get("HUD_Grad_End", "End Color##gradend").c_str(), st.slotGradientEnd);
                if (st.slotGradientType == IntegratedMagic::GradientType::Linear) {
                    float ga = st.slotGradientAngle;
                    ImGuiMCP::SetNextItemWidth(160.f);
                    if (ImGuiMCP::SliderFloat(S::Get("HUD_Grad_Angle", "Angle##gradangle").c_str(), &ga, 0.f, 360.f,
                                              "%.0f deg")) {
                        st.slotGradientAngle = ga;
                        dirty = true;
                    }
                } else {
                    float gro = st.slotGradientRadialOffset;
                    ImGuiMCP::SetNextItemWidth(160.f);
                    if (ImGuiMCP::SliderFloat(S::Get("HUD_Grad_RadialOffset", "Center Offset##gradradial").c_str(),
                                              &gro, -1.f, 1.f, "%.2f")) {
                        st.slotGradientRadialOffset = gro;
                        dirty = true;
                    }
                }
            }

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(S::Get("HUD_Colors_RingCenter", "Ring Center").c_str());
            colorEdit(S::Get("HUD_Color_RingCenterFill", "Fill##ringcenterfill").c_str(), st.ringCenterFill);
            colorEdit(S::Get("HUD_Color_RingCenterBorder", "Border##ringcenterborder").c_str(), st.ringCenterBorder);

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(S::Get("HUD_Colors_Glow", "Glow").c_str());
            ImGuiMCP::Spacing();

            {
                const std::string glowStyleNames = S::Get("HUD_Glow_Ring", "Ring") + '\0' +
                                                   S::Get("HUD_Glow_Fill", "Fill") + '\0' +
                                                   S::Get("HUD_Glow_Both", "Both") + '\0';
                auto gsi = static_cast<int>(std::to_underlying(st.glowStyle));
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::Combo(S::Get("HUD_Glow_Style", "Style##glowstyle").c_str(), &gsi,
                                    glowStyleNames.c_str())) {
                    st.glowStyle = static_cast<IntegratedMagic::GlowStyle>(gsi);
                    dirty = true;
                }
            }

            {
                auto gl = static_cast<int>(st.glowLayers);
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::InputInt(S::Get("HUD_Glow_Layers", "Layers##glowlayers").c_str(), &gl, 1, 1)) {
                    st.glowLayers = static_cast<std::uint8_t>(std::clamp(gl, 1, 5));
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                float gr = st.glowRadius;
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::InputFloat(S::Get("HUD_Glow_Radius", "Radius##glowradius").c_str(), &gr, 0.5f, 1.f,
                                         "%.1f")) {
                    st.glowRadius = std::clamp(gr, 0.5f, 20.f);
                    dirty = true;
                }
            }

            {
                float gi = st.glowIntensity;
                ImGuiMCP::SetNextItemWidth(180.f);
                if (ImGuiMCP::SliderFloat(S::Get("HUD_Glow_Intensity", "Intensity##glowintensity").c_str(), &gi, 0.f,
                                          2.f, "%.2f")) {
                    st.glowIntensity = gi;
                    dirty = true;
                }
            }

            {
                float ps = st.pulseSpeed;
                ImGuiMCP::SetNextItemWidth(180.f);
                if (ImGuiMCP::SliderFloat(S::Get("HUD_Glow_PulseSpeed", "Pulse Speed##pulsespeed").c_str(), &ps, 0.f,
                                          20.f, "%.1f")) {
                    st.pulseSpeed = ps;
                    dirty = true;
                }
            }

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(S::Get("HUD_Colors_Schools", "School Colors").c_str());

            if (ImGuiMCP::BeginTable("##schoolcolors", 2, ImGuiMCP::ImGuiTableFlags_BordersInnerV)) {
                ImGuiMCP::TableSetupColumn(S::Get("HUD_Colors_Fill", "Fill").c_str(),
                                           ImGuiMCP::ImGuiTableColumnFlags_WidthStretch);
                ImGuiMCP::TableSetupColumn(S::Get("HUD_Colors_Glow", "Glow").c_str(),
                                           ImGuiMCP::ImGuiTableColumnFlags_WidthStretch);
                ImGuiMCP::TableHeadersRow();

                auto schoolRow = [&](std::string_view nameKey, std::string_view nameFallback, std::uint32_t& fill,
                                     std::uint32_t& glow) {
                    const std::string name = S::Get(nameKey, nameFallback);
                    ImGuiMCP::TableNextRow();
                    ImGuiMCP::TableSetColumnIndex(0);
                    colorEdit((name + "##f").c_str(), fill);
                    ImGuiMCP::TableSetColumnIndex(1);
                    colorEdit((name + "##g").c_str(), glow);
                };

                schoolRow("HUD_School_Alteration", "Alteration", st.alterationFill, st.alterationGlow);
                schoolRow("HUD_School_Conjuration", "Conjuration", st.conjurationFill, st.conjurationGlow);
                schoolRow("HUD_School_Destruction", "Destruction", st.destructionFill, st.destructionGlow);
                schoolRow("HUD_School_Illusion", "Illusion", st.illusionFill, st.illusionGlow);
                schoolRow("HUD_School_Restoration", "Restoration", st.restorationFill, st.restorationGlow);
                schoolRow("HUD_School_Default", "Default", st.defaultFill, st.defaultGlow);
                schoolRow("HUD_School_Empty", "Empty", st.emptyFill, st.emptyFill);

                ImGuiMCP::EndTable();
            }
            ImGuiMCP::Spacing();
        }
    }

    void DrawPatchesTab(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        if (bool v1 = cfg.skipEquipAnimationPatch; ImGuiMCP::Checkbox(
                IntegratedMagic::Strings::Get("Item_SkipEquipAnim", "Skip equip animation").c_str(), &v1)) {
            cfg.skipEquipAnimationPatch = v1;
            dirty = true;
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s", IntegratedMagic::Strings::Get("Tooltip_SkipEquipAnim",
                                                    "Skips the equip animation when activating a slot via hotkey.\n"
                                                    "Recommended for faster spell swapping.")
                          .c_str());
        }

        if (bool v2 = cfg.skipEquipAnimationOnReturnPatch; ImGuiMCP::Checkbox(
                IntegratedMagic::Strings::Get("Item_SkipEquipAnimReturn", "Skip equip animation on return").c_str(),
                &v2)) {
            cfg.skipEquipAnimationOnReturnPatch = v2;
            dirty = true;
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s", IntegratedMagic::Strings::Get("Tooltip_SkipEquipAnimReturn",
                                                    "Skips the equip animation when restoring the previous snapshot\n"
                                                    "After exiting a slot.")
                          .c_str());
        }

        if (bool v3 = cfg.requireExclusiveHotkeyPatch; ImGuiMCP::Checkbox(
                IntegratedMagic::Strings::Get("Item_RequireExclusiveHotkey", "Require exclusive hotkey").c_str(),
                &v3)) {
            cfg.requireExclusiveHotkeyPatch = v3;
            dirty = true;
        }

        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s", IntegratedMagic::Strings::Get("Tooltip_RequireExclusiveHotkey",
                                                    "When enabled, a hotkey combo only triggers if no other keys\n"
                                                    "are held at the same time. Prevents accidental activation\n"
                                                    "during combat or movement.")
                          .c_str());
        }

        if (bool v4 = cfg.pressBothAtSamePatch; ImGuiMCP::Checkbox(
                IntegratedMagic::Strings::Get("Item_PressBothAtSame", "Press both at the same time").c_str(), &v4)) {
            cfg.pressBothAtSamePatch = v4;
            dirty = true;
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s", IntegratedMagic::Strings::Get("Tooltip_PressBothAtSame",
                                                    "When enabled, all keys in a combo must be pressed within\n"
                                                    "0.2 seconds of each other.\n"
                                                    "Holding one key and pressing the other later will not activate\n"
                                                    "the slot.")
                          .c_str());
        }

        if (bool v5 = cfg.skipChannelingPatch;
            ImGuiMCP::Checkbox(IntegratedMagic::Strings::Get("Item_SkipChanneling", "Skip channeling").c_str(), &v5)) {
            cfg.skipChannelingPatch = v5;
            dirty = true;
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s", IntegratedMagic::Strings::Get("Tooltip_SkipChanneling",
                                                    "When enabled, Cast spells in Automatic mode fire instantly\n"
                                                    "without the charging animation.\n"
                                                    "Only affects Fire-and-Forget spells (not Concentration or Bound).")
                          .c_str());
        }

        if (bool v6 = cfg.requireWeaponDrawnPatch;
            ImGuiMCP::Checkbox(IntegratedMagic::Strings::Get("Item_RequireWeaponDrawn", "Require weapon drawn").c_str(),
                               &v6)) {
            cfg.requireWeaponDrawnPatch = v6;
            dirty = true;
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s", IntegratedMagic::Strings::Get("Tooltip_RequireWeaponDrawn",
                                                    "When enabled, hotkeys only cast while your weapon is drawn.\n"
                                                    "Prevents accidental casts from mis-pressed hotkeys in towns\n"
                                                    "and safe areas.")
                          .c_str());
        }
    }
}

// ---- Icon editor tab (per-spell custom icon binding) ----

namespace {

    RE::FormID g_iconSelectedSpell{0};
    char g_iconSpellFilter[128] = "";
    char g_iconSearch[128] = "";

    // 图标选择器（##IconPicker）可视区的 y 边界（绝对屏幕坐标）。在 DrawIconEditorTab 里，
    // 右侧 child BeginChild 后立即用 GetCursorScreenPos 记录顶部、用明确传入的高度算底部。
    // 这是可靠的可视区边界（不依赖 GetWindowPos / GetWindowContentRegionMax——那两个在
    // SKSEMenuFramework 的 child 内基准不一致，会算错）。
    float g_pickerTopY = 0.f;
    float g_pickerBottomY = 0.f;

    bool AssignIconToSpell(RE::FormID formID, const std::string& iconKey) {
        if (!formID) return false;
        auto& adapter = IntegratedMagic::Config::MagicConfigAdapter::Get();
        auto settings = adapter.GetOrCreateSpellSettings(formID, RE::TESForm::LookupByID(formID));
        if (settings.icon == iconKey) return false;
        settings.icon = iconKey;
        adapter.SetSpellSettings(formID, settings);
        // Delayed save: only persisted when the user clicks "Apply changes".
        return true;
    }

    bool ClearSpellIcon(RE::FormID formID) {
        if (!formID) return false;
        auto& adapter = IntegratedMagic::Config::MagicConfigAdapter::Get();
        auto settings = adapter.GetOrCreateSpellSettings(formID, RE::TESForm::LookupByID(formID));
        if (settings.icon.empty()) return false;
        settings.icon.clear();
        adapter.SetSpellSettings(formID, settings);
        // Delayed save: only persisted when the user clicks "Apply changes".
        return true;
    }

    std::vector<RE::TESForm*> CollectLearnedSpells() {
        std::vector<RE::TESForm*> out;
        auto* pc = RE::PlayerCharacter::GetSingleton();
        if (!pc) return out;

        // Mirrors SpellHotbar2's get_player_known_spells: collect spells from the race's
        // actor effects (SPLO), the actor base's spell list, and runtime added spells.
        // Passive/constant-effect spells (invisible in the Magic Menu) and UI-hidden
        // spells (SPIT flag 0x8000) are excluded. Shouts are included too so their
        // icons can be customized.
        using CastingType = RE::MagicSystem::CastingType;
        constexpr auto kSpellHideInUI = static_cast<RE::SpellItem::SpellFlag>(1u << 15);

        std::unordered_set<RE::FormID> seen;

        auto addSpell = [&](RE::SpellItem* spell) {
            if (!spell) return;
            if (spell->GetCastingType() == CastingType::kConstantEffect) return;  // passive
            if (spell->data.flags.any(kSpellHideInUI)) return;
            if (!seen.insert(spell->GetFormID()).second) return;
            out.push_back(spell);
        };

        auto addShout = [&](RE::TESShout* shout) {
            if (!shout) return;
            if (!seen.insert(shout->GetFormID()).second) return;
            out.push_back(shout);
        };

        if (auto* race = pc->GetRace()) {
            if (auto* fx = race->actorEffects) {
                for (std::uint32_t i = 0; i < fx->numSpells; ++i) addSpell(fx->spells[i]);
                for (std::uint32_t i = 0; i < fx->numShouts; ++i) addShout(fx->shouts[i]);
            }
        }

        if (auto* base = pc->GetActorBase()) {
            if (auto* list = base->GetSpellList()) {
                for (std::uint32_t i = 0; i < list->numSpells; ++i) addSpell(list->spells[i]);
                for (std::uint32_t i = 0; i < list->numShouts; ++i) addShout(list->shouts[i]);
            }
        }

        for (auto* spell : pc->GetActorRuntimeData().addedSpells) addSpell(spell);

        std::ranges::sort(out, [](const RE::TESForm* a, const RE::TESForm* b) {
            const char* na = a->GetName();
            const char* nb = b->GetName();
            if (!na || !*na) return (nb && *nb);
            if (!nb || !*nb) return false;
            return _stricmp(na, nb) < 0;
        });
        return out;
    }

    void DrawSpellIconPreview(const IntegratedMagic::TextureManager::Image& img, float size) {
        if (!img.valid()) {
            ImGuiMCP::Dummy(ImGuiMCP::ImVec2(size, size));
            return;
        }
        ImGuiMCP::Image(reinterpret_cast<ImGuiMCP::ImTextureID>(img.texture), ImGuiMCP::ImVec2(size, size),
                        ImGuiMCP::ImVec2(img.u0, img.v0), ImGuiMCP::ImVec2(img.u1, img.v1));
    }

    // ---- 双击放大图标：双击图集图标 / 已学法术，弹出放大版图标窗口 ----

    bool g_magnifyOpen = false;
    bool g_magnifyFocusRequested = false;  // 双击打开时置位，弹窗 Begin 后聚焦到最前
    IntegratedMagic::TextureManager::Image g_magnifyImg{};
    std::string g_magnifyLabel;

    void OpenMagnify(const IntegratedMagic::TextureManager::Image& img, const std::string& label) {
        g_magnifyImg = img;
        g_magnifyLabel = label;
        g_magnifyOpen = true;
        g_magnifyFocusRequested = true;
    }

    // 双击判定（坐标 + 图标选择器可视区约束，供图集图标用；避免滚动后漂移图标误触）。
    bool ManualDoubleClickInRect(float x0, float y0, float x1, float y1) {
        ImGuiMCP::ImVec2 mouse{};
        ImGuiMCP::GetMousePos(&mouse);
        const bool inPicker = mouse.y >= g_pickerTopY && mouse.y <= g_pickerBottomY;
        const bool inRect = mouse.x >= x0 && mouse.x <= x1 && mouse.y >= y0 && mouse.y <= y1;
        return inRect && inPicker && ImGuiMCP::IsMouseDoubleClicked(ImGuiMCP::ImGuiMouseButton_Left);
    }

    // 放大图标弹窗。
    void DrawMagnifyPopup() {
        if (!g_magnifyOpen) return;
        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f),
                                   ImGuiMCP::ImGuiCond_FirstUseEver, ImGuiMCP::ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2(320.f, 360.f), ImGuiMCP::ImGuiCond_Always);
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("Icon_MagnifyTitle", "图标预览").c_str(), &g_magnifyOpen,
                             ImGuiMCP::ImGuiWindowFlags_NoResize | ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }
        if (g_magnifyFocusRequested) {
            ImGuiMCP::SetWindowFocus();
            g_magnifyFocusRequested = false;
        }
        if (g_magnifyImg.valid()) {
            constexpr float kSize = 256.f;
            ImGuiMCP::Image(reinterpret_cast<ImGuiMCP::ImTextureID>(g_magnifyImg.texture), ImGuiMCP::ImVec2(kSize, kSize),
                            ImGuiMCP::ImVec2(g_magnifyImg.u0, g_magnifyImg.v0),
                            ImGuiMCP::ImVec2(g_magnifyImg.u1, g_magnifyImg.v1));
        }
        if (!g_magnifyLabel.empty()) {
            ImGuiMCP::TextUnformatted(g_magnifyLabel.c_str());
        }
        ImGuiMCP::End();
    }

    // 坐标判定：鼠标左键点击、鼠标落在矩形内、且鼠标落在"图标选择器可视区"内。
    //
    // 背景：图标选择器（##IconPicker）是可滚动 child。图集滚动后，滚出可视区的图标虽然不再可见，
    // 但其 item 矩形（GetItemRectMin/Max 的绝对坐标）仍然存在、会漂移到 child 上方（顶部 Tab 栏的
    // "法术图标"/"预设"等按钮位置）。若只看"鼠标在矩形内"，就会把"点顶部 Tab 按钮 / 拖动菜单"
    // 误判成"点了这个看不见的图标"→ 图标被误换。
    //
    // 修复：额外要求鼠标 y 落在图标选择器的可视区 [g_pickerTopY, g_pickerBottomY] 内。这个边界由
    // DrawIconEditorTab 在 child 进入时用 GetCursorScreenPos（布局光标真实位置）+ 明确传入的 child 高度
    // 记录，是可靠来源。注意：不能用 GetWindowPos + GetWindowContentRegionMax 现算——这两个在
    // SKSEMenuFramework 的 child 内基准不一致（一个是窗口 pos、一个是相对偏移），叠加会算错，
    // 导致把正常点击也误杀（"点了没反应"）。
    bool ManualClickInRect(float x0, float y0, float x1, float y1) {
        // 有弹窗打开（如双击放大预览）时，禁用图集坐标判定，避免点弹窗关闭按钮等误触图标。
        if (g_magnifyOpen) return false;
        ImGuiMCP::ImVec2 mouse{};
        ImGuiMCP::GetMousePos(&mouse);

        const bool inPicker = mouse.y >= g_pickerTopY && mouse.y <= g_pickerBottomY;

        const bool inRect = mouse.x >= x0 && mouse.x <= x1 && mouse.y >= y0 && mouse.y <= y1;
        const bool clicked = ImGuiMCP::IsMouseClicked(ImGuiMCP::ImGuiMouseButton_Left);
        return inRect && clicked && inPicker;
    }

    bool IconSelectButton(const char* id, const IntegratedMagic::TextureManager::Image& img, float size) {
        if (!img.valid()) return false;

        // 渲染按钮（占位 + 布局）。
        ImGuiMCP::Button(id, ImGuiMCP::ImVec2(size, size));

        // 用按钮的实际渲染矩形做画图与点击判定（ImGui 渲染引擎计算，正确处理滚动/换行/窗口位置），
        // 不用 GetCursorScreenPos 的预测位置，避免滚动后坐标错位导致误触。
        ImGuiMCP::ImVec2 rectMin{}, rectMax{};
        ImGuiMCP::GetItemRectMin(&rectMin);
        ImGuiMCP::GetItemRectMax(&rectMax);

        if (auto* dl = ImGuiMCP::GetWindowDrawList()) {
            constexpr float kPad = 2.f;
            ImGuiMCP::ImDrawListManager::AddImage(dl, reinterpret_cast<ImGuiMCP::ImTextureID>(img.texture),
                                                  ImGuiMCP::ImVec2(rectMin.x + kPad, rectMin.y + kPad),
                                                  ImGuiMCP::ImVec2(rectMax.x - kPad, rectMax.y - kPad),
                                                  ImGuiMCP::ImVec2(img.u0, img.v0), ImGuiMCP::ImVec2(img.u1, img.v1),
                                                  IM_COL32(255, 255, 255, 255));
        }

        // 关键修复：只有 item 真正可见（在 child 窗口可视区内、未被滚动裁剪掉）才参与命中判定。
        // 图标选择器是可滚动 child，滚出可视区的图标虽然不再渲染，但其 item 矩形（GetItemRectMin/Max）
        // 仍然存在、且会落到 child 上方的控件位置（如"法术图标"按钮/菜单空白区），若不检查可见性，
        // 坐标判定就会把"点上方按钮/拖动菜单"误判成"点了这个看不见的图标"→ 图标被误换。
        // 这也解释了为什么"收起图集分组就不误触"：分组折叠后那些图标不再注册 item。
        if (!ImGuiMCP::IsItemVisible()) return false;

        return ManualClickInRect(rectMin.x, rectMin.y, rectMax.x, rectMax.y);
    }

    const char* SchoolIconKey(IntegratedMagic::SpellIconType t) {
        using enum IntegratedMagic::SpellIconType;
        switch (t) {
            case spell_default: return "spell_default";
            case alteration: return "alteration";
            case conjuration: return "conjuration";
            case illusion: return "illusion";
            case restoration: return "restoration";
            case destruction: return "destruction";
            case destruction_fire: return "destruction_fire";
            case destruction_frost: return "destruction_frost";
            case destruction_shock: return "destruction_shock";
            case power: return "power";
            case shout: return "shout";
            default: return "spell_default";
        }
    }

    // 双击"延迟绑定"：单击图集图标时不立即绑定，先记为待绑定；若在双击窗口内发生第二击
    // （双击），则取消待绑定、改打开放大弹窗。过了双击窗口仍未第二击，才真正执行绑定。
    // 这样双击图集图标只打开放大、不会误改左边选中的法术图标。
    struct PendingIconBind {
        bool active = false;
        std::string fullKey;
        double timestamp = 0.0;
    };
    PendingIconBind g_pendingBind;

    void ProcessPendingIconBind(bool& dirty) {
        if (!g_pendingBind.active) return;
        const float dblTime = ImGuiMCP::GetIO()->MouseDoubleClickTime;
        if ((ImGuiMCP::GetTime() - g_pendingBind.timestamp) > static_cast<double>(dblTime)) {
            if (AssignIconToSpell(g_iconSelectedSpell, g_pendingBind.fullKey)) dirty = true;
            g_pendingBind.active = false;
        }
    }

    void DrawIconGrid(const std::vector<std::pair<std::string, const IntegratedMagic::TextureManager::Image*>>& icons,
                      float btnSize, bool atlasPrefix, bool& dirty) {
        const float window_visible_x2 = ImGuiMCP::GetWindowPos().x + ImGuiMCP::GetWindowContentRegionMax().x;
        constexpr float kSpacing = 4.f;
        for (std::size_t i = 0; i < icons.size(); ++i) {
            const auto& [key, img] = icons[i];
            ImGuiMCP::PushID(static_cast<int>(i));
            const std::string id = "##ic" + std::to_string(i);
            if (IconSelectButton(id.c_str(), *img, btnSize)) {
                const std::string fullKey = atlasPrefix ? "atlas:" + key : key;
                // 延迟绑定：先记为待绑定，双击窗口内若双击则取消（见下方），否则超时后执行。
                g_pendingBind.active = true;
                g_pendingBind.fullKey = fullKey;
                g_pendingBind.timestamp = ImGuiMCP::GetTime();
            }
            // 悬停显示名字（中文），双击弹出放大版图标。
            const std::string display = IntegratedMagic::TextureManager::GetAtlasDisplayName(key);
            const std::string shownName = display.empty() ? key : display;
            if (ImGuiMCP::IsItemHovered()) {
                ImGuiMCP::SetTooltip("%s", shownName.c_str());
            }
            {
                ImGuiMCP::ImVec2 rMin{}, rMax{};
                ImGuiMCP::GetItemRectMin(&rMin);
                ImGuiMCP::GetItemRectMax(&rMax);
                if (ManualDoubleClickInRect(rMin.x, rMin.y, rMax.x, rMax.y)) {
                    g_pendingBind.active = false;  // 双击：取消待绑定，只打开放大弹窗
                    OpenMagnify(*img, shownName);
                }
            }
            // SpellHotbar2's wrap math: Button's size IS its real width, so btnSize is exact.
            ImGuiMCP::ImVec2 itemRectMax{};
            ImGuiMCP::GetItemRectMax(&itemRectMax);
            const float last_x2 = itemRectMax.x;
            const float next_x2 = last_x2 + kSpacing + btnSize;
            if (i + 1 < icons.size() && next_x2 < window_visible_x2) ImGuiMCP::SameLine();
            ImGuiMCP::PopID();
        }
    }

    void DrawIconEditorTab(bool& dirty) {
        ImGuiMCP::Spacing();

        // 记录主窗口剩余高度，作为右侧图标选择器 child 的明确高度（用于可靠计算可视区边界）。
        ImGuiMCP::ImVec2 avail{};
        ImGuiMCP::GetContentRegionAvail(&avail);
        const float pickerH = std::max(avail.y, 100.f);

        // 加宽左侧"已学法术"列：让右侧图集选择器整体右移，减少与顶部"法术图标/预设"Tab
        // 在水平方向上的重叠（布局错位，作为可视区边界判定之外的第二道保险）。
        constexpr float kListW = 425.0f;
        ImGuiMCP::BeginChild("##IconSpellList", ImGuiMCP::ImVec2{kListW, 0.0f}, true);

        ImGuiMCP::TextUnformatted(IntegratedMagic::Strings::Get("Icon_Learned", "Learned spells").c_str());
        ImGuiMCP::SetNextItemWidth(-1.0f);
        ImGuiMCP::InputTextWithHint(
            "##IconSpellFilter",
            IntegratedMagic::Strings::Get("Icon_SpellSearchHint", "Pinyin initials / English (hs=Flames)").c_str(),
            g_iconSpellFilter, sizeof(g_iconSpellFilter));
        ImGuiMCP::Spacing();

        const auto spells = CollectLearnedSpells();

        if (spells.empty()) {
            ImGuiMCP::TextWrapped(IntegratedMagic::Strings::Get(
                "Icon_NoLearnedSpells", "未检测到已学习的法术（请确认当前角色已学习法术）。").c_str());
        }

        // 搜索串统一小写（拼音首字母/英文名均为小写匹配）。
        // 注意：必须以 '\0' 结尾的 C 字符串构造，不能 for-range 遍历整个 128 字节缓冲——
        // 那样会把未填写的 '\0' 也加进 filter，导致 filter 永不为空、所有法术被过滤掉。
        std::string filter = g_iconSpellFilter;
        for (char& ch : filter) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 32);
        }

        using enum IntegratedMagic::SpellIconType;
        const auto normalizeSchool = [](IntegratedMagic::SpellIconType t) {
            return (t == destruction_fire || t == destruction_frost || t == destruction_shock) ? destruction : t;
        };

        // 拼音首字母搜索 + 按派系分组。玩家输入英文字母（如 "hs"→火舌术、"zy"→治愈术），
        // 无需中文输入法；英文法术名也可直接用英文字母搜。
        std::map<IntegratedMagic::SpellIconType, std::vector<RE::TESForm*>> grouped;
        for (auto* form : spells) {
            const char* nm = form->GetName();
            const std::string name = (nm && *nm) ? nm : "?";
            if (!filter.empty() && ToPinyinSearchKey(name).find(filter) == std::string::npos) continue;

            auto* si = form->As<RE::SpellItem>();
            const auto type = normalizeSchool(si ? IntegratedMagic::TextureManager::ClassifySpell(si)
                                                 : (form->As<RE::TESShout>() ? shout : spell_default));
            grouped[type].push_back(form);
        }

        const auto schoolName = [](IntegratedMagic::SpellIconType t) -> std::string {
            switch (t) {
                using enum IntegratedMagic::SpellIconType;
                case destruction: return IntegratedMagic::Strings::Get("School_Destruction", "Destruction");
                case restoration: return IntegratedMagic::Strings::Get("School_Restoration", "Restoration");
                case alteration: return IntegratedMagic::Strings::Get("School_Alteration", "Alteration");
                case conjuration: return IntegratedMagic::Strings::Get("School_Conjuration", "Conjuration");
                case illusion: return IntegratedMagic::Strings::Get("School_Illusion", "Illusion");
                case power: return IntegratedMagic::Strings::Get("School_Power", "Power");
                case shout: return IntegratedMagic::Strings::Get("School_Shout", "Shout");
                default: return IntegratedMagic::Strings::Get("School_Other", "Other");
            }
        };

        const float kRowPreview = 22.f;
        static constexpr std::array<IntegratedMagic::SpellIconType, 8> kSchoolOrder{
            destruction, restoration, alteration, conjuration, illusion, power, shout, spell_default};

        for (const auto type : kSchoolOrder) {
            const auto it = grouped.find(type);
            if (it == grouped.end()) continue;
            ImGuiMCP::SeparatorText(schoolName(type).c_str());
            for (auto* form : it->second) {
                const char* nm = form->GetName();
                const char* name = (nm && *nm) ? nm : "?";
                const auto& img = IntegratedMagic::TextureManager::GetIconForForm(form->GetFormID());
                DrawSpellIconPreview(img, kRowPreview);
                // 双击左侧图标本身也放大（名字的悬停/双击在下方处理）。
                if (ImGuiMCP::IsItemHovered() && ImGuiMCP::IsMouseDoubleClicked(ImGuiMCP::ImGuiMouseButton_Left)) {
                    OpenMagnify(img, name);
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::PushID(form->GetFormID());
                const bool sel = (g_iconSelectedSpell == form->GetFormID());
                if (ImGuiMCP::Selectable(name, sel)) g_iconSelectedSpell = form->GetFormID();
                // 悬停显示名字 + 双击弹出当前图标的放大版（已绑定显示自定义图标，未绑定显示默认图标）。
                if (ImGuiMCP::IsItemHovered()) {
                    ImGuiMCP::SetTooltip("%s", name);
                    if (ImGuiMCP::IsMouseDoubleClicked(ImGuiMCP::ImGuiMouseButton_Left)) {
                        OpenMagnify(img, name);
                    }
                }
                ImGuiMCP::PopID();
            }
        }

        ImGuiMCP::EndChild();

        ImGuiMCP::SameLine();
        ImGuiMCP::BeginChild("##IconPicker", ImGuiMCP::ImVec2{0.0f, pickerH}, true);
        {
            // 记录图标选择器可视区的 y 边界，供 ManualClickInRect 做"鼠标必须在可视区内"的判定，
            // 杜绝"滚出可视区的图标矩形漂移后误触上方按钮"。
            // 关键：child 滚动后 GetCursorScreenPos 的 y 会随 ScrollY 减小（实测 Scroll=0 时 ≈58，
            // 滚动后变 -1061/-1542/-2182）。若不补偿，g_pickerBottomY 漂移到负坐标，会把滚入视野
            // 的图标（正 y）误杀成"点在 picker 外"（即"下半部分点不到"）。加上当前 ScrollY 后
            // 得到固定的可视区顶部，滚动后边界不再漂移。
            ImGuiMCP::ImVec2 cursor{};
            ImGuiMCP::GetCursorScreenPos(&cursor);
            const float scrollY = ImGuiMCP::GetScrollY();
            g_pickerTopY = cursor.y + scrollY;
            g_pickerBottomY = g_pickerTopY + pickerH;
        }

        auto* selForm = g_iconSelectedSpell ? RE::TESForm::LookupByID(g_iconSelectedSpell) : nullptr;
        auto* selSpellItem = selForm ? selForm->As<RE::SpellItem>() : nullptr;

        if (!selForm) {
            ImGuiMCP::TextDisabled("%s", IntegratedMagic::Strings::Get("Icon_NoSel", "Select a spell on the left.").c_str());
            ImGuiMCP::EndChild();
            return;
        }

        ImGuiMCP::TextUnformatted(selForm->GetName());
        ImGuiMCP::Separator();
        ImGuiMCP::Spacing();

        const auto& curImg = selSpellItem ? IntegratedMagic::TextureManager::GetSpellIcon(selSpellItem)
                                          : IntegratedMagic::TextureManager::GetIconForForm(selForm->GetFormID());
        DrawSpellIconPreview(curImg, 56.f);
        ImGuiMCP::SameLine();

        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Icon_Clear", "Clear icon").c_str())) {
            if (ClearSpellIcon(selForm->GetFormID())) dirty = true;
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Icon_Refresh", "Reload atlas").c_str())) {
            IntegratedMagic::TextureManager::ReloadAtlasIcons();
        }

        ImGuiMCP::Spacing();
        ImGuiMCP::SeparatorText(IntegratedMagic::Strings::Get("Icon_School", "Built-in school icons").c_str());
        ImGuiMCP::Spacing();

        {
            using enum IntegratedMagic::SpellIconType;
            const std::array<IntegratedMagic::SpellIconType, 11> types{
                spell_default, alteration, conjuration, illusion, restoration,
                destruction, destruction_fire, destruction_frost, destruction_shock, power, shout};
            constexpr float kBtn = 40.f;
            const float window_visible_x2 = ImGuiMCP::GetWindowPos().x + ImGuiMCP::GetWindowContentRegionMax().x;
            for (std::size_t i = 0; i < types.size(); ++i) {
                const auto& img = IntegratedMagic::TextureManager::GetIcon(types[i]);
                ImGuiMCP::PushID(static_cast<int>(100000 + i));
                const std::string id = "##school" + std::to_string(i);
                if (IconSelectButton(id.c_str(), img, kBtn)) {
                    if (AssignIconToSpell(selForm->GetFormID(), std::string("school:") + SchoolIconKey(types[i])))
                        dirty = true;
                }
                if (ImGuiMCP::IsItemHovered()) {
                    ImGuiMCP::SetTooltip("%s", SchoolIconKey(types[i]));
                }
                ImGuiMCP::ImVec2 itemRectMax{};
                ImGuiMCP::GetItemRectMax(&itemRectMax);
                const float last_x2 = itemRectMax.x;
                const float next_x2 = last_x2 + 4.f + kBtn;
                if (i + 1 < types.size() && next_x2 < window_visible_x2) ImGuiMCP::SameLine();
                ImGuiMCP::PopID();
            }
        }

        ImGuiMCP::Spacing();
        ImGuiMCP::SeparatorText(IntegratedMagic::Strings::Get("Icon_Atlas", "Atlas icons").c_str());
        ImGuiMCP::Spacing();
        // 搜索栏：左边标题"搜索图标"，右边缩短的输入框（支持拼音首字母 / 英文）。
        ImGuiMCP::TextUnformatted(IntegratedMagic::Strings::Get("Icon_SearchTitle", "搜索图标").c_str());
        ImGuiMCP::SameLine();
        ImGuiMCP::SetNextItemWidth(300.f);
        ImGuiMCP::InputTextWithHint("##IconAtlasSearch",
                                    IntegratedMagic::Strings::Get("Icon_SearchHint", "拼音首字母 / 英文").c_str(),
                                    g_iconSearch, sizeof(g_iconSearch));
        ImGuiMCP::Spacing();

        constexpr float kBtn = 56.f;
        const auto& allAtlas = IntegratedMagic::TextureManager::GetAllAtlasIcons();
        std::string search = g_iconSearch;
        for (char& ch : search) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 32);
        }

        // group atlas icons by "<csvStem>/..." prefix
        std::map<std::string, std::vector<std::pair<std::string, const IntegratedMagic::TextureManager::Image*>>>
            groups;
        for (const auto& [key, img] : allAtlas) {
            const auto slash = key.find('/');
            const std::string group = (slash == std::string::npos) ? key : key.substr(0, slash);
            if (!search.empty()) {
                // 搜索"显示名"（汉化后的名字），支持拼音首字母 + 英文（与左侧已学法术搜索一致）。
                const std::string& display = IntegratedMagic::TextureManager::GetAtlasDisplayName(key);
                const std::string haystack = ToPinyinSearchKey(display.empty() ? key : display);
                if (haystack.find(search) == std::string::npos) continue;
            }
            groups[group].emplace_back(key, &img);
        }

        // Preferred order: default icons, extra icons, then vanilla spells/powers/potions/poisons,
        // then everything else alphabetically.
        static constexpr std::array<const char*, 6> kOrderedGroups{
            "default_icons", "extra_icons", "icons_vanilla", "icons_vanilla_powers", "icons_vanilla_potions",
            "icons_vanilla_poisons"};
        const auto groupRank = [](const std::string& g) -> std::pair<int, std::string> {
            for (std::size_t i = 0; i < kOrderedGroups.size(); ++i)
                if (kOrderedGroups[i] == g) return {static_cast<int>(i), g};
            return {static_cast<int>(kOrderedGroups.size()), g};
        };

        std::vector<std::pair<std::string,
                              std::vector<std::pair<std::string, const IntegratedMagic::TextureManager::Image*>>>>
            ordered;
        ordered.reserve(groups.size());
        for (auto& [group, icons] : groups) ordered.emplace_back(group, std::move(icons));
        std::sort(ordered.begin(), ordered.end(),
                  [&](const auto& a, const auto& b) { return groupRank(a.first) < groupRank(b.first); });

        for (auto& [group, icons] : ordered) {
            const auto& groupsMap = IntegratedMagic::TextureManager::GetAtlasGroups();
            const auto& title = groupsMap.contains(group) ? groupsMap.at(group) : group;
            if (ImGuiMCP::CollapsingHeader(title.c_str())) {
                ImGuiMCP::Spacing();
                DrawIconGrid(icons, kBtn, true, dirty);
                ImGuiMCP::Spacing();
            }
        }

        ImGuiMCP::EndChild();

        // 处理延迟绑定：过了双击窗口仍未双击的单击，才真正绑定图标。
        ProcessPendingIconBind(dirty);
    }

    void DrawModifierRangePicker(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        if (!g_rangePicker.active) return;

        const auto n = cfg.SlotCount();
        constexpr int kPerRow = 10;
        const int rows = static_cast<int>((n + kPerRow - 1) / kPerRow);
        const float winH = std::max(360.f, 150.f + static_cast<float>(rows) * 48.f);
        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f),
                                   ImGuiMCP::ImGuiCond_FirstUseEver, ImGuiMCP::ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2(640.f, winH), ImGuiMCP::ImGuiCond_Always);
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("ModRange_Title", "Set modifier range").c_str(),
                             &g_rangePicker.active,
                             ImGuiMCP::ImGuiWindowFlags_NoResize | ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }

        // 点击设置修饰键/编辑范围时若弹窗已存在（被菜单盖住），弹到最前。
        if (g_rangePickerFocusRequested) {
            ImGuiMCP::SetWindowFocus();
            g_rangePickerFocusRequested = false;
        }

        const bool preAnchored = (g_rangePicker.firstPick >= 0);
        ImGuiMCP::TextWrapped(IntegratedMagic::Strings::Get(
            preAnchored ? "ModRange_Hint_Anchored" : "ModRange_Hint",
            preAnchored ? "Start is the marked slot — click the end slot number"
                        : "Click two slot numbers to pick the range (first = start, second = end)")
                                      .c_str());
        ImGuiMCP::Spacing();
        ImGuiMCP::Spacing();

        for (std::uint32_t i = 0; i < n; ++i) {
            const bool picked = (g_rangePicker.firstPick == static_cast<int>(i));
            ImGuiMCP::PushID(static_cast<int>(i));
            if (picked) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, IM_COL32(180, 120, 30, 220));
            const std::string label = std::to_string(i + 1);
            if (ImGuiMCP::Button(label.c_str(), ImGuiMCP::ImVec2(52.f, 44.f))) {
                if (g_rangePicker.firstPick < 0) {
                    g_rangePicker.firstPick = static_cast<int>(i);
                } else {
                    const int s = std::min(g_rangePicker.firstPick, static_cast<int>(i));
                    const int e = std::max(g_rangePicker.firstPick, static_cast<int>(i));
                    auto& mods = g_rangePicker.wantKeyboard ? cfg.modifierKeyboard : cfg.modifierGamepad;
                    const bool isEdit = (g_rangePicker.editIndex >= 0 &&
                                         static_cast<std::size_t>(g_rangePicker.editIndex) < mods.size());
                    const int editIdx = isEdit ? g_rangePicker.editIndex : -1;
                    // 不同修饰键的管理范围允许重叠——这是特意设计的交叉管理（例如 shift 1-6 与
                    // M5 5-9 同时存在时，5、6 号栏位受两者共同约束），所以这里不做重叠拦截。
                    const int targetCode =
                        isEdit ? mods[static_cast<std::size_t>(editIdx)].code : g_rangePicker.pendingCode;
                    if (isEdit) {
                        // Edit mode: update the existing modifier's range, keep its code.
                        auto& m = mods[static_cast<std::size_t>(editIdx)];
                        m.rangeStart = s;
                        m.rangeEnd = e;
                        dirty = true;
                        g_rangePicker.active = false;
                    } else {
                        // Add mode：每条记录独立成条（同键多段也不合并），填第一个空条目；
                        // 条目满了就提示，而不是静默失败。
                        bool placed = false;
                        for (auto& m : mods) {
                            if (m.code == -1) {
                                m.code = targetCode;
                                m.rangeStart = s;
                                m.rangeEnd = e;
                                dirty = true;
                                placed = true;
                                break;
                            }
                        }
                        if (!placed) {
                            const std::size_t maxModifiers = mods.size();
                            const std::string format = IntegratedMagic::Strings::Get(
                                "Conflict_ModifierSlotsFull", "No free modifier entry left (max {}).");
                            g_conflictMessage = std::vformat(format, std::make_format_args(maxModifiers));
                            g_conflictPopupOpen = true;
                        }
                        g_rangePicker.active = false;
                    }
                }
            }
            if (picked) ImGuiMCP::PopStyleColor();
            ImGuiMCP::PopID();
            if ((i + 1) % kPerRow != 0 && (i + 1) < n) ImGuiMCP::SameLine(0.f, 4.f);
        }

        ImGuiMCP::End();
    }

    void DrawConflictPopup() {
        if (!g_conflictPopupOpen) return;
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("Conflict_Title", "Notice").c_str(), &g_conflictPopupOpen,
                             ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }
        ImGuiMCP::TextUnformatted(g_conflictMessage.c_str());
        ImGuiMCP::Spacing();
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Btn_Ok", "OK").c_str())) g_conflictPopupOpen = false;
        ImGuiMCP::End();
    }

    // 二次确认窗口：覆盖/清除带管理范围的修饰键、把已绑普通键的键改成修饰键。
    void DrawConfirmPopup(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        if (g_pendingConfirm.kind == PendingConfirm::Kind::None) return;

        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        // 只在刚出现时居中；之后玩家可以按标题栏拖着走（之前用 Always 每帧强行复位，拖不动）。
        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f), ImGuiMCP::ImGuiCond_Appearing,
                                   ImGuiMCP::ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2(520.f, 0.f), ImGuiMCP::ImGuiCond_Appearing);
        bool open = true;
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("Confirm_Title", "Confirm").c_str(), &open,
                             ImGuiMCP::ImGuiWindowFlags_NoResize | ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }
        ImGuiMCP::Dummy(ImGuiMCP::ImVec2(0.f, 8.f));
        ImGuiMCP::TextWrapped("%s", g_pendingConfirm.message.c_str());
        ImGuiMCP::Spacing();
        const bool ok = ImGuiMCP::Button(IntegratedMagic::Strings::Get("Btn_Ok", "OK").c_str());
        ImGuiMCP::SameLine();
        const bool cancel = ImGuiMCP::Button(IntegratedMagic::Strings::Get("Btn_Cancel", "Cancel").c_str());
        ImGuiMCP::End();

        if (!ok && !cancel && open) return;  // 还在等玩家决定

        if (ok) {
            switch (g_pendingConfirm.kind) {
                case PendingConfirm::Kind::OverwriteModifier:
                    // 覆盖：旧键连同它的整段管理范围一起清掉，然后才写入新键。
                    UnmarkKeyModifier(cfg, g_pendingConfirm.wantKeyboard, g_pendingConfirm.oldCode);
                    if (g_pendingConfirm.field)
                        g_pendingConfirm.field->store(g_pendingConfirm.newCode, std::memory_order_relaxed);
                    dirty = true;
                    break;
                case PendingConfirm::Kind::ClearModifier:
                    UnmarkKeyModifier(cfg, g_pendingConfirm.wantKeyboard, g_pendingConfirm.oldCode);
                    if (g_pendingConfirm.field) g_pendingConfirm.field->store(-1, std::memory_order_relaxed);
                    dirty = true;
                    break;
                case PendingConfirm::Kind::MarkModifier:
                    // 修饰键独占优先级更高：解除该键在其它栏位上的普通键绑定，然后照常选范围。
                    ClearOtherBindings(cfg, g_pendingConfirm.wantKeyboard, g_pendingConfirm.oldCode,
                                       g_pendingConfirm.field, g_pendingConfirm.slot);
                    g_rangePicker.active = true;
                    g_rangePickerFocusRequested = true;
                    g_rangePicker.wantKeyboard = g_pendingConfirm.wantKeyboard;
                    g_rangePicker.pendingCode = g_pendingConfirm.oldCode;
                    g_rangePicker.firstPick = g_selectedSlot;
                    g_rangePicker.editIndex = -1;
                    dirty = true;
                    break;
                default:
                    break;
            }
        }
        g_pendingConfirm = {};
    }

    void DrawPresetMessagePopup() {
        if (!g_presetMessageOpen) return;
        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f),
                                   ImGuiMCP::ImGuiCond_FirstUseEver, ImGuiMCP::ImVec2(0.5f, 0.5f));
        // 固定尺寸 + 留白：文字（不同情况只有数字变化）始终完整可见，且不紧贴边缘。
        ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2(460.f, 170.f), ImGuiMCP::ImGuiCond_Always);
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("Preset_Title", "Presets").c_str(), &g_presetMessageOpen,
                             ImGuiMCP::ImGuiWindowFlags_NoResize | ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }
        ImGuiMCP::Dummy(ImGuiMCP::ImVec2(0.f, 12.f));
        ImGuiMCP::TextWrapped(g_presetMessage.c_str());
        ImGuiMCP::Spacing();
        ImGuiMCP::Dummy(ImGuiMCP::ImVec2(0.f, 6.f));
        ImGuiMCP::SetCursorPosX((460.f - 120.f) * 0.5f);
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Btn_Ok", "OK").c_str(), ImGuiMCP::ImVec2(120.f, 0.f)))
            g_presetMessageOpen = false;
        ImGuiMCP::End();
    }

    // 导出当前配置（布局 + 栏位法术 + 施法设置）到预设。若预设已存在则保留其自动切换配置。
    bool ExportCurrentToPreset(const std::string& name) {
        auto& cfg = IntegratedMagic::GetMagicConfig();
        auto& adapter = IntegratedMagic::Config::MagicConfigAdapter::Get();
        auto& presetDb = IntegratedMagic::PresetDB::Get();

        IntegratedMagic::PresetData old;
        const bool hasOld = presetDb.Load(name, old);

        IntegratedMagic::PresetData data;
        data.name = name;

        // 栏位结构：栏位数 + 快捷键 + 修饰键。
        data.slotCount = cfg.slotCount.load(std::memory_order_relaxed);

        // 排列方式（styles.ini 的 HUD 布局 + 网格列数）。
        {
            const auto& st = IntegratedMagic::StyleConfig::Get();
            data.hudLayout = static_cast<int>(st.hudLayout);
            data.gridColumns = st.gridColumns;
        }
        constexpr std::size_t kN = IntegratedMagic::Config::kMaxSlots;
        data.kb1.reserve(kN);
        data.kb2.reserve(kN);
        data.kb3.reserve(kN);
        data.gp1.reserve(kN);
        data.gp2.reserve(kN);
        data.gp3.reserve(kN);
        for (std::size_t i = 0; i < kN; ++i) {
            const auto& ic = cfg.slotInput[i];
            data.kb1.push_back(ic.KeyboardScanCode1.load(std::memory_order_relaxed));
            data.kb2.push_back(ic.KeyboardScanCode2.load(std::memory_order_relaxed));
            data.kb3.push_back(ic.KeyboardScanCode3.load(std::memory_order_relaxed));
            data.gp1.push_back(ic.GamepadButton1.load(std::memory_order_relaxed));
            data.gp2.push_back(ic.GamepadButton2.load(std::memory_order_relaxed));
            data.gp3.push_back(ic.GamepadButton3.load(std::memory_order_relaxed));
        }
        for (const auto& m : cfg.modifierKeyboard) {
            data.modifierKbCode.push_back(m.code);
            data.modifierKbStart.push_back(m.rangeStart);
            data.modifierKbEnd.push_back(m.rangeEnd);
        }

        // 栏位法术：运行时 FormID -> 稳定 key。
        std::vector<std::uint32_t> left, right, shout;
        adapter.ReadAllSlots(left, right, shout);
        auto toKeys = [](const std::vector<std::uint32_t>& ids) {
            std::vector<std::string> out;
            out.reserve(ids.size());
            for (const auto id : ids) out.push_back(IntegratedMagic::PresetDB::MakeStableKey(RE::TESForm::LookupByID(id)));
            return out;
        };
        data.left = toKeys(left);
        data.right = toKeys(right);
        data.shout = toKeys(shout);

        // 施法设置。
        data.spellSettings = IntegratedMagic::SpellSettingsDB::Get().GetAllEntries();

        // 视觉主题：把当前 styles.ini 完整打包进预设。
        data.styleIni = IntegratedMagic::PresetDB::CaptureStyleIni();

        // 自动切换：保留旧值或默认关闭。
        data.autoSwitchEnabled = hasOld ? old.autoSwitchEnabled : false;
        data.autoSwitchCondition = hasOld ? old.autoSwitchCondition : IntegratedMagic::StanceCondition::Fist;

        return presetDb.Save(data);
    }

    // 导出预设弹窗：先点"导出预设"按钮，再在此弹窗输入名字。
    void DrawPresetExportPopup() {
        if (!g_exportPopupOpen) return;
        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f),
                                   ImGuiMCP::ImGuiCond_FirstUseEver, ImGuiMCP::ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2(320.f, 0.f), ImGuiMCP::ImGuiCond_Always);
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("Preset_ExportTitle", "Export preset").c_str(),
                             &g_exportPopupOpen,
                             ImGuiMCP::ImGuiWindowFlags_NoResize | ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }

        // 点击"导出预设"时若窗口已存在（被菜单盖住），弹到最前。
        if (g_exportFocusRequested) {
            ImGuiMCP::SetWindowFocus();
            g_exportFocusRequested = false;
        }

        ImGuiMCP::SetNextItemWidth(-1.0f);
        ImGuiMCP::InputTextWithHint("##ExportName",
                                    IntegratedMagic::Strings::Get("Preset_NameHint", "预设名（英文）").c_str(),
                                    g_presetNameBuf, sizeof(g_presetNameBuf));
        ImGuiMCP::Spacing();
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Preset_ExportConfirm", "导出").c_str())) {
            const std::string name = g_presetNameBuf;
            if (name.empty()) {
                ShowPresetMessage(IntegratedMagic::Strings::Get("Preset_Err_EmptyName", "请输入预设名（英文）"));
            } else if (ExportCurrentToPreset(name)) {
                g_exportPopupOpen = false;
                ShowPresetMessage(IntegratedMagic::Strings::Get("Preset_ExportOk", "预设已导出"));
            } else {
                ShowPresetMessage(IntegratedMagic::Strings::Get("Preset_ExportFail", "预设导出失败"));
            }
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Preset_Cancel", "取消").c_str())) g_exportPopupOpen = false;
        ImGuiMCP::End();
    }

    // 预设预览弹窗：图形化显示该预设的栏位布局、形状、法术图标、上方法术名、下方快捷键（纯 ImGuiMCP 绘图，动态尺寸）。
    void DrawPresetPreviewPopup() {
        if (!g_previewOpen) return;
        namespace DL = ImGuiMCP::ImDrawListManager;

        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        const auto& st = IntegratedMagic::StyleConfig::Get();
        const float lineH = ImGuiMCP::GetTextLineHeight();

        // 先载入数据（窗口大小依赖内容）。
        IntegratedMagic::PresetData data;
        const bool loaded = IntegratedMagic::PresetDB::Get().Load(g_previewPresetName, data);

        // 布局：预设自带则用之，旧预设（无 layout 字段）回退当前 HUD 布局。
        const auto layout = (!loaded || !data.hasLayout)
                                ? st.hudLayout
                                : static_cast<IntegratedMagic::HudLayoutType>(std::clamp(data.hudLayout, 0, 4));
        const int gridCols = (!loaded || !data.hasLayout || data.gridColumns <= 0) ? st.gridColumns : data.gridColumns;
        const int n =
            loaded ? std::clamp(static_cast<int>(data.slotCount), 0, IntegratedMagic::SlotLayout::kMaxSlots) : 0;

        // 解析每个栏位的法术 + 按键 + 名字（提前到窗口尺寸计算之前）。
        struct SlotInfo {
            RE::SpellItem* r{nullptr};
            RE::SpellItem* l{nullptr};
            RE::TESForm* shoutForm{nullptr};
            std::string rName, lName, shoutName;
            bool rUninstalled{false}, lUninstalled{false}, shoutUninstalled{false};
            std::array<int, 3> kb{-1, -1, -1};
            std::string nameTop, nameBottom;  // 栏位上方的法术名（左右手不同时上下两行）
        };
        std::vector<SlotInfo> infos(static_cast<std::size_t>(std::max(n, 0)));

        auto resolveSpell = [](const std::string& key, RE::SpellItem*& outSpell, std::string& outName,
                               bool& outUninstalled) {
            outSpell = nullptr;
            outUninstalled = false;
            outName.clear();
            if (key.empty()) return;
            const auto id = IntegratedMagic::PresetDB::ResolveStableKey(key);
            if (id == 0u) {
                outUninstalled = true;
                return;
            }
            auto* form = RE::TESForm::LookupByID(id);
            outSpell = form ? form->As<RE::SpellItem>() : nullptr;
            if (form && form->GetName()) outName = form->GetName();
        };

        for (int i = 0; i < n; ++i) {
            auto& si = infos[static_cast<std::size_t>(i)];
            const std::size_t idx = static_cast<std::size_t>(i);
            if (idx < data.right.size()) resolveSpell(data.right[idx], si.r, si.rName, si.rUninstalled);
            if (idx < data.left.size()) resolveSpell(data.left[idx], si.l, si.lName, si.lUninstalled);
            if (idx < data.shout.size() && !data.shout[idx].empty()) {
                const auto id = IntegratedMagic::PresetDB::ResolveStableKey(data.shout[idx]);
                if (id == 0u) {
                    si.shoutUninstalled = true;
                } else {
                    si.shoutForm = RE::TESForm::LookupByID(id);
                    if (si.shoutForm && si.shoutForm->GetName()) si.shoutName = si.shoutForm->GetName();
                }
            }
            if (idx < data.kb1.size()) si.kb[0] = data.kb1[idx];
            if (idx < data.kb2.size()) si.kb[1] = data.kb2[idx];
            if (idx < data.kb3.size()) si.kb[2] = data.kb3[idx];
        }

        // 计算每个栏位的名字（空栏位不显示；mod 卸载显示"已卸载"；左右手不同法术上下两行）。
        const std::string kUninstalled = IntegratedMagic::Strings::Get("Preset_Uninstalled", "已卸载");
        for (int i = 0; i < n; ++i) {
            auto& si = infos[static_cast<std::size_t>(i)];
            const bool same = si.r && si.l && si.r->GetFormID() == si.l->GetFormID();
            if (si.shoutForm) {
                si.nameTop = si.shoutName;
            } else if (si.shoutUninstalled) {
                si.nameTop = kUninstalled;
            } else if (same) {
                si.nameTop = si.rName;
            } else if (si.r && si.l) {
                si.nameTop = si.lName.empty() ? (si.lUninstalled ? kUninstalled : "") : si.lName;
                si.nameBottom = si.rName.empty() ? (si.rUninstalled ? kUninstalled : "") : si.rName;
            } else if (si.r) {
                si.nameTop = si.rName.empty() ? (si.rUninstalled ? kUninstalled : "") : si.rName;
            } else if (si.l) {
                si.nameTop = si.lName.empty() ? (si.lUninstalled ? kUninstalled : "") : si.lName;
            } else if (si.rUninstalled || si.lUninstalled) {
                si.nameTop = kUninstalled;
            }
        }

        // 统一字号（不做自动缩放）。用 HUD 的字号参数 st.font.size（FontLoader 用它加载 HUD 字体），
        // 与 HUD DrawSpellLabel 的 font->FontSize 一致，避免预览因 MCM 字体不同而大小不一致。
        const float nameFontSize = st.font.size * st.spellNameFontScale;

        // 栏位使用与实际 HUD 完全一致的尺寸（slotRadius，不缩放），据此动态确定窗口尺寸。
        const float sx = st.slotSpacing + st.slotSpacingX;
        const float sy = st.slotSpacing + st.slotSpacingY;
        const auto half =
            IntegratedMagic::SlotLayout::BoundingHalf(layout, n, st.slotRadius, st.ringRadius, sx, sy, gridCols);

        const float titleBarH = 30.f;                 // ImGui 标题栏高度（此前漏算，导致底部被裁）
        const float headerH = lineH + 12.f;
        const float nameReserve = nameFontSize * 2.f + 16.f;  // 上方两行法术名（用 HUD 字号）
        const float hotkeyReserve = 44.f;              // 下方快捷键 + 边距
        const float contentW = half.x * 2.f + 64.f;
        const float contentH = titleBarH + headerH + nameReserve + half.y * 2.f + hotkeyReserve + 18.f;
        const float winW = std::clamp(contentW, 360.f, std::max(disp.x - 60.f, 360.f));
        const float winH = std::clamp(contentH, 280.f, std::max(disp.y - 60.f, 280.f));
        const ImGuiMCP::ImVec2 winSize(winW, winH);

        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f),
                                   ImGuiMCP::ImGuiCond_FirstUseEver, ImGuiMCP::ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(winSize, ImGuiMCP::ImGuiCond_Always);
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("Preset_PreviewTitle", "预设预览").c_str(), &g_previewOpen,
                             ImGuiMCP::ImGuiWindowFlags_NoResize | ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }

        // 点击"预览"时若窗口已存在（被菜单盖住），弹到最前。
        if (g_previewFocusRequested) {
            ImGuiMCP::SetWindowFocus();
            g_previewFocusRequested = false;
        }

        if (!loaded) {
            ImGuiMCP::TextUnformatted(IntegratedMagic::Strings::Get("Preset_LoadFail", "预设不存在").c_str());
            ImGuiMCP::End();
            return;
        }

        // 头部信息：栏位数量 + 布局名（布局名用 std::string 持有，避免悬垂指针）。
        std::string layoutName = IntegratedMagic::Strings::Get("HUD_Layout_Circular", "环形");
        switch (layout) {
            case IntegratedMagic::HudLayoutType::Horizontal:
                layoutName = IntegratedMagic::Strings::Get("HUD_Layout_Horizontal", "水平");
                break;
            case IntegratedMagic::HudLayoutType::Vertical:
                layoutName = IntegratedMagic::Strings::Get("HUD_Layout_Vertical", "垂直");
                break;
            case IntegratedMagic::HudLayoutType::Grid:
                layoutName = IntegratedMagic::Strings::Get("HUD_Layout_Grid", "网格");
                break;
            default:
                break;
        }
        ImGuiMCP::TextUnformatted(std::vformat(
            IntegratedMagic::Strings::Get("Preset_PreviewHeader", "栏位数量：{}   布局：{}"),
            std::make_format_args(data.slotCount, layoutName))
                                      .c_str());

        // 修饰键绑定（用于计算每个栏位被哪些修饰键 gating）。
        struct ModBinding {
            int code;
            int rangeStart;
            int rangeEnd;
        };
        std::vector<ModBinding> mods;
        for (std::size_t i = 0; i < data.modifierKbCode.size(); ++i) {
            ModBinding m;
            m.code = data.modifierKbCode[i];
            m.rangeStart = i < data.modifierKbStart.size() ? data.modifierKbStart[i] : -1;
            m.rangeEnd = i < data.modifierKbEnd.size() ? data.modifierKbEnd[i] : -1;
            mods.push_back(m);
        }
        const auto inRange = [](int slot, const ModBinding& m) {
            return m.rangeStart < 0 || (slot >= m.rangeStart && slot <= m.rangeEnd);
        };
        const auto isModifierCode = [&](int c) {
            return std::any_of(mods.begin(), mods.end(),
                               [&](const ModBinding& m) { return m.code >= 0 && m.code == c; });
        };

        // 图形画布（占满窗口剩余空间）。
        ImGuiMCP::ImVec2 canvasPos{};
        ImGuiMCP::GetCursorScreenPos(&canvasPos);
        const ImGuiMCP::ImVec2 winPos = ImGuiMCP::GetWindowPos();
        const float canvasH = std::max(80.f, winPos.y + winSize.y - canvasPos.y - 18.f);
        const ImGuiMCP::ImVec2 canvasSize(winSize.x - 32.f, canvasH);
        ImGuiMCP::InvisibleButton("##previewcanvas", canvasSize);
        ImGuiMCP::ImDrawList* dl = ImGuiMCP::GetWindowDrawList();

        IntegratedMagic::LayoutVec2 relPos[IntegratedMagic::SlotLayout::kMaxSlots]{};
        IntegratedMagic::SlotLayout::Compute(layout, n, st.slotRadius, st.ringRadius, sx, sy, gridCols, relPos);

        // 栏位使用实际 HUD 尺寸（slotRadius，不缩放），与施法栏完全一致。
        const ImGuiMCP::ImVec2 center{canvasPos.x + canvasSize.x * 0.5f, canvasPos.y + nameReserve + half.y};
        const float r = st.slotRadius;

        // 形状填充（复刻 HUD 的 FillSlotShape：自定义顶点多边形 / 方形 / 切角 / 圆形）。
        auto fillShape = [&](const ImGuiMCP::ImVec2& c, float rr, ImGuiMCP::ImU32 col) {
            const auto& shape = st.slotShape;
            if (shape.useCustomShape && shape.vertices.size() >= 3) {
                if (IntegratedMagic::PolyFill::IsConvex(shape.vertices)) {
                    DL::PathClear(dl);
                    for (const auto& v : shape.vertices)
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x + v.x * rr, c.y + v.y * rr));
                    DL::PathFillConvex(dl, col);
                } else {
                    for (const auto& t : IntegratedMagic::PolyFill::Triangulate(shape.vertices, c.x, c.y, rr))
                        DL::AddTriangleFilled(dl, ImGuiMCP::ImVec2(t.ax, t.ay), ImGuiMCP::ImVec2(t.bx, t.by),
                                              ImGuiMCP::ImVec2(t.cx, t.cy), col);
                }
            } else {
                switch (st.slotCornerStyle) {
                    case IntegratedMagic::CornerStyle::Square:
                        DL::AddRectFilled(dl, ImGuiMCP::ImVec2(c.x - rr, c.y - rr),
                                          ImGuiMCP::ImVec2(c.x + rr, c.y + rr), col, 0.f, 0);
                        break;
                    case IntegratedMagic::CornerStyle::Notched:
                    case IntegratedMagic::CornerStyle::Chamfered: {
                        const float cc = std::clamp(st.slotCornerSize, 0.f, rr * 0.8f);
                        DL::PathClear(dl);
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x - rr + cc, c.y - rr));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x + rr - cc, c.y - rr));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x + rr, c.y - rr + cc));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x + rr, c.y + rr - cc));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x + rr - cc, c.y + rr));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x - rr + cc, c.y + rr));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x - rr, c.y + rr - cc));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x - rr, c.y - rr + cc));
                        DL::PathFillConvex(dl, col);
                        break;
                    }
                    case IntegratedMagic::CornerStyle::Round:
                    default:
                        DL::AddCircleFilled(dl, c, rr, col, 48);
                        break;
                }
            }
        };

        // 形状描边。
        auto strokeShape = [&](const ImGuiMCP::ImVec2& c, float rr, ImGuiMCP::ImU32 col, float thickness) {
            const auto& shape = st.slotShape;
            if (shape.useCustomShape && shape.vertices.size() >= 3) {
                DL::PathClear(dl);
                for (const auto& v : shape.vertices)
                    DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x + v.x * rr, c.y + v.y * rr));
                DL::PathStroke(dl, col, ImGuiMCP::ImDrawFlags_Closed, thickness);
            } else {
                switch (st.slotCornerStyle) {
                    case IntegratedMagic::CornerStyle::Square:
                        DL::AddRect(dl, ImGuiMCP::ImVec2(c.x - rr, c.y - rr), ImGuiMCP::ImVec2(c.x + rr, c.y + rr),
                                    col, 0.f, 0, thickness);
                        break;
                    case IntegratedMagic::CornerStyle::Notched:
                    case IntegratedMagic::CornerStyle::Chamfered: {
                        const float cc = std::clamp(st.slotCornerSize, 0.f, rr * 0.8f);
                        DL::PathClear(dl);
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x - rr + cc, c.y - rr));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x + rr - cc, c.y - rr));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x + rr, c.y - rr + cc));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x + rr, c.y + rr - cc));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x + rr - cc, c.y + rr));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x - rr + cc, c.y + rr));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x - rr, c.y + rr - cc));
                        DL::PathLineTo(dl, ImGuiMCP::ImVec2(c.x - rr, c.y - rr + cc));
                        DL::PathStroke(dl, col, ImGuiMCP::ImDrawFlags_Closed, thickness);
                        break;
                    }
                    case IntegratedMagic::CornerStyle::Round:
                    default:
                        DL::AddCircle(dl, c, rr, col, 48, thickness);
                        break;
                }
            }
        };

        auto drawImage = [&](const IntegratedMagic::TextureManager::Image& img, const ImGuiMCP::ImVec2& c,
                             float half) {
            if (!img.valid()) return;
            half *= img.displayScale;  // 应用显示缩放补偿（内置派系 SVG 缩小，图集 DDS 不变）
            DL::AddImage(dl, reinterpret_cast<ImGuiMCP::ImTextureID>(img.texture),
                         ImGuiMCP::ImVec2(c.x - half, c.y - half), ImGuiMCP::ImVec2(c.x + half, c.y + half),
                         ImGuiMCP::ImVec2(img.u0, img.v0), ImGuiMCP::ImVec2(img.u1, img.v1),
                         IM_COL32(255, 255, 255, 255));
        };
        auto drawLocked = [&](const ImGuiMCP::ImVec2& c, float rr) {
            // 锁头（"需要解锁"）：轻微压暗底 + 锁体 + 锁梁 + 锁孔，叠加在法术书图标上。
            DL::AddCircleFilled(dl, c, rr, IM_COL32(0, 0, 0, 70), 24);

            const ImGuiMCP::ImU32 body = IM_COL32(56, 40, 18, 245);
            const ImGuiMCP::ImU32 gold = IM_COL32(232, 196, 120, 255);
            const ImGuiMCP::ImU32 keyhole = IM_COL32(22, 16, 8, 255);

            // 锁体（圆角矩形，占下半部）。
            DL::AddRectFilled(dl, ImGuiMCP::ImVec2(c.x - rr * 0.55f, c.y - rr * 0.02f),
                              ImGuiMCP::ImVec2(c.x + rr * 0.55f, c.y + rr * 0.62f), body, rr * 0.16f, 0);
            DL::AddRect(dl, ImGuiMCP::ImVec2(c.x - rr * 0.55f, c.y - rr * 0.02f),
                        ImGuiMCP::ImVec2(c.x + rr * 0.55f, c.y + rr * 0.62f), gold, rr * 0.16f, 0, rr * 0.08f);

            // 锁梁（上半圆环）。
            DL::PathClear(dl);
            DL::PathArcTo(dl, ImGuiMCP::ImVec2(c.x, c.y - rr * 0.02f), rr * 0.40f, 3.14159265f, 6.2831853f, 24);
            DL::PathStroke(dl, gold, 0, rr * 0.16f);

            // 锁孔（小圆 + 竖线）。
            DL::AddCircleFilled(dl, ImGuiMCP::ImVec2(c.x, c.y + rr * 0.28f), rr * 0.09f, keyhole, 12);
            DL::AddLine(dl, ImGuiMCP::ImVec2(c.x, c.y + rr * 0.28f), ImGuiMCP::ImVec2(c.x, c.y + rr * 0.45f), keyhole,
                        rr * 0.05f);
        };

        // 法术名：统一字号 + 居中（不做自动缩放）。
        auto drawName = [&](const std::string& text, float cx, float cy) {
            if (text.empty()) return;
            ImGuiMCP::ImFont* font = ImGuiMCP::GetFont();
            const float defSize = std::max(ImGuiMCP::GetFontSize(), 1.f);
            ImGuiMCP::ImVec2 ts{};
            ImGuiMCP::CalcTextSize(&ts, text.c_str(), nullptr, false, -1.f);
            const float drawW = ts.x * (nameFontSize / defSize);
            DL::AddText(dl, font, nameFontSize, ImGuiMCP::ImVec2(cx - drawW * 0.5f, cy), IM_COL32(235, 235, 235, 255),
                        text.c_str(), nullptr, 0.f);
        };

        // 玩家已知法术/龙吼（SpellHotbar2 方法，能正确识别建档默认法术如火舌术）。
        const auto knownFormIDs = IntegratedMagic::CollectKnownFormIDs();
        const auto isKnown = [&](RE::FormID id) { return id == 0 || knownFormIDs.contains(id); };

        for (int i = 0; i < n; ++i) {
            const ImGuiMCP::ImVec2 pos{center.x + relPos[i].x, center.y + relPos[i].y};
            const auto& si = infos[static_cast<std::size_t>(i)];

            // 背景形状 + 描边。
            fillShape(pos, r, st.slotBgInactive);

            // 图标大小参照 HUD 参数（iconSizeFactor）。
            const float iconFactor = st.iconSizeFactor;
            const bool sameSpell = si.r && si.l && si.r->GetFormID() == si.l->GetFormID();
            if (si.shoutForm) {
                drawImage(IntegratedMagic::TextureManager::GetIconForForm(si.shoutForm->GetFormID()), pos,
                          r * iconFactor * 0.6f);
                if (!isKnown(si.shoutForm->GetFormID())) drawLocked(pos, r * iconFactor * 0.6f);
            } else if (sameSpell || ((si.r != nullptr) != (si.l != nullptr))) {
                // 同法术或单手：合并为一个图标居中。已学用普通图标，未学用默认法术书 + 锁。
                RE::SpellItem* one = si.r ? si.r : si.l;
                const bool known = isKnown(one->GetFormID());
                const auto& img = known ? IntegratedMagic::TextureManager::GetSpellIcon(one)
                                        : IntegratedMagic::TextureManager::GetIcon(
                                              IntegratedMagic::SpellIconType::spell_default);
                drawImage(img, pos, r * iconFactor * 0.6f);
                if (!known) drawLocked(pos, r * iconFactor * 0.6f);
            } else if (si.r && si.l) {
                // 不同法术：左右并排。
                const float off = r * 0.30f;
                const ImGuiMCP::ImVec2 rp{pos.x + off, pos.y};
                const ImGuiMCP::ImVec2 lp{pos.x - off, pos.y};
                const bool rKnown = isKnown(si.r->GetFormID());
                const bool lKnown = isKnown(si.l->GetFormID());
                drawImage(rKnown ? IntegratedMagic::TextureManager::GetSpellIcon(si.r)
                                 : IntegratedMagic::TextureManager::GetIcon(
                                       IntegratedMagic::SpellIconType::spell_default),
                          rp, r * 0.5f);
                drawImage(lKnown ? IntegratedMagic::TextureManager::GetSpellIcon(si.l)
                                 : IntegratedMagic::TextureManager::GetIcon(
                                       IntegratedMagic::SpellIconType::spell_default),
                          lp, r * 0.5f);
                if (!rKnown) drawLocked(rp, r * 0.5f);
                if (!lKnown) drawLocked(lp, r * 0.5f);
            } else {
                const float d = r * 0.32f;
                DL::AddLine(dl, ImGuiMCP::ImVec2(pos.x - d, pos.y - d), ImGuiMCP::ImVec2(pos.x + d, pos.y + d),
                            st.emptySlotColor, 1.5f);
                DL::AddLine(dl, ImGuiMCP::ImVec2(pos.x + d, pos.y - d), ImGuiMCP::ImVec2(pos.x - d, pos.y + d),
                            st.emptySlotColor, 1.5f);
            }

            strokeShape(pos, r, st.slotRingInactive, st.slotRingWidth);

            // 法术名称（栏位上方，统一字号）。与 HUD DrawSpellLabel 的 Top 定位一致：文本底边对齐栏位上沿
            // （padding = spellNamePadding），用 HUD 字号 nameFontSize 而非 MCM 的 lineH，避免名字悬空。
            const float namePad = st.spellNamePadding;
            if (!si.nameTop.empty() && !si.nameBottom.empty()) {
                drawName(si.nameTop, pos.x, pos.y - r - namePad - nameFontSize * 2.f);
                drawName(si.nameBottom, pos.x, pos.y - r - namePad - nameFontSize);
            } else if (!si.nameTop.empty()) {
                drawName(si.nameTop, pos.x, pos.y - r - namePad - nameFontSize);
            }

            // 快捷键：复刻 HUD DrawSlotButtonLabel 的定位（buttonLabelCorner/margin/iconSize/spacing/offset），
            // 让预览里的快捷键像正常施法栏一样"嵌在栏边框"（如 Bottom + 负 margin 则压在下边框上）。
            std::vector<int> gating;
            for (const auto& m : mods)
                if (m.code >= 0 && inRange(i, m)) gating.push_back(m.code);
            std::vector<int> keys;
            for (const int c : si.kb)
                if (c >= 0 && !isModifierCode(c)) keys.push_back(c);

            const int totalCount = static_cast<int>(gating.size()) + static_cast<int>(keys.size());
            if (totalCount > 0) {
                const float iconSize = st.buttonLabelIconSize;
                const float spacing = st.buttonLabelIconSpacing;
                const float margin = st.buttonLabelMargin;
                // 所有键帽（含 M4/M5）等宽，整行按图标个数居中。
                const float totalW = static_cast<float>(totalCount) * iconSize +
                                     (totalCount > 1 ? static_cast<float>(totalCount - 1) * spacing : 0.f);

                // 与 HUD 一致：朝向/远离 HUD 中心的方向（用于 TowardCenter / AwayFromCenter）。
                const float ddx = center.x - pos.x, ddy = center.y - pos.y;
                const float dlen = std::sqrt(ddx * ddx + ddy * ddy);
                const ImGuiMCP::ImVec2 toCenter = (dlen > 0.5f) ? ImGuiMCP::ImVec2(ddx / dlen, ddy / dlen)
                                                                : ImGuiMCP::ImVec2(0.f, -1.f);
                ImGuiMCP::ImVec2 labelDir = ImGuiMCP::ImVec2(0.f, 1.f);
                switch (st.buttonLabelCorner) {
                    case IntegratedMagic::ButtonLabelCorner::Top: labelDir = ImGuiMCP::ImVec2(0.f, -1.f); break;
                    case IntegratedMagic::ButtonLabelCorner::Bottom: labelDir = ImGuiMCP::ImVec2(0.f, 1.f); break;
                    case IntegratedMagic::ButtonLabelCorner::Left: labelDir = ImGuiMCP::ImVec2(-1.f, 0.f); break;
                    case IntegratedMagic::ButtonLabelCorner::Right: labelDir = ImGuiMCP::ImVec2(1.f, 0.f); break;
                    case IntegratedMagic::ButtonLabelCorner::TowardCenter: labelDir = toCenter; break;
                    case IntegratedMagic::ButtonLabelCorner::AwayFromCenter:
                        labelDir = ImGuiMCP::ImVec2(-toCenter.x, -toCenter.y);
                        break;
                    default: break;
                }

                float startX = 0.f, startY = 0.f;
                switch (st.buttonLabelCorner) {
                    case IntegratedMagic::ButtonLabelCorner::Top:
                        startX = pos.x - totalW * 0.5f;
                        startY = pos.y - r - margin - iconSize;
                        break;
                    case IntegratedMagic::ButtonLabelCorner::Bottom:
                        startX = pos.x - totalW * 0.5f;
                        startY = pos.y + r + margin;
                        break;
                    case IntegratedMagic::ButtonLabelCorner::Left:
                        startX = pos.x - r - margin - totalW;
                        startY = pos.y - iconSize * 0.5f;
                        break;
                    case IntegratedMagic::ButtonLabelCorner::Right:
                        startX = pos.x + r + margin;
                        startY = pos.y - iconSize * 0.5f;
                        break;
                    case IntegratedMagic::ButtonLabelCorner::TowardCenter:
                    case IntegratedMagic::ButtonLabelCorner::AwayFromCenter:
                    default: {
                        const float dist = r + margin + iconSize * 0.5f;
                        startX = pos.x + labelDir.x * dist - totalW * 0.5f;
                        startY = pos.y + labelDir.y * dist - iconSize * 0.5f;
                        break;
                    }
                }
                startX += st.buttonLabelOffsetX;
                startY += st.buttonLabelOffsetY;

                float x = startX;
                // 一个键帽一项（鼠标侧键 M4/M5 也是单张整键帽），宽度与 HUD 完全一致。
                const auto drawKeyIcon = [&](int c, ImGuiMCP::ImU32 tint) {
                    const auto& img = IntegratedMagic::TextureManager::GetKeyboardIcon(c);
                    const float itemX = x;
                    x += iconSize + spacing;
                    if (!img.valid()) {
                        // 素材缺失时的兜底：侧键用文字（M4/M5）占位，不至于整块消失。
                        const char* name = IntegratedMagic::KeyBadge::CompactName(c);
                        if (!name) return;
                        ImGuiMCP::ImFont* font = ImGuiMCP::GetFont();
                        const float fontSize = iconSize * 0.62f;
                        ImGuiMCP::ImVec2 ts{};
                        ImGuiMCP::CalcTextSize(&ts, name, nullptr, false, -1.f);
                        const float w = ts.x * (fontSize / std::max(ImGuiMCP::GetFontSize(), 1.f));
                        DL::AddText(dl, font, fontSize,
                                    ImGuiMCP::ImVec2(itemX + (iconSize - w) * 0.5f,
                                                     startY + (iconSize - fontSize) * 0.5f),
                                    tint, name, nullptr, 0.f);
                        return;
                    }
                    DL::AddImage(dl, reinterpret_cast<ImGuiMCP::ImTextureID>(img.texture),
                                 ImGuiMCP::ImVec2(itemX, startY), ImGuiMCP::ImVec2(itemX + iconSize, startY + iconSize),
                                 ImGuiMCP::ImVec2(img.u0, img.v0), ImGuiMCP::ImVec2(img.u1, img.v1), tint);
                };
                for (const int c : gating) drawKeyIcon(c, IM_COL32(255, 180, 0, 255));
                for (const int c : keys) drawKeyIcon(c, IM_COL32(255, 255, 255, 255));
            }
        }

        ImGuiMCP::End();
    }

    void DrawPresetsTab(bool& dirty) {
        auto& presetDb = IntegratedMagic::PresetDB::Get();
        const auto& stanceNames = BuildStanceComboNames();

        ImGuiMCP::TextWrapped(IntegratedMagic::Strings::Get(
            "Preset_Desc", "预设是完整快照：栏位布局、排列方式、栏位法术、施法设置、视觉主题和图标绑定。导入会完整覆盖当前配置。").c_str());
        ImGuiMCP::Spacing();

        // 导出预设：点按钮弹出输入名字的弹窗。
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Preset_ExportNew", "导出预设").c_str())) {
            g_presetNameBuf[0] = '\0';
            g_exportPopupOpen = true;
            g_exportFocusRequested = true;  // 若弹窗已存在（被盖住），点击时弹到最前
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip("%s", IntegratedMagic::Strings::Get(
                                           "Preset_ExportTip", "把当前布局、排列方式、栏位法术、施法设置、视觉主题和图标绑定导出为一个新预设")
                                           .c_str());
        }

        ImGuiMCP::Spacing();
        ImGuiMCP::Separator();

        const auto presets = presetDb.ListPresets();
        if (presets.empty()) {
            ImGuiMCP::TextUnformatted(IntegratedMagic::Strings::Get("Preset_None", "暂无预设").c_str());
        }

        // 计算最长预设名宽度作为名字列固定宽，避免名字长短不一导致按钮缩进不一致。
        float nameColW = 120.f;
        for (const auto& name : presets) {
            ImGuiMCP::ImVec2 ts{};
            ImGuiMCP::CalcTextSize(&ts, name.c_str(), nullptr, false, -1.f);
            nameColW = std::max(nameColW, ts.x + 20.f);
        }

        for (const auto& name : presets) {
            IntegratedMagic::PresetData data;
            if (!presetDb.Load(name, data)) continue;

            ImGuiMCP::PushID(name.c_str());

            // 名字固定列宽，按钮统一从 nameColW 处开始，避免因名字长度不同而错位。
            ImGuiMCP::ImVec2 rowStart{};
            ImGuiMCP::GetCursorScreenPos(&rowStart);
            ImGuiMCP::TextUnformatted(name.c_str());
            ImGuiMCP::SetCursorScreenPos(ImGuiMCP::ImVec2(rowStart.x + nameColW, rowStart.y));

            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Preset_Import", "导入").c_str())) {
                int skipped = 0;
                if (IntegratedMagic::PresetDB::ImportToCurrent(name, skipped, true)) {
                    dirty = true;
                    if (skipped > 0) {
                        ShowPresetMessage(std::vformat(
                            IntegratedMagic::Strings::Get("Preset_ImportSkipped", "已导入，跳过 {} 个未安装 mod 的法术"),
                            std::make_format_args(skipped)));
                    } else {
                        ShowPresetMessage(IntegratedMagic::Strings::Get("Preset_ImportOk", "预设已导入"));
                    }
                } else {
                    ShowPresetMessage(IntegratedMagic::Strings::Get("Preset_ImportFail", "预设导入失败"));
                }
            }
            if (ImGuiMCP::IsItemHovered()) {
                ImGuiMCP::SetTooltip("%s", IntegratedMagic::Strings::Get(
                                               "Preset_ImportTip", "导入此预设：完整覆盖当前的布局、排列方式、栏位法术、施法设置、视觉主题和图标绑定")
                                               .c_str());
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Preset_Overwrite", "导出").c_str())) {
                if (ExportCurrentToPreset(name)) {
                    ShowPresetMessage(IntegratedMagic::Strings::Get("Preset_OverwriteOk", "预设已覆盖"));
                } else {
                    ShowPresetMessage(IntegratedMagic::Strings::Get("Preset_ExportFail", "预设覆盖失败"));
                }
            }
            if (ImGuiMCP::IsItemHovered()) {
                ImGuiMCP::SetTooltip("%s", IntegratedMagic::Strings::Get(
                                               "Preset_OverwriteTip", "把当前配置导出并覆盖此预设（同名预设会被覆盖）")
                                               .c_str());
            }
            ImGuiMCP::SameLine();

            // 预览（放导出旁边）。
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Preset_Preview", "预览").c_str())) {
                g_previewPresetName = name;
                g_previewOpen = true;
                g_previewFocusRequested = true;  // 若窗口已存在（被盖住），点击时弹到最前
            }
            if (ImGuiMCP::IsItemHovered()) {
                ImGuiMCP::SetTooltip("%s",
                                     IntegratedMagic::Strings::Get("Preset_PreviewTip", "预览此预设的栏位布局、栏位法术和按键")
                                         .c_str());
            }
            ImGuiMCP::SameLine();

            // 自动切换勾选。
            bool asw = data.autoSwitchEnabled;
            if (ImGuiMCP::Checkbox(IntegratedMagic::Strings::Get("Preset_AutoSwitch", "自动切换").c_str(), &asw)) {
                data.autoSwitchEnabled = asw;
                presetDb.Save(data);
            }
            if (ImGuiMCP::IsItemHovered()) {
                ImGuiMCP::SetTooltip("%s",
                                     IntegratedMagic::Strings::Get("Preset_AutoSwitchTip",
                                                                  "自动切换只应用布局、排列方式、栏位法术和施法设置（不切换视觉主题和图标）")
                                         .c_str());
            }

            // 切换条件下拉框。
            ImGuiMCP::SameLine();
            int cond = static_cast<int>(data.autoSwitchCondition);
            ImGuiMCP::SetNextItemWidth(150.f);
            if (ImGuiMCP::Combo(IntegratedMagic::Strings::Get("Preset_Condition", "切换条件").c_str(), &cond,
                                stanceNames.c_str())) {
                data.autoSwitchCondition = static_cast<IntegratedMagic::StanceCondition>(cond);
                presetDb.Save(data);
            }
            ImGuiMCP::SameLine();

            // 删除（放末尾）。
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Preset_Delete", "删除").c_str())) {
                presetDb.Delete(name);
            }
            if (ImGuiMCP::IsItemHovered()) {
                ImGuiMCP::SetTooltip("%s", IntegratedMagic::Strings::Get("Preset_DeleteTip", "删除此预设").c_str());
            }

            ImGuiMCP::PopID();
            ImGuiMCP::Spacing();
        }
    }

}

void __stdcall IntegratedMagic::MENU::DrawSettings() {
    auto& cfg = IntegratedMagic::GetMagicConfig();
    bool dirty = false;

    {
        constexpr float kButtonWidth = 160.0f;
        ImGuiMCP::ImVec2 region{};
        ImGuiMCP::GetContentRegionAvail(&region);
        const float rightEdge = ImGuiMCP::GetCursorPosX() + region.x;
        ImGuiMCP::SetCursorPosX(rightEdge - kButtonWidth);
        ImGuiMCP::BeginDisabled(!g_pending);
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Item_Apply", "Apply changes").c_str(),
                             ImGuiMCP::ImVec2{kButtonWidth, 0.0f})) {
            cfg.Save();
            IntegratedMagic::StyleConfig::Get().Save();
            Config::MagicConfigAdapter::Get().FlushSpellSettingsIfDirty();
            IntegratedMagic::Config::NotifyConfigSaved();
            g_pending = false;
        }
        ImGuiMCP::EndDisabled();
    }
    ImGuiMCP::Spacing();

    if (ImGuiMCP::BeginTabBar("IMAGIC_TABS")) {
        if (ImGuiMCP::BeginTabItem(IntegratedMagic::Strings::Get("Tab_General", "General").c_str())) {
            DrawGeneralTab(cfg, dirty);
            ImGuiMCP::EndTabItem();
        }
        if (ImGuiMCP::BeginTabItem(IntegratedMagic::Strings::Get("Tab_Controls", "Controls").c_str())) {
            DrawControlsTab(cfg, dirty);
            ImGuiMCP::EndTabItem();
        }
        if (ImGuiMCP::BeginTabItem(IntegratedMagic::Strings::Get("Tab_HUD", "HUD").c_str())) {
            DrawHudTab(dirty);
            ImGuiMCP::EndTabItem();
        }
        if (ImGuiMCP::BeginTabItem(IntegratedMagic::Strings::Get("Tab_Patches", "Patches").c_str())) {
            DrawPatchesTab(cfg, dirty);
            ImGuiMCP::EndTabItem();
        }
        if (ImGuiMCP::BeginTabItem(IntegratedMagic::Strings::Get("Tab_IconEditor", "Spell Icons").c_str())) {
            DrawIconEditorTab(dirty);
            ImGuiMCP::EndTabItem();
        }
        if (ImGuiMCP::BeginTabItem(IntegratedMagic::Strings::Get("Tab_Presets", "Presets").c_str())) {
            DrawPresetsTab(dirty);
            ImGuiMCP::EndTabItem();
        }
        ImGuiMCP::EndTabBar();
    }

    DrawModifierRangePicker(cfg, dirty);
    DrawConflictPopup();
    DrawConfirmPopup(cfg, dirty);
    DrawPresetMessagePopup();
    DrawPresetExportPopup();
    DrawPresetPreviewPopup();
    DrawMagnifyPopup();

    if (dirty) {
        g_pending = true;
    }
}

void IntegratedMagic::MENU::Register() {
    if (!SKSEMenuFramework::IsInstalled()) {
        return;
    }
    SKSEMenuFramework::SetSection(IntegratedMagic::Strings::Get("SectionName", "Integrated Magic"));
    SKSEMenuFramework::AddSectionItem(IntegratedMagic::Strings::Get("SectionItem_Settings", "Settings"), DrawSettings);
}