#include "Persistence/PresetDB.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <format>
#include <fstream>

#include <nlohmann/json.hpp>

#include "Config/Config.h"
#include "Config/ConfigAdapter.h"
#include "Config/Notifications.h"
#include "Config/StyleConfig.h"
#include "Persistence/SaveSpellBridge.h"
#include "Persistence/SpellSettingsDB.h"
#include "Shared/ConfigPath.h"

namespace IntegratedMagic {

    namespace {
        constexpr std::size_t kMaxPresetNameLen = 64;

        // 只允许字母/数字/下划线/连字符，防路径穿越。
        std::string SanitizeName(std::string_view in) {
            std::string out;
            out.reserve(std::min<std::size_t>(in.size(), kMaxPresetNameLen));
            for (const char c : in) {
                if (out.size() >= kMaxPresetNameLen) break;
                if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') out += c;
            }
            return out;
        }

        std::uint32_t HexToU32(std::string_view text) {
            if (text.empty()) return 0u;
            std::uint32_t value = 0u;
            const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
            if (ec != std::errc{} || ptr != text.data() + text.size()) return 0u;
            return value;
        }

        std::string U32ToHex8(std::uint32_t value) { return std::format("{:08X}", value); }

        const char* ModeToStr(ActivationMode m) {
            using enum ActivationMode;
            switch (m) {
                case Press:
                    return "Press";
                case Automatic:
                    return "Automatic";
                case Hold:
                default:
                    return "Hold";
            }
        }

        ActivationMode ModeFromStr(const std::string& s) {
            using enum ActivationMode;
            if (_stricmp(s.c_str(), "Press") == 0) return Press;
            if (_stricmp(s.c_str(), "Automatic") == 0) return Automatic;
            return Hold;
        }
    }  // namespace

    std::string PresetDB::NormalizePluginName(std::string s) {
        for (auto& c : s) c = static_cast<char>(::tolower(static_cast<unsigned char>(c)));
        return s;
    }

    std::string PresetDB::GetPluginName(const RE::TESForm* form) {
        if (!form) return {};
        const auto* file = form->GetFile(0);
        return file ? file->fileName : std::string{};
    }

    std::uint32_t PresetDB::GetLocalFormID(const RE::TESForm* form) {
        if (!form) return 0u;
        const auto fullID = form->GetFormID();
        const auto* file = form->GetFile(0);
        if (!file) return fullID;
        if (file->IsLight()) return fullID & 0x00000FFFu;
        return fullID & 0x00FFFFFFu;
    }

    std::string PresetDB::MakeStableKey(std::string_view pluginName, std::uint32_t localFormID) {
        if (pluginName.empty() || localFormID == 0u) return {};
        std::string plugin{pluginName};
        plugin = NormalizePluginName(std::move(plugin));
        return std::format("{}|{:08X}", plugin, localFormID);
    }

    std::string PresetDB::MakeStableKey(const RE::TESForm* form) {
        if (!form) return {};
        return MakeStableKey(GetPluginName(form), GetLocalFormID(form));
    }

    std::uint32_t PresetDB::ResolveStableKey(std::string_view key) {
        if (key.empty()) return 0u;
        const auto sep = key.find('|');
        if (sep == std::string_view::npos) return HexToU32(key);  // legacy 纯 hex

        const auto plugin = key.substr(0, sep);
        const auto localHex = key.substr(sep + 1);
        const auto localFormID = HexToU32(localHex);
        if (localFormID == 0u) return 0u;

        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh) return 0u;

        if (const auto* form = dh->LookupForm(localFormID, std::string{plugin})) {
            return form->GetFormID();
        }
        return 0u;
    }

    bool PresetDB::IsStableKeyResolvable(std::string_view key) { return ResolveStableKey(key) != 0u; }

    std::filesystem::path PresetDB::PresetsDir() { return GetThisDllDir() / "Integrated Magics Presets"; }

    std::filesystem::path PresetDB::PresetPath(const std::string& name) {
        const auto safe = SanitizeName(name);
        return PresetsDir() / (safe + ".json");
    }

    PresetDB& PresetDB::Get() {
        static PresetDB inst;
        return inst;
    }

    std::vector<std::string> PresetDB::ListPresets() const {
        std::vector<std::string> out;
        const auto dir = PresetsDir();
        std::error_code ec;
        if (!std::filesystem::exists(dir, ec)) return out;

        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file()) continue;
            auto stem = entry.path().stem().string();
            if (!stem.empty()) out.push_back(std::move(stem));
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    bool PresetDB::Load(const std::string& name, PresetData& out) const {
        const auto path = PresetPath(name);
        std::ifstream f(path);
        if (!f.good()) return false;

        try {
            nlohmann::json j = nlohmann::json::parse(f);

            out = PresetData{};
            out.name = j.value("name", name);
            out.slotCount = j.value("slotCount", 0u);

            if (auto ly = j.find("layout"); ly != j.end() && ly->is_object()) {
                out.hasLayout = true;
                out.hudLayout = (*ly).value("type", 0);
                out.gridColumns = (*ly).value("gridColumns", 2);
            }

            if (auto hk = j.find("hotkeys"); hk != j.end() && hk->is_object()) {
                auto readInts = [](const nlohmann::json& v) {
                    std::vector<int> r;
                    if (v.is_array()) for (const auto& x : v) r.push_back(x.is_number_integer() ? x.get<int>() : -1);
                    return r;
                };
                out.kb1 = readInts((*hk).value("kb1", nlohmann::json::array()));
                out.kb2 = readInts((*hk).value("kb2", nlohmann::json::array()));
                out.kb3 = readInts((*hk).value("kb3", nlohmann::json::array()));
                out.gp1 = readInts((*hk).value("gp1", nlohmann::json::array()));
                out.gp2 = readInts((*hk).value("gp2", nlohmann::json::array()));
                out.gp3 = readInts((*hk).value("gp3", nlohmann::json::array()));
            }

            if (auto md = j.find("modifiers"); md != j.end() && md->is_object()) {
                auto readInts = [](const nlohmann::json& v) {
                    std::vector<int> r;
                    if (v.is_array()) for (const auto& x : v) r.push_back(x.is_number_integer() ? x.get<int>() : -1);
                    return r;
                };
                out.modifierKbCode = readInts((*md).value("code", nlohmann::json::array()));
                out.modifierKbStart = readInts((*md).value("start", nlohmann::json::array()));
                out.modifierKbEnd = readInts((*md).value("end", nlohmann::json::array()));
            }

            if (auto sl = j.find("slots"); sl != j.end() && sl->is_object()) {
                auto readStrs = [](const nlohmann::json& v) {
                    std::vector<std::string> r;
                    if (v.is_array()) for (const auto& x : v) r.push_back(x.is_string() ? x.get<std::string>() : "");
                    return r;
                };
                out.left = readStrs((*sl).value("left", nlohmann::json::array()));
                out.right = readStrs((*sl).value("right", nlohmann::json::array()));
                out.shout = readStrs((*sl).value("shout", nlohmann::json::array()));
            }

            if (auto ss = j.find("spellSettings"); ss != j.end() && ss->is_object()) {
                for (auto it = ss->begin(); it != ss->end(); ++it) {
                    SpellSettings s{};
                    s.mode = ModeFromStr(it.value().value("mode", "Hold"));
                    s.autoAttack = it.value().value("autoAttack", true);
                    s.icon = it.value().value("icon", std::string{});
                    out.spellSettings.emplace_back(it.key(), s);
                }
            }

            if (auto st = j.find("style"); st != j.end() && st->is_string()) {
                out.styleIni = st->get<std::string>();
            }

            if (auto asw = j.find("autoSwitch"); asw != j.end() && asw->is_object()) {
                out.autoSwitchEnabled = (*asw).value("enabled", false);
                const auto cond = (*asw).value("condition", 0);
                out.autoSwitchCondition = static_cast<StanceCondition>(cond);
            }
        } catch (const std::exception& e) {
            spdlog::error("[IMAGIC][PRESET] Load failed: {}", e.what());
            return false;
        }
        return true;
    }

    bool PresetDB::Save(const PresetData& data) const {
        const auto safe = SanitizeName(data.name);
        if (safe.empty()) return false;

        const auto path = PresetPath(safe);
        try {
            std::filesystem::create_directories(path.parent_path());

            nlohmann::json hk = nlohmann::json::object();
            hk["kb1"] = data.kb1;
            hk["kb2"] = data.kb2;
            hk["kb3"] = data.kb3;
            hk["gp1"] = data.gp1;
            hk["gp2"] = data.gp2;
            hk["gp3"] = data.gp3;

            nlohmann::json md = nlohmann::json::object();
            md["code"] = data.modifierKbCode;
            md["start"] = data.modifierKbStart;
            md["end"] = data.modifierKbEnd;

            nlohmann::json sl = nlohmann::json::object();
            sl["left"] = data.left;
            sl["right"] = data.right;
            sl["shout"] = data.shout;

            nlohmann::json ss = nlohmann::json::object();
            for (const auto& [key, s] : data.spellSettings) {
                ss[key] = {{"mode", ModeToStr(s.mode)}, {"autoAttack", s.autoAttack}, {"icon", s.icon}};
            }

            nlohmann::json asw = nlohmann::json::object();
            asw["enabled"] = data.autoSwitchEnabled;
            asw["condition"] = static_cast<int>(data.autoSwitchCondition);

            nlohmann::json ly = nlohmann::json::object();
            ly["type"] = data.hudLayout;
            ly["gridColumns"] = data.gridColumns;

            nlohmann::json j;
            j["version"] = 1;
            j["name"] = safe;
            j["slotCount"] = data.slotCount;
            j["layout"] = std::move(ly);
            j["hotkeys"] = std::move(hk);
            j["modifiers"] = std::move(md);
            j["slots"] = std::move(sl);
            j["spellSettings"] = std::move(ss);
            j["autoSwitch"] = std::move(asw);
            if (!data.styleIni.empty()) j["style"] = data.styleIni;

            std::ofstream o(path);
            o << j.dump(2);
        } catch (const std::exception& e) {
            spdlog::error("[IMAGIC][PRESET] Save failed: {}", e.what());
            return false;
        }
        return true;
    }

    bool PresetDB::Delete(const std::string& name) const {
        const auto path = PresetPath(name);
        std::error_code ec;
        return std::filesystem::remove(path, ec);
    }

    int PresetDB::ApplySlotsToCurrent(const PresetData& data) {
        int skipped = 0;
        auto resolve = [&](const std::vector<std::string>& keys, std::vector<std::uint32_t>& out) {
            out.clear();
            out.reserve(keys.size());
            for (const auto& k : keys) {
                if (k.empty()) {
                    out.push_back(0u);
                    continue;
                }
                const auto id = ResolveStableKey(k);
                if (id == 0u) {
                    ++skipped;
                    out.push_back(0u);
                } else {
                    out.push_back(id);
                }
            }
        };

        SaveSpellSlots slots;
        resolve(data.left, slots.left);
        resolve(data.right, slots.right);
        resolve(data.shout, slots.shout);

        // 对齐到当前栏位数（多退少补）：自动切换不改变 slotCount，避免与布局冲突。
        const auto targetLen = static_cast<std::size_t>(GetMagicConfig().SlotCount());
        slots.left.resize(targetLen, 0u);
        slots.right.resize(targetLen, 0u);
        slots.shout.resize(targetLen, 0u);

        ApplyAndPersistSlots(slots);
        return skipped;
    }

    std::string PresetDB::CaptureStyleIni() {
        auto& st = StyleConfig::Get();
        st.Save();  // 确保 styles.ini 反映当前内存状态。
        std::ifstream f(StyleConfig::IniPath(), std::ios::binary);
        if (!f.good()) return {};
        return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }

    void PresetDB::ApplyStyleIni(const std::string& iniText) {
        if (iniText.empty()) return;
        {
            std::ofstream f(StyleConfig::IniPath(), std::ios::binary | std::ios::trunc);
            if (!f.good()) return;
            f.write(iniText.data(), static_cast<std::streamsize>(iniText.size()));
        }
        StyleConfig::Get().Load();
    }

    bool PresetDB::ImportToCurrent(const std::string& name, int& skippedCount, bool applyAppearance) {
        PresetData data;
        if (!Get().Load(name, data)) return false;

        auto& cfg = GetMagicConfig();
        auto& adapter = Config::MagicConfigAdapter::Get();

        // 栏位结构（布局）：栏位数 + 快捷键 + 修饰键。
        if (data.slotCount > 0 && data.slotCount <= Config::kMaxSlots) {
            cfg.slotCount.store(data.slotCount, std::memory_order_relaxed);
        }
        constexpr std::size_t kN = Config::kMaxSlots;
        auto setInt = [](const std::vector<int>& v, std::size_t i, std::atomic<int>& field) {
            if (i < v.size()) field.store(v[i], std::memory_order_relaxed);
        };
        for (std::size_t i = 0; i < kN; ++i) {
            auto& ic = cfg.slotInput[i];
            setInt(data.kb1, i, ic.KeyboardScanCode1);
            setInt(data.kb2, i, ic.KeyboardScanCode2);
            setInt(data.kb3, i, ic.KeyboardScanCode3);
            setInt(data.gp1, i, ic.GamepadButton1);
            setInt(data.gp2, i, ic.GamepadButton2);
            setInt(data.gp3, i, ic.GamepadButton3);
        }
        for (std::size_t i = 0; i < Config::kMaxModifiers; ++i) {
            auto& m = cfg.modifierKeyboard[i];
            if (i < data.modifierKbCode.size()) m.code = data.modifierKbCode[i];
            if (i < data.modifierKbStart.size()) m.rangeStart = data.modifierKbStart[i];
            if (i < data.modifierKbEnd.size()) m.rangeEnd = data.modifierKbEnd[i];
        }

        // 栏位法术（稳定 key -> 运行时 FormID，未安装 mod 跳过）。
        skippedCount = ApplySlotsToCurrent(data);

        // 施法设置：仅应用 mode / autoAttack，图标绑定（全局一次性）始终保留玩家现有值。
        auto& ssdb = SpellSettingsDB::Get();
        for (const auto& [key, s] : data.spellSettings) {
            ssdb.SetByStableKey(key, s);
        }

        // 外观：完整导入应用打包的 styles.ini（含排列方式 + 视觉主题）；自动切换只应用排列方式。
        if (applyAppearance && !data.styleIni.empty()) {
            ApplyStyleIni(data.styleIni);
        } else if (data.hasLayout) {
            auto& st = StyleConfig::Get();
            if (data.hudLayout >= static_cast<int>(HudLayoutType::Circular) &&
                data.hudLayout <= static_cast<int>(HudLayoutType::Follow)) {
                st.hudLayout = static_cast<HudLayoutType>(data.hudLayout);
            }
            if (data.gridColumns > 0) st.gridColumns = data.gridColumns;
            st.Save();
        }

        cfg.Save();
        adapter.FlushSpellSettingsIfDirty();
        Config::NotifyConfigSaved();
        return true;
    }
}
