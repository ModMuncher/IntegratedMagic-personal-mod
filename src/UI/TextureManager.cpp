#include "UI/TextureManager.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "Config/ConfigAdapter.h"
#include "PCH.h"
#include "UI/KeyBadge.h"
#include "UI/Strings.h"

#define NANOSVG_IMPLEMENTATION
#define NANOSVG_ALL_COLOR_KEYWORDS
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"
namespace IntegratedMagic {
    // 内置派系图标（SVG 矢量）的显示缩放补偿：视觉偏大，缩小到与拓展图集（DDS 位图）一致。
    // 0.95 = 缩小 5%，按需微调。
    constexpr float kSvgDisplayScale = 0.95f;

    std::string TextureManager::NormalizePluginName(std::string s) {
        for (auto& c : s) {
            if (c == '/') {
                c = '\\';
            }

            c = static_cast<char>(::tolower(static_cast<unsigned char>(c)));
        }

        return s;
    }

    std::string TextureManager::GetPluginName(const RE::TESForm* form) {
        if (!form) {
            return {};
        }

        const auto* file = form->GetFile(0);
        if (!file) {
            return {};
        }

        return file->fileName;
    }

    std::uint32_t TextureManager::GetLocalFormID(const RE::TESForm* form) {
        if (!form) {
            return 0u;
        }

        const auto runtimeID = form->GetFormID();
        const auto* file = form->GetFile(0);

        if (!file) {
            return runtimeID;
        }

        if (file->IsLight()) {
            return runtimeID & 0x00000FFFu;
        }

        return runtimeID & 0x00FFFFFFu;
    }

    std::string TextureManager::MakeStableFormKey(std::string_view pluginName, std::uint32_t localFormID) {
        if (pluginName.empty() || localFormID == 0u) {
            return {};
        }

        std::string plugin{pluginName};
        plugin = NormalizePluginName(std::move(plugin));

        return std::format("{}|{:08X}", plugin, localFormID);
    }

    std::string TextureManager::MakeStableFormKey(const RE::TESForm* form) {
        if (!form) {
            return {};
        }

        const auto plugin = GetPluginName(form);
        const auto localID = GetLocalFormID(form);

        return MakeStableFormKey(plugin, localID);
    }

    void TextureManager::Init() {
        if (!std::filesystem::exists(icon_dir_)) {
            spdlog::warn("[TextureManager] Icon directory not found: {}", icon_dir_);
        } else {
            for (const auto& entry : std::filesystem::directory_iterator(icon_dir_)) {
                const auto& path = entry.path();
                if (path.extension() != ".svg") continue;

                const std::string filename = path.filename().string();
                auto it = filename_map_.find(filename);
                if (it == filename_map_.end()) continue;

                const auto idx = std::to_underlying(it->second);
                Image img;
                if (LoadSVG(path.string().c_str(), img)) {
                    img.displayScale = kSvgDisplayScale;
                    icons_[idx] = img;
                } else {
                    spdlog::error("[TextureManager] Failed to load: {}", filename);
                }
            }
        }

        LoadUniqueSpellIcons();
        ui_icons_.clear();
        if (std::filesystem::exists(ui_icon_dir_)) {
            for (const auto& entry : std::filesystem::directory_iterator(ui_icon_dir_)) {
                const auto& path = entry.path();
                if (path.extension() != ".svg") continue;

                const std::string filename = path.filename().string();
                auto it = ui_filename_map_.find(filename);
                if (it == ui_filename_map_.end()) continue;

                Image img;
                if (LoadSVG(path.string().c_str(), img, 256)) {
                    const auto idx = std::to_underlying(it->second);
                    ui_icons_[idx] = img;

                    MAGIC_DEBUG_LOG("[TextureManager] Loaded UI texture: {}", filename);
                } else {
                    spdlog::error("[TextureManager] Failed to load UI texture: {}", filename);
                }
            }
        }

        xbox_icons_.clear();
        ps_icons_.clear();
        keyboard_icons_.clear();

        ReloadAtlasIcons();
    }

    void TextureManager::LoadUniqueSpellIcons() {
        stable_form_icons_.clear();
        legacy_formid_icons_.clear();

        if (!std::filesystem::exists(spell_icon_dir_)) {
            return;
        }

        auto isHex8 = [](std::string_view s) {
            if (s.size() != 8) {
                return false;
            }

            for (const auto c : s) {
                if (!std::isxdigit(static_cast<unsigned char>(c))) {
                    return false;
                }
            }

            return true;
        };

        for (const auto& entry : std::filesystem::recursive_directory_iterator(spell_icon_dir_)) {
            if (!entry.is_regular_file()) {
                continue;
            }

            const auto& path = entry.path();

            if (path.extension() != ".svg") {
                continue;
            }

            const std::string stem = path.stem().string();

            if (isHex8(stem)) {
                const auto parent = path.parent_path();

                if (parent != std::filesystem::path(spell_icon_dir_)) {
                    const std::string pluginName = parent.filename().string();
                    const auto localID = static_cast<std::uint32_t>(std::stoul(stem, nullptr, 16));
                    const auto key = MakeStableFormKey(pluginName, localID);

                    if (!key.empty()) {
                        Image img;

                        if (LoadSVG(path.string().c_str(), img)) {
                            img.displayScale = kSvgDisplayScale;
                            stable_form_icons_[key] = img;

                            MAGIC_DEBUG_LOG("[TextureManager] Loaded stable spell icon: {} -> {}", path.string(), key);
                        } else {
                            spdlog::error("[TextureManager] Failed to load stable spell icon: {}", path.string());
                        }

                        continue;
                    }
                }

                try {
                    const auto formID = static_cast<RE::FormID>(std::stoul(stem, nullptr, 16));

                    Image img;

                    if (LoadSVG(path.string().c_str(), img)) {
                        img.displayScale = kSvgDisplayScale;
                        legacy_formid_icons_[formID] = img;

                        MAGIC_DEBUG_LOG("[TextureManager] Loaded legacy runtime spell icon: {} -> FormID {:#010x}",
                                        path.string(), formID);
                    } else {
                        spdlog::error("[TextureManager] Failed to load legacy spell icon: {}", path.string());
                    }
                } catch (...) {
                    spdlog::warn("[TextureManager] Invalid legacy spell icon filename: {}", path.string());
                }

                continue;
            }

            const auto sep = stem.rfind("__");
            if (sep != std::string::npos) {
                const auto plugin = stem.substr(0, sep);
                const auto localHex = stem.substr(sep + 2);

                if (isHex8(localHex)) {
                    const auto localID = static_cast<std::uint32_t>(std::stoul(localHex, nullptr, 16));
                    const auto key = MakeStableFormKey(plugin, localID);

                    if (!key.empty()) {
                        Image img;

                        if (LoadSVG(path.string().c_str(), img)) {
                            img.displayScale = kSvgDisplayScale;
                            stable_form_icons_[key] = img;

                            MAGIC_DEBUG_LOG("[TextureManager] Loaded flat stable spell icon: {} -> {}", path.string(),
                                            key);
                        } else {
                            spdlog::error("[TextureManager] Failed to load flat stable spell icon: {}", path.string());
                        }
                    }
                }

                continue;
            }

            MAGIC_DEBUG_LOG("[TextureManager] Ignored unique spell icon with unsupported name: {}", path.string());
        }

        MAGIC_DEBUG_LOG("[TextureManager] Loaded {} stable per-spell icon(s), {} legacy per-spell icon(s).",
                        stable_form_icons_.size(), legacy_formid_icons_.size());
    }

    const TextureManager::Image& TextureManager::GetSpellIcon(const RE::SpellItem* spell) {
        if (spell) {
            // 1. user-assigned custom icon (SpellSettingsDB, set via MCM icon editor)
            if (const auto settings = IntegratedMagic::Config::MagicConfigAdapter::Get().GetSpellSettings(spell->GetFormID());
                settings && !settings->icon.empty()) {
                if (const Image* custom = GetCustomIcon(settings->icon); custom) {
                    return *custom;
                }
            }

            // 2. per-spell SVG file overrides
            const auto stableKey = MakeStableFormKey(spell);

            if (!stableKey.empty()) {
                if (auto it = stable_form_icons_.find(stableKey); it != stable_form_icons_.end()) {
                    return it->second;
                }
            }

            if (auto it = legacy_formid_icons_.find(spell->GetFormID()); it != legacy_formid_icons_.end()) {
                return it->second;
            }
        }

        return GetIcon(ClassifySpell(spell));
    }

    const TextureManager::Image& TextureManager::GetSchoolIcon(const RE::SpellItem* spell) {
        return GetIcon(ClassifySpell(spell));
    }

    const TextureManager::Image& TextureManager::GetIconForForm(RE::FormID formID) {
        if (!formID) {
            return GetIcon(SpellIconType::spell_default);
        }

        auto* form = RE::TESForm::LookupByID(formID);
        if (!form) {
            return GetIcon(SpellIconType::spell_default);
        }

        // 1. user-assigned custom icon
        if (const auto settings = IntegratedMagic::Config::MagicConfigAdapter::Get().GetSpellSettings(formID);
            settings && !settings->icon.empty()) {
            if (const Image* custom = GetCustomIcon(settings->icon); custom) {
                return *custom;
            }
        }

        // 2. per-spell SVG file overrides
        const auto stableKey = MakeStableFormKey(form);

        if (!stableKey.empty()) {
            if (auto it = stable_form_icons_.find(stableKey); it != stable_form_icons_.end()) {
                return it->second;
            }
        }

        if (auto it = legacy_formid_icons_.find(formID); it != legacy_formid_icons_.end()) {
            return it->second;
        }

        if (form->As<RE::TESShout>()) {
            return GetIcon(SpellIconType::shout);
        }

        if (auto const* spell = form->As<RE::SpellItem>()) {
            return GetSpellIcon(spell);
        }

        return GetIcon(SpellIconType::spell_default);
    }

    const TextureManager::Image& TextureManager::GetIcon(SpellIconType type) {
        const auto idx = std::to_underlying(type);
        if (auto it = icons_.find(idx); it != icons_.end() && it->second.valid()) return it->second;
        const auto defIdx = std::to_underlying(SpellIconType::spell_default);
        if (auto defIt = icons_.find(defIdx); defIt != icons_.end() && defIt->second.valid()) return defIt->second;
        static const Image kEmpty{};
        return kEmpty;
    }

    const TextureManager::Image& TextureManager::GetUiTexture(UiTextureType type) {
        const auto idx = std::to_underlying(type);
        if (auto it = ui_icons_.find(idx); it != ui_icons_.end() && it->second.valid()) return it->second;
        static const Image kEmpty{};
        return kEmpty;
    }

    const TextureManager::Image& TextureManager::GetGamepadButtonIcon(int buttonIndex, ButtonIconType type) {
        static const Image kEmpty{};
        if (buttonIndex < 0 || buttonIndex >= kGamepadButtonCount) return kEmpty;
        return LoadGamepadIconOnDemand(buttonIndex, type);
    }

    const TextureManager::Image& TextureManager::GetKeyboardIcon(int scancode) {
        return LoadKeyboardIconOnDemand(scancode);
    }

    const TextureManager::Image& TextureManager::LoadGamepadIconOnDemand(int buttonIndex, ButtonIconType type) {
        static const Image kEmpty{};
        auto& iconMap = (type == ButtonIconType::PlayStation) ? ps_icons_ : xbox_icons_;
        auto& nameMap = (type == ButtonIconType::PlayStation) ? ps_filename_map_ : xbox_filename_map_;
        auto& dir = (type == ButtonIconType::PlayStation) ? ps_icon_dir_ : xbox_icon_dir_;

        const int targetSize = std::clamp(static_cast<int>(StyleConfig::Get().modifierWidgetRadius * 4.f), 16, 1024);

        if (auto it = iconMap.find(buttonIndex); it != iconMap.end()) {
            if (it->second.loadedSize == targetSize) return it->second.valid() ? it->second : kEmpty;
        }

        for (auto const& [filename, idx] : nameMap) {
            if (idx != buttonIndex) continue;
            const std::string fullPath = dir + "\\" + filename;
            Image img;
            if (LoadSVG(fullPath.c_str(), img, targetSize)) {
                img.loadedSize = targetSize;

                if (auto it = iconMap.find(buttonIndex); it != iconMap.end())
                    if (it->second.texture) it->second.texture->Release();

                MAGIC_DEBUG_LOG("[TextureManager] Lazy loaded button icon: {} ({}px)", filename, targetSize);

                iconMap[buttonIndex] = img;
                return iconMap[buttonIndex];
            }

            if (auto it = iconMap.find(buttonIndex); it != iconMap.end() && it->second.valid()) return it->second;
            Image sentinel{};
            sentinel.loadedSize = targetSize;
            iconMap[buttonIndex] = sentinel;
            return kEmpty;
        }

        Image sentinel{};
        sentinel.loadedSize = targetSize;
        iconMap[buttonIndex] = sentinel;
        return kEmpty;
    }

    const TextureManager::Image& TextureManager::LoadKeyboardIconOnDemand(int scancode) {
        static const Image kEmpty{};

        const int targetSize = std::clamp(static_cast<int>(StyleConfig::Get().modifierWidgetRadius * 4.f), 16, 1024);

        if (auto it = keyboard_icons_.find(scancode); it != keyboard_icons_.end()) {
            if (it->second.loadedSize == targetSize) return it->second.valid() ? it->second : kEmpty;
        }

        auto tryLoad = [&](const std::string& filename) -> bool {
            const std::string fullPath = kb_icon_dir_ + "\\" + filename;
            Image img;
            if (LoadSVG(fullPath.c_str(), img, targetSize)) {
                img.loadedSize = targetSize;

                if (auto it = keyboard_icons_.find(scancode); it != keyboard_icons_.end())
                    if (it->second.texture) it->second.texture->Release();

                MAGIC_DEBUG_LOG("[TextureManager] Lazy loaded keyboard icon: {} ({}px)", filename, targetSize);

                keyboard_icons_[scancode] = img;
                return true;
            }
            return false;
        };

        // 鼠标侧键 1/2（M4/M5）各有自己的整键帽素材（M4_Key_Dark.svg / M5_Key_Dark.svg，
        // 见 include/UI/KeyBadge.h）。必须在通用查表之前处理，否则 260 会落到 "{:02x}.svg"
        // 的兜底路径去找一个不存在的 104.svg，最终返回空图标、栏位上一片空白。
        if (const char* sideIcon = KeyBadge::IconFile(scancode)) {
            if (tryLoad(sideIcon)) return keyboard_icons_[scancode];
            // 素材缺失：记一个占位，避免每帧重复读盘；绘制层会用文字兜底。
            Image sentinel{};
            sentinel.loadedSize = targetSize;
            keyboard_icons_[scancode] = sentinel;
            return kEmpty;
        }

        for (auto const& [filename, idx] : kb_named_map_) {
            if (idx != scancode) continue;
            if (tryLoad(filename)) return keyboard_icons_[scancode];

            if (auto it = keyboard_icons_.find(scancode); it != keyboard_icons_.end() && it->second.valid())
                return it->second;
            Image sentinel{};
            sentinel.loadedSize = targetSize;
            keyboard_icons_[scancode] = sentinel;
            return kEmpty;
        }

        const std::string hexName = std::format("{:02x}.svg", static_cast<unsigned>(scancode));
        if (tryLoad(hexName)) return keyboard_icons_[scancode];

        Image sentinel{};
        sentinel.loadedSize = targetSize;
        keyboard_icons_[scancode] = sentinel;
        return kEmpty;
    }

    SpellIconType TextureManager::ClassifySpell(const RE::SpellItem* spell) {
        using enum IntegratedMagic::SpellIconType;
        if (!spell) return spell_default;

        using SpellType = RE::MagicSystem::SpellType;
        if (spell->GetSpellType() == SpellType::kLesserPower || spell->GetSpellType() == SpellType::kPower)
            return power;
        if (spell->GetSpellType() == SpellType::kVoicePower) return shout;

        const auto* fx = spell->GetCostliestEffectItem();
        if (!fx || !fx->baseEffect) return spell_default;

        auto school = fx->baseEffect->GetMagickSkill();
        if (school == RE::ActorValue::kNone) school = fx->baseEffect->data.primaryAV;

        switch (school) {
            using enum RE::ActorValue;

            case kAlteration:
                return alteration;
            case kConjuration:
                return conjuration;
            case kIllusion:
                return illusion;
            case kRestoration:
                return restoration;

            case kDestruction: {
                const auto resist = fx->baseEffect->data.resistVariable;
                if (resist == RE::ActorValue::kResistFire) return destruction_fire;
                if (resist == RE::ActorValue::kResistShock) return destruction_shock;
                if (resist == RE::ActorValue::kResistFrost) return destruction_frost;
                return destruction;
            }

            default:
                return spell_default;
        }
    }

    bool TextureManager::LoadSVG(const char* path, Image& out, int targetSize) {
        auto* device = RE::BSGraphics::Renderer::GetDevice();
        if (!device) {
            spdlog::error("[TextureManager] BSGraphics::Renderer::GetDevice() retornou null.");
            return false;
        }

        auto* svg = nsvgParseFromFile(path, "px", 96.0f);
        if (!svg) return false;

        auto* rast = nsvgCreateRasterizer();
        const float svgW = svg->width;
        const float svgH = svg->height;

        if (svgW <= 0.f || svgH <= 0.f) {
            nsvgDelete(svg);
            nsvgDeleteRasterizer(rast);
            return false;
        }

        float scale = 1.f;
        int w, h;
        if (targetSize > 0) {
            scale = static_cast<float>(targetSize) / std::max(svgW, svgH);
            w = targetSize;
            h = targetSize;
        } else {
            w = static_cast<int>(svgW);
            h = static_cast<int>(svgH);
        }

        auto* data = static_cast<unsigned char*>(malloc(w * h * 4));

        const float tx = (w - svgW * scale) * 0.5f;
        const float ty = (h - svgH * scale) * 0.5f;
        nsvgRasterize(rast, svg, tx, ty, scale, data, w, h, w * 4);
        nsvgDelete(svg);
        nsvgDeleteRasterizer(rast);

        auto* d3dDevice = reinterpret_cast<ID3D11Device*>(device);

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(w);
        desc.Height = static_cast<UINT>(h);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA sub{};
        sub.pSysMem = data;
        sub.SysMemPitch = static_cast<UINT>(w * 4);

        ID3D11Texture2D* tex{nullptr};
        HRESULT hr = d3dDevice->CreateTexture2D(&desc, &sub, &tex);
        free(data);
        if (FAILED(hr) || !tex) return false;

        D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc{};
        srv_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv_desc.Texture2D.MipLevels = 1;
        srv_desc.Texture2D.MostDetailedMip = 0;

        hr = d3dDevice->CreateShaderResourceView(tex, &srv_desc, &out.texture);
        tex->Release();
        if (FAILED(hr)) return false;

        out.width = w;
        out.height = h;
        return true;
    }

    namespace {

        // Minimal DDS loader: supports DXT1..DXT5 (BC1..BC3), BC4/BC5/BC6H/BC7 (via DX10 header),
        // and uncompressed 32-bit RGBA. Textures stay compressed on the GPU (SRV only).

        #pragma pack(push, 1)
        struct DDS_PIXELFORMAT {
            std::uint32_t dwSize;
            std::uint32_t dwFlags;
            std::uint32_t dwFourCC;
            std::uint32_t dwRGBBitCount;
            std::uint32_t dwRBitMask;
            std::uint32_t dwGBitMask;
            std::uint32_t dwBBitMask;
            std::uint32_t dwABitMask;
        };
        struct DDS_HEADER {
            std::uint32_t dwSize;
            std::uint32_t dwHeaderFlags;
            std::uint32_t dwHeight;
            std::uint32_t dwWidth;
            std::uint32_t dwPitchOrLinearSize;
            std::uint32_t dwDepth;
            std::uint32_t dwMipMapCount;
            std::uint32_t dwReserved1[11];
            DDS_PIXELFORMAT ddspf;
            std::uint32_t dwCaps;
            std::uint32_t dwCaps2;
            std::uint32_t dwCaps3;
            std::uint32_t dwCaps4;
            std::uint32_t dwReserved2;
        };
        struct DDS_HEADER_DXT10 {
            std::uint32_t dxgiFormat;
            std::uint32_t resourceDimension;
            std::uint32_t miscFlag;
            std::uint32_t arraySize;
            std::uint32_t miscFlags2;
        };
        #pragma pack(pop)

        constexpr std::uint32_t kDDSMagic = 0x20534444;  // "DDS "

        std::size_t BlockSizeForFormat(DXGI_FORMAT fmt) {
            switch (fmt) {
                case DXGI_FORMAT_BC1_UNORM:
                case DXGI_FORMAT_BC1_UNORM_SRGB:
                case DXGI_FORMAT_BC4_UNORM:
                case DXGI_FORMAT_BC4_SNORM:
                    return 8;
                case DXGI_FORMAT_BC2_UNORM:
                case DXGI_FORMAT_BC2_UNORM_SRGB:
                case DXGI_FORMAT_BC3_UNORM:
                case DXGI_FORMAT_BC3_UNORM_SRGB:
                case DXGI_FORMAT_BC5_UNORM:
                case DXGI_FORMAT_BC5_SNORM:
                case DXGI_FORMAT_BC6H_UF16:
                case DXGI_FORMAT_BC6H_SF16:
                case DXGI_FORMAT_BC7_UNORM:
                case DXGI_FORMAT_BC7_UNORM_SRGB:
                    return 16;
                default:
                    return 0;
            }
        }

        bool LoadDDS(const std::string& path, TextureManager::Image& out) {
            auto* device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
            if (!device) {
                spdlog::error("[TextureManager] Renderer unavailable for DDS load: {}", path);
                return false;
            }

            std::ifstream in(path, std::ios::binary);
            if (!in.is_open()) {
                spdlog::error("[TextureManager] Cannot open DDS: {}", path);
                return false;
            }

            std::uint32_t magic = 0;
            in.read(reinterpret_cast<char*>(&magic), 4);
            if (magic != kDDSMagic) {
                spdlog::error("[TextureManager] Bad DDS magic: {}", path);
                return false;
            }

            DDS_HEADER hdr{};
            in.read(reinterpret_cast<char*>(&hdr), sizeof(hdr));
            if (hdr.dwSize != sizeof(DDS_HEADER) || hdr.ddspf.dwSize != sizeof(DDS_PIXELFORMAT)) {
                spdlog::error("[TextureManager] Bad DDS header: {}", path);
                return false;
            }

            DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN;
            if (hdr.ddspf.dwFourCC == 0x30315844) {  // "DX10"
                DDS_HEADER_DXT10 dxt10{};
                in.read(reinterpret_cast<char*>(&dxt10), sizeof(dxt10));
                fmt = static_cast<DXGI_FORMAT>(dxt10.dxgiFormat);
            } else if (hdr.ddspf.dwFlags & 0x4) {  // DDPF_FOURCC
                switch (hdr.ddspf.dwFourCC) {
                    case 0x31545844: fmt = DXGI_FORMAT_BC1_UNORM; break;  // DXT1
                    case 0x32545844: fmt = DXGI_FORMAT_BC2_UNORM; break;  // DXT2
                    case 0x33545844: fmt = DXGI_FORMAT_BC3_UNORM; break;  // DXT3
                    case 0x34545844: fmt = DXGI_FORMAT_BC3_UNORM; break;  // DXT4
                    case 0x35545844: fmt = DXGI_FORMAT_BC3_UNORM; break;  // DXT5
                    default:
                        spdlog::error("[TextureManager] Unsupported DDS FourCC {:#x}: {}", hdr.ddspf.dwFourCC, path);
                        return false;
                }
            } else if (hdr.ddspf.dwRGBBitCount == 32) {
                fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
            } else {
                spdlog::error("[TextureManager] Unsupported DDS pixel format: {}", path);
                return false;
            }

            const auto blockSize = BlockSizeForFormat(fmt);
            const bool compressed = (blockSize != 0);

            const std::uint32_t w = hdr.dwWidth;
            const std::uint32_t h = hdr.dwHeight;
            const std::uint32_t mipCount = (hdr.dwMipMapCount > 0) ? hdr.dwMipMapCount : 1;
            if (w == 0 || h == 0 || mipCount > 16) {
                spdlog::error("[TextureManager] Bad DDS dimensions: {}x{} mips={}", w, h, mipCount);
                return false;
            }

            std::vector<char> buf((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (buf.empty()) {
                spdlog::error("[TextureManager] Empty DDS payload: {}", path);
                return false;
            }

            std::vector<D3D11_SUBRESOURCE_DATA> subresources(mipCount);
            std::size_t offset = 0;
            std::uint32_t mw = w;
            std::uint32_t mh = h;
            for (std::uint32_t m = 0; m < mipCount; ++m) {
                const std::size_t rowPitch =
                    compressed ? static_cast<std::size_t>(std::max(1u, (mw + 3) / 4)) * blockSize
                               : static_cast<std::size_t>(mw) * 4;
                const std::size_t slice =
                    rowPitch * (compressed ? static_cast<std::size_t>(std::max(1u, (mh + 3) / 4)) : mh);
                if (offset + slice > buf.size()) {
                    spdlog::error("[TextureManager] DDS data truncated: {}", path);
                    return false;
                }
                subresources[m].pSysMem = buf.data() + offset;
                subresources[m].SysMemPitch = static_cast<UINT>(rowPitch);
                subresources[m].SysMemSlicePitch = static_cast<UINT>(slice);
                offset += slice;
                mw = std::max(1u, mw / 2);
                mh = std::max(1u, mh / 2);
            }

            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = w;
            desc.Height = h;
            desc.MipLevels = mipCount;
            desc.ArraySize = 1;
            desc.Format = fmt;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            ID3D11Texture2D* tex = nullptr;
            HRESULT hr = device->CreateTexture2D(&desc, subresources.data(), &tex);
            if (FAILED(hr) || !tex) {
                spdlog::error("[TextureManager] CreateTexture2D failed ({}): {}", static_cast<int>(hr), path);
                return false;
            }

            hr = device->CreateShaderResourceView(tex, nullptr, &out.texture);
            tex->Release();
            if (FAILED(hr) || !out.texture) {
                spdlog::error("[TextureManager] CreateSRV failed ({}): {}", static_cast<int>(hr), path);
                return false;
            }

            out.width = static_cast<std::int32_t>(w);
            out.height = static_cast<std::int32_t>(h);
            return true;
        }

        std::vector<std::string> SplitCSVFields(const std::string& line) {
            std::vector<std::string> fields;
            std::string cur;
            for (char c : line) {
                if (c == '\t' || c == ',' || c == ';') {
                    if (!cur.empty()) fields.push_back(cur);
                    cur.clear();
                } else if (c != '\r' && c != '\n') {
                    cur.push_back(c);
                }
            }
            if (!cur.empty()) fields.push_back(cur);
            return fields;
        }

        // Atlas group name localization (csv stem -> display name).
        // Display names are localized through IntegratedMagic_Strings.txt (key: Atlas_<stem>);
        // the csv stem is the English fallback.
        std::string TranslateAtlasGroupName(const std::string& stem) {
            return IntegratedMagic::Strings::Get("Atlas_" + stem, stem);
        }

        // Atlas icon name localization for 5-column atlases (category/key names).
        // Display names are localized through IntegratedMagic_Strings.txt (key: AtlasIcon_<name>);
        // the raw atlas key is the English fallback.
        std::string TranslateAtlasIconName(const std::string& name) {
            return IntegratedMagic::Strings::Get("AtlasIcon_" + name, name);
        }

    }

    void TextureManager::ReloadAtlasIcons() {
        for (auto& [k, img] : atlas_icons_) {
            if (img.texture) img.texture->Release();
        }
        atlas_icons_.clear();
        atlas_group_names_.clear();

        if (!std::filesystem::exists(atlas_dir_)) {
            MAGIC_DEBUG_LOG("[TextureManager] Atlas dir not found: {}", atlas_dir_);
            return;
        }

        // UI overlay atlases (cooldown ring, spell-proc effects) are not spell icons;
        // they ship with SpellHotbar2 but are meaningless in the icon picker.
        const auto isUiOverlayAtlas = [](const std::string& stem) {
            return stem == "icons_cooldown" || stem == "icons_spellproc_overlay";
        };

        int groupCount = 0;
        for (const auto& entry : std::filesystem::directory_iterator(atlas_dir_)) {
            const auto& path = entry.path();
            if (path.extension() != ".dds") continue;

            const std::string stem = path.stem().string();
            if (isUiOverlayAtlas(stem)) continue;

            const std::string csvPath = path.string().substr(0, path.string().size() - 4) + ".csv";
            if (!std::filesystem::exists(csvPath)) {
                spdlog::warn("[TextureManager] Atlas DDS without CSV, skipped: {}", path.string());
                continue;
            }

            Image atlas;
            if (!LoadDDS(path.string(), atlas)) continue;

            std::ifstream in(csvPath);
            if (!in.is_open()) {
                if (atlas.texture) atlas.texture->Release();
                continue;
            }

            // Two CSV layouts exist in the wild:
            //   A) "IconName u0 v0 u1 v1"            (default_icons, extra_icons, ...)
            //   B) "FormID Plugin u0 v0 u1 v1 Name"   (mod spell icon atlases)
            // Detect from the header row and pick the column mapping accordingly.
            int nameCol = 0, u0Col = 1, v0Col = 2, u1Col = 3, v1Col = 4;
            std::string headerLine;
            if (std::getline(in, headerLine)) {
                const auto hdr = SplitCSVFields(headerLine);
                if (!hdr.empty() && hdr[0] == "FormID" && hdr.size() >= 7) {
                    nameCol = 6;
                    u0Col = 2;
                    v0Col = 3;
                    u1Col = 4;
                    v1Col = 5;
                }
            }

            std::set<std::string> seenUv;  // dedupe: many atlases list a spell and its "Scroll" twin at the same UV
            std::string line;
            while (std::getline(in, line)) {
                const auto fields = SplitCSVFields(line);
                // Need one field past the last consumed column: 7-column atlases read
                // nameCol == 6, which requires 7 fields. Reading fields[6] with only 6
                // fields was an out-of-bounds access that produced garbage keys and
                // silently broke icon binds for some atlas rows.
                const std::size_t need = static_cast<std::size_t>(std::max(nameCol, v1Col) + 1);
                if (fields.size() < need) continue;

                const std::string& name = fields[static_cast<std::size_t>(nameCol)];
                if (name.empty() || name == "IconName") continue;

                const std::string key = stem + "/" + name;

                Image icon = atlas;  // shares the SRV, uv rect selects the sub-icon
                try {
                    icon.u0 = std::clamp(std::stof(fields[static_cast<std::size_t>(u0Col)]), 0.f, 1.f);
                    icon.v0 = std::clamp(std::stof(fields[static_cast<std::size_t>(v0Col)]), 0.f, 1.f);
                    icon.u1 = std::clamp(std::stof(fields[static_cast<std::size_t>(u1Col)]), 0.f, 1.f);
                    icon.v1 = std::clamp(std::stof(fields[static_cast<std::size_t>(v1Col)]), 0.f, 1.f);
                } catch (...) {
                    continue;
                }

                // Dedupe identical UV rects (spell vs its Scroll twin): keep the first.
                const std::string uvKey = fields[static_cast<std::size_t>(u0Col)] + "|" +
                                          fields[static_cast<std::size_t>(v0Col)] + "|" +
                                          fields[static_cast<std::size_t>(u1Col)] + "|" +
                                          fields[static_cast<std::size_t>(v1Col)];
                if (!seenUv.insert(uvKey).second) continue;

                atlas_icons_.insert_or_assign(key, icon);

                // 显示名统一走词条本地化（AtlasIcon_<name>），不回退 FormID 反查。
                // 7 列图集的 FormID/Plugin 列是 SpellHotbar2 作者用于「替换原版法术图标」时反查
                // 原版法术用的；我们仅借用图标资源，直接用 name 列做词条汉化即可，无需反查
                // （否则在英文游戏里 form->GetName() 只会返回英文名）。
                atlas_display_names_[key] = TranslateAtlasIconName(name);
            }

            atlas_group_names_[stem] = TranslateAtlasGroupName(stem);
            ++groupCount;
            MAGIC_DEBUG_LOG("[TextureManager] Loaded atlas group '{}' ({} entries)", stem, atlas_icons_.size());
        }

        spdlog::info("[TextureManager] Atlas icons ready: {} groups, {} entries", groupCount, atlas_icons_.size());
    }

    const std::string& TextureManager::GetAtlasDir() { return atlas_dir_; }

    const std::map<std::string, TextureManager::Image>& TextureManager::GetAllAtlasIcons() { return atlas_icons_; }

    const std::map<std::string, std::string>& TextureManager::GetAtlasGroups() { return atlas_group_names_; }

    const std::string& TextureManager::GetAtlasDisplayName(const std::string& key) {
        static const std::string kEmpty;
        if (auto it = atlas_display_names_.find(key); it != atlas_display_names_.end()) {
            return it->second;
        }
        return kEmpty;
    }

    const TextureManager::Image* TextureManager::GetCustomIcon(const std::string& key) {
        if (key.empty()) return nullptr;

        if (key.starts_with("atlas:")) {
            const std::string inner = key.substr(6);
            if (auto it = atlas_icons_.find(inner); it != atlas_icons_.end()) {
                return &it->second;
            }
            return nullptr;
        }

        if (key.starts_with("school:")) {
            const std::string name = key.substr(7);
            if (auto it = filename_map_.find(name + ".svg"); it != filename_map_.end()) {
                return &GetIcon(it->second);
            }
            return nullptr;
        }

        return nullptr;
    }
}