#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "Shared/FontConfig.h"

namespace IntegratedMagic {

    enum class HudLayoutType : std::uint8_t {
        Circular = 0,
        Horizontal = 1,
        Vertical = 2,
        Grid = 3,
        Follow = 4,  // popup only: follow the in-game HUD layout
    };

    enum class HudAnchor : std::uint8_t {
        TopLeft = 0,
        TopCenter = 1,
        TopRight = 2,
        MiddleLeft = 3,
        Center = 4,
        MiddleRight = 5,
        BottomLeft = 6,
        BottomCenter = 7,
        BottomRight = 8,
    };

    enum class ButtonIconType : std::uint8_t {
        Keyboard = 0,
        PlayStation = 1,
        Xbox = 2,
    };

    enum class ButtonLabelVisibility : std::uint8_t {
        Never = 0,
        Always = 1,
        OnModifier = 2,
    };

    enum class ButtonLabelCorner : std::uint8_t {
        Top = 0,
        Right = 1,
        Bottom = 2,
        Left = 3,
        TowardCenter = 4,
        AwayFromCenter = 5,
    };

    enum class ModifierWidgetVisibility : std::uint8_t {
        Never = 0,
        Always = 1,
        HideOnPress = 2,
    };

    enum class GradientType : std::uint8_t {
        None = 0,
        Radial = 1,
        Linear = 2,
    };

    enum class CornerStyle : std::uint8_t {
        Round = 0,
        Square = 1,
        Notched = 2,
        Chamfered = 3,
    };

    enum class GlowStyle : std::uint8_t {
        Ring = 0,
        Fill = 1,
        Both = 2,
    };

    struct SlotShapeVertex {
        float x = 0.f;
        float y = 0.f;
    };

    struct SlotShapeConfig {
        std::vector<SlotShapeVertex> vertices;
        bool useCustomShape = false;

        void SetCircle(int segments = 16);
        void SetSquare();
        void SetDiamond();
        void SetStar(int points = 5, float innerFactor = 0.45f);
    };

    struct StyleConfig {
        FontConfig font;
        SlotShapeConfig slotShape;
        float slotRadius = 32.f;
        float ringRadius = 54.f;
        float popupSlotRadius = 48.f;
        float popupRingRadius = 90.f;
        float popupSlotGap = 24.f;
        HudLayoutType popupLayout = HudLayoutType::Circular;
        float modeWidgetW = 58.f;
        float popupOffsetX = 0.f;
        float popupOffsetY = 0.f;
        float iconSizeFactor = 0.90f;
        float iconOffsetFactor = 0.28f;
        std::uint8_t overlayAlpha = 160;

        float slotActiveScale = 1.35f;
        float slotModifierScale = 1.20f;
        float slotNeighborScale = 0.88f;
        float slotExpandTime = 0.12f;
        float slotRetractTime = 0.15f;

        HudAnchor hudAnchor = HudAnchor::BottomRight;
        float hudOffsetX = 0.f;
        float hudOffsetY = 0.f;

        HudLayoutType hudLayout = HudLayoutType::Circular;
        float slotSpacing = 8.f;
        float slotSpacingX = 0.f;  // extra horizontal gap, added on top of slotSpacing
        float slotSpacingY = 0.f;  // extra vertical gap, added on top of slotSpacing
        int gridColumns = 2;

        bool useTextureForSlotBg = false;
        bool showSpellNamesInHud = false;
        ButtonLabelCorner spellNamePosition = ButtonLabelCorner::Bottom;
        float spellNamePadding = 4.f;
        float spellNameFontScale = 1.0f;  // spell-name font scale (1.0 = default HUD font size)

        ButtonIconType buttonIconType = ButtonIconType::Xbox;

        ModifierWidgetVisibility modifierWidgetVisibility = ModifierWidgetVisibility::Always;
        float modifierWidgetRadius = 14.f;
        float modifierWidgetOffsetX = 0.f;
        float modifierWidgetOffsetY = 0.f;

        ButtonLabelVisibility buttonLabelVisibility = ButtonLabelVisibility::OnModifier;
        ButtonLabelCorner buttonLabelCorner = ButtonLabelCorner::AwayFromCenter;
        float buttonLabelIconSize = 20.f;
        float buttonLabelIconSpacing = 2.f;
        float buttonLabelMargin = 4.f;
        float buttonLabelOffsetX = 0.f;
        float buttonLabelOffsetY = 0.f;
        float buttonLabelFadeTime = 0.12f;

        std::uint32_t slotBgActive = 0xE60F161Eu;
        std::uint32_t slotBgInactive = 0xC80C0C0Cu;

        std::uint32_t slotRingInactive = 0x96464646u;
        std::uint32_t slotRingActive = 0xFFD23200u;
        std::uint8_t slotRingActiveAlpha = 245;
        float slotRingWidth = 2.5f;
        float slotRingWidthActive = 2.5f;

        std::uint8_t iconAlpha = 220;

        std::uint32_t emptySlotColor = 0x6E5A5A5Au;

        std::uint32_t ringCenterFill = 0x96464646u;
        std::uint32_t ringCenterBorder = 0xAA6E6E6Eu;

        std::uint32_t alterationFill = 0xC8FFB464u;
        std::uint32_t alterationGlow = 0x46FFB464u;
        std::uint32_t conjurationFill = 0xC8F064A0u;
        std::uint32_t conjurationGlow = 0x46F064A0u;
        std::uint32_t destructionFill = 0xC8374BFFu;
        std::uint32_t destructionGlow = 0x46374BFFu;
        std::uint32_t illusionFill = 0xC823AFE6u;
        std::uint32_t illusionGlow = 0x4623AFE6u;
        std::uint32_t restorationFill = 0xC878D746u;
        std::uint32_t restorationGlow = 0x4678D746u;
        std::uint32_t defaultFill = 0xA0646464u;
        std::uint32_t defaultGlow = 0x00000000u;
        std::uint32_t emptyFill = 0x78282828u;

        GradientType slotGradientType = GradientType::None;
        std::uint32_t slotGradientStart = 0x00000000u;
        std::uint32_t slotGradientEnd = 0x00000000u;
        float slotGradientAngle = 0.f;
        float slotGradientRadialOffset = 0.f;

        std::uint32_t slotOuterRingColor = 0x00000000u;
        float slotOuterRingWidth = 1.f;

        CornerStyle slotCornerStyle = CornerStyle::Round;
        float slotCornerSize = 8.f;

        std::uint32_t iconTintColor = 0x00000000u;
        std::uint8_t iconSaturation = 255;
        std::uint8_t iconBrightness = 128;
        float iconTintStrength = 1.f;

        std::uint32_t textColor = 0xFFAAAAAAu;
        bool textShadowEnabled = false;
        std::uint32_t textShadowColor = 0xCC000000u;
        float textShadowOffsetX = 1.f;
        float textShadowOffsetY = 1.f;

        std::uint32_t overlayColor = 0xFF000000u;
        float vignetteStrength = 0.f;
        std::uint32_t vignetteColor = 0xFF000000u;

        GlowStyle glowStyle = GlowStyle::Ring;
        std::uint8_t glowLayers = 5;
        float glowRadius = 2.5f;
        float glowIntensity = 1.f;
        float pulseSpeed = 4.5f;

        void Load();
        void Save();

        // styles.ini 的绝对/相对路径（Load/Save 与预设打包共用同一路径）。
        static std::filesystem::path IniPath();

        static StyleConfig& Get() {
            static StyleConfig inst;
            return inst;
        }

    private:
        StyleConfig() = default;
    };
}