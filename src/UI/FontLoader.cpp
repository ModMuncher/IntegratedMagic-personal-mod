#include "UI/FontLoader.h"

#include <imgui.h>
#include <imgui_impl_dx11.h>

#include <filesystem>
#include <string>

#include "Config/StyleConfig.h"
#include "PCH.h"

namespace FontLoader {

    void LoadFontsFromConfig() {
        auto& io = ImGui::GetIO();
        const auto& fc = IntegratedMagic::StyleConfig::Get().font;

        // Full CJK range needs a large glyph atlas; give ImGui a wide texture so it packs
        // ~21000 ideographs without hitting the default auto-growth ceiling.
        io.Fonts->TexDesiredWidth = 4096;

        std::string fontPath = fc.path;
        if (fontPath.empty() || !std::filesystem::exists(fontPath)) {
            // Fallback: probe the bundled fonts folder for a usable CJK font so HUD text
            // (spell names etc.) never degrades to '?' when styles.ini is missing/misconfigured.
            static const std::filesystem::path kFontDir =
                R"(.\Data\SKSE\Plugins\IntegratedMagics\resources\fonts)";
            static const char* kCandidates[] = {
                "AlibabaPuHuiTi-Regular.otf",
                "SourceHanSerifSC-Regular.otf",
                "FuturaStd-Book.otf",
            };
            for (const auto* cand : kCandidates) {
                const auto p = kFontDir / cand;
                if (std::filesystem::exists(p)) {
                    fontPath = p.string();
                    MAGIC_DEBUG_LOG("[HUD] FontLoader: configured font missing, falling back to '{}'", fontPath);
                    break;
                }
            }
        }

        if (fontPath.empty() || !std::filesystem::exists(fontPath)) {
            io.Fonts->AddFontDefault();
            MAGIC_DEBUG_LOG("[HUD] FontLoader::LoadFontsFromConfig: font not found, using default");
            return;
        }

        int added = 0;
        auto addFont = [&](const char* path, float size, const ImFontConfig* cfg, const ImWchar* ranges,
                           const char* tag) {
            auto* font = io.Fonts->AddFontFromFileTTF(path, size, cfg, ranges);
            if (!font) {
                spdlog::error("[HUD] FontLoader: AddFontFromFileTTF FAILED for '{}' ({})", path, tag);
            } else {
                ++added;
                MAGIC_DEBUG_LOG("[HUD] FontLoader: added font '{}' ({})", path, tag);
            }
        };

        addFont(fontPath.c_str(), fc.size, nullptr, GetGlyphRangesDefault(), "default");

        ImFontConfig mergeCfg;
        mergeCfg.MergeMode = true;

        // Simplified Chinese is ALWAYS merged regardless of config: the HUD must never
        // degrade to '?' for localized spell names. (MO2 overwrite can shadow styles.ini
        // with RangeChineseSimplified=false, which previously broke CJK rendering.)
        addFont(fontPath.c_str(), fc.size, &mergeCfg, GetGlyphRangesChineseSimplified(), "chinese-simplified");

        if (fc.rangePolish) addFont(fontPath.c_str(), fc.size, &mergeCfg, GetGlyphRangesPolish(), "polish");
        if (fc.rangeCyrillic) addFont(fontPath.c_str(), fc.size, &mergeCfg, GetGlyphRangesCyrillic(), "cyrillic");
        if (fc.rangeJapanese) addFont(fontPath.c_str(), fc.size, &mergeCfg, GetGlyphRangesJapanese(), "japanese");
        if (fc.rangeKorean) addFont(fontPath.c_str(), fc.size, &mergeCfg, GetGlyphRangesKorean(), "korean");
        if (fc.rangeGreek) addFont(fontPath.c_str(), fc.size, &mergeCfg, GetGlyphRangesGreek(), "greek");

        // Critical: LoadFontsFromConfig runs AFTER ImGui_ImplDX11_Init already built the
        // (empty) font atlas. Without an explicit rebuild + device-object refresh the newly
        // added fonts are never rasterized and all text renders as '?'. This is the fix.
        const bool built = io.Fonts->Build();
        ImGui_ImplDX11_InvalidateDeviceObjects();
        ImGui_ImplDX11_CreateDeviceObjects();

        spdlog::info("[HUD] FontLoader::LoadFontsFromConfig: path='{}' size={} added={} fonts, atlas_build={}, "
                     "total_fonts={}",
                     fontPath, fc.size, added, built ? "ok" : "FAILED", io.Fonts->Fonts.Size);
    }

}
