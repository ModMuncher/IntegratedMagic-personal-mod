#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "PCH.h"
#include "Shared/SpellSettings.h"
#include "Shared/StanceType.h"

namespace IntegratedMagic {

    // 单个预设的数据（导出/导入的完整内容）。
    struct PresetData {
        std::string name;

        // 栏位结构（布局）：栏位数量 + 快捷键 + 修饰键。
        std::uint32_t slotCount{0};

        // 排列方式（styles.ini 的 HUD 布局）。仅带布局相关字段，不带视觉主题。
        // hudLayout 对应 HudLayoutType：0 环形 / 1 水平 / 2 垂直 / 3 网格 / 4 跟随。
        int hudLayout{0};
        int gridColumns{2};
        bool hasLayout{false};  // 旧预设（无 layout 字段）为 false，导入/预览时回退当前布局。

        // 视觉主题：styles.ini 的完整内容（ini 文本）。空串 = 未打包（旧预设）。
        std::string styleIni;
        std::vector<int> kb1, kb2, kb3;        // 每槽位键盘快捷键（scancode，-1 未绑）
        std::vector<int> gp1, gp2, gp3;        // 每槽位手柄按钮
        std::vector<int> modifierKbCode;       // 修饰键 code（-1 空）
        std::vector<int> modifierKbStart;      // 修饰键范围
        std::vector<int> modifierKbEnd;

        // 栏位法术（稳定 key：plugin|localFormID）。
        std::vector<std::string> left, right, shout;

        // 施法设置（稳定 key -> mode/autoAttack）。
        std::vector<std::pair<std::string, SpellSettings>> spellSettings;

        // 自动切换。
        bool autoSwitchEnabled{false};
        StanceCondition autoSwitchCondition{StanceCondition::Fist};
    };

    // 预设文件的读写管理。文件存 overwrite 的 SKSE\Plugins\Presets\<name>.json。
    class PresetDB {
    public:
        static PresetDB& Get();

        [[nodiscard]] std::vector<std::string> ListPresets() const;
        [[nodiscard]] bool Load(const std::string& name, PresetData& out) const;
        bool Save(const PresetData& data) const;
        bool Delete(const std::string& name) const;

        static std::filesystem::path PresetsDir();
        static std::filesystem::path PresetPath(const std::string& name);

        // 稳定 key 转换（导入/导出复用；栏位法术 FormID <-> plugin|localFormID）。
        static std::string MakeStableKey(const RE::TESForm* form);
        static std::string MakeStableKey(std::string_view pluginName, std::uint32_t localFormID);
        [[nodiscard]] static std::uint32_t ResolveStableKey(std::string_view key);  // 运行时 FormID，失败返回 0
        [[nodiscard]] static bool IsStableKeyResolvable(std::string_view key);

        // 把预设的栏位法术应用到当前配置并立即落盘。返回跳过（未安装 mod）的数量。
        static int ApplySlotsToCurrent(const PresetData& data);

        // 完整导入预设到当前配置。返回 false 表示预设不存在/读取失败。skippedCount 为跳过的未安装 mod 法术数量。
        // applyAppearance=true 时额外应用视觉主题（styles.ini）与图标绑定；false（自动切换）只应用玩法 + 排列。
        static bool ImportToCurrent(const std::string& name, int& skippedCount, bool applyAppearance);

        // 把当前 styles.ini 内容打包为字符串（供预设导出）。
        static std::string CaptureStyleIni();
        // 把打包的 styles.ini 内容写回并重载（供预设导入）。
        static void ApplyStyleIni(const std::string& iniText);

    private:
        static std::string NormalizePluginName(std::string s);
        static std::string GetPluginName(const RE::TESForm* form);
        static std::uint32_t GetLocalFormID(const RE::TESForm* form);
    };
}
