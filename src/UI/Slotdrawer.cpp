#include "UI/SlotDrawer.h"

#include <imgui.h>

#include <chrono>
#include <cmath>
#include <numbers>

#include "Config/StyleConfig.h"
#include "PCH.h"
#include "Shared/Hand.h"
#include "Shared/KnownSpells.h"
#include "UI/HudState.h"
#include "UI/HudTextUtil.h"
#include "UI/HudView.h"
#include "UI/KeyBadge.h"
#include "UI/PolyFill.h"
#include "UI/SlotAnimator.h"
#include "UI/SlotLayout.h"
#include "UI/TextureManager.h"
#include "imgui_internal.h"

namespace IntegratedMagic::HUD::SlotDrawer {

    namespace {
        constexpr float kPI = std::numbers::pi_v<float>;
        constexpr float kGlowPad = 16.f;

        constexpr const char* kHudWindowID = "##IMAGIC_HUD";

        inline const StyleConfig& Style() { return StyleConfig::Get(); }

        struct Palette {
            ImU32 fill;
            ImU32 glow;
        };

        inline float Length2D(float x, float y) { return std::sqrt(x * x + y * y); }

        inline void Normalize2D(float& x, float& y) {
            const float len = Length2D(x, y);
            if (len > 0.0001f) {
                x /= len;
                y /= len;
            }
        }

        inline ImVec2 ClampCrackPointToSlotShape(ImVec2 p, float insetScale = 0.86f) {
            const auto& st = Style();

            if (st.slotShape.useCustomShape && st.slotShape.vertices.size() >= 3) {
                float dx = p.x;
                float dy = p.y;
                const float len = Length2D(dx, dy);
                if (len <= 0.0001f) return {0.f, 0.f};

                const float ux = dx / len;
                const float uy = dy / len;

                float bestT = 1.0e9f;
                const auto& verts = st.slotShape.vertices;
                const int n = static_cast<int>(verts.size());

                for (int i = 0; i < n; ++i) {
                    const auto& a = verts[i];
                    const auto& b = verts[(i + 1) % n];

                    const float ex = b.x - a.x;
                    const float ey = b.y - a.y;

                    const float det = ex * (-uy) - ey * (-ux);
                    if (std::abs(det) < 1e-6f) continue;

                    const float rhsx = -a.x;
                    const float rhsy = -a.y;

                    const float s = (rhsx * (-uy) - rhsy * (-ux)) / det;
                    const float t = (ex * rhsy - ey * rhsx) / det;

                    if (s >= 0.f && s <= 1.f && t > 0.f) {
                        bestT = std::min(bestT, t);
                    }
                }

                if (bestT < 1.0e8f) {
                    const float maxLen = bestT * insetScale;
                    if (len > maxLen) {
                        dx = ux * maxLen;
                        dy = uy * maxLen;
                    }
                }

                return {dx, dy};
            }

            switch (st.slotCornerStyle) {
                using enum IntegratedMagic::CornerStyle;

                case Square: {
                    const float m = insetScale;
                    return {std::clamp(p.x, -m, m), std::clamp(p.y, -m, m)};
                }

                case Notched:
                case Chamfered: {
                    const float m = insetScale * 0.82f;
                    return {std::clamp(p.x, -m, m), std::clamp(p.y, -m, m)};
                }

                case Round:
                default: {
                    const float len = Length2D(p.x, p.y);
                    const float maxLen = insetScale;
                    if (len > maxLen && len > 0.0001f) {
                        const float k = maxLen / len;
                        return {p.x * k, p.y * k};
                    }
                    return p;
                }
            }
        }

        Palette SchoolPalette(RE::ActorValue av) {
            const auto& st = Style();
            switch (av) {
                using enum RE::ActorValue;
                case kAlteration:
                    return {st.alterationFill, st.alterationGlow};
                case kConjuration:
                    return {st.conjurationFill, st.conjurationGlow};
                case kDestruction:
                    return {st.destructionFill, st.destructionGlow};
                case kIllusion:
                    return {st.illusionFill, st.illusionGlow};
                case kRestoration:
                    return {st.restorationFill, st.restorationGlow};
                default:
                    return {st.defaultFill, st.defaultGlow};
            }
        }

        Palette SpellPalette(RE::SpellItem const* spell) {
            if (!spell) return {Style().emptyFill, IM_COL32(0, 0, 0, 0)};
            const auto* fx = spell->GetCostliestEffectItem();
            if (!fx || !fx->baseEffect) return SchoolPalette(RE::ActorValue::kNone);
            auto av = fx->baseEffect->GetMagickSkill();
            if (av == RE::ActorValue::kNone) av = fx->baseEffect->data.primaryAV;
            return SchoolPalette(av);
        }

        inline float DynamicRingRadius(int n, float slotR, float baseR, float gap = 8.f) {
            if (n <= 1) return baseR;
            const float minR = (slotR + gap * 0.5f) / std::sin(kPI / static_cast<float>(n));
            return std::max(baseR, minR);
        }

        ImVec2 ComputeHudCenter(const ImGuiIO& io, ImVec2 halfSize) {
            const float W = io.DisplaySize.x;
            const float H = io.DisplaySize.y;
            const auto& st = Style();
            const float mx = halfSize.x + 4.f;
            const float my = halfSize.y + 4.f;
            const float ox = st.hudOffsetX;
            const float oy = st.hudOffsetY;

            switch (st.hudAnchor) {
                using enum HudAnchor;
                case TopLeft:
                    return {mx + ox, my + oy};
                case TopCenter:
                    return {W * 0.5f + ox, my + oy};
                case TopRight:
                    return {W - mx + ox, my + oy};
                case MiddleLeft:
                    return {mx + ox, H * 0.5f + oy};
                case Center:
                    return {W * 0.5f + ox, H * 0.5f + oy};
                case MiddleRight:
                    return {W - mx + ox, H * 0.5f + oy};
                case BottomLeft:
                    return {mx + ox, H - my + oy};
                case BottomCenter:
                    return {W * 0.5f + ox, H - my + oy};
                case BottomRight:
                default:
                    return {W - mx + ox, H - my + oy};
            }
        }
    }

    inline ImU32 LerpColor(ImU32 a, ImU32 b, float t) {
        const auto l8 = [](ImU32 ca, ImU32 cb, float tt) {
            return ca + static_cast<int>((static_cast<int>(cb) - static_cast<int>(ca)) * tt);
        };
        return IM_COL32(l8(a & 0xFF, b & 0xFF, t), l8((a >> 8) & 0xFF, (b >> 8) & 0xFF, t),
                        l8((a >> 16) & 0xFF, (b >> 16) & 0xFF, t), l8((a >> 24) & 0xFF, (b >> 24) & 0xFF, t));
    }

    void FillSlotShapeGradient(ImDrawList* dl, ImVec2 center, float r) {
        const auto& st = Style();
        const ImU32 gStart = st.slotGradientStart;
        const ImU32 gEnd = st.slotGradientEnd;

        const auto& shape = st.slotShape;
        std::vector<ImVec2> pts;
        if (shape.vertices.size() >= 3) {
            pts.reserve(shape.vertices.size());
            for (const auto& v : shape.vertices) pts.push_back({center.x + v.x * r, center.y + v.y * r});
        } else {
            constexpr int kSeg = 48;
            pts.reserve(kSeg);
            for (int i = 0; i < kSeg; ++i) {
                const float a = 2.f * kPI * static_cast<float>(i) / kSeg;
                pts.push_back({center.x + std::cos(a) * r, center.y + std::sin(a) * r});
            }
        }
        const auto n = static_cast<int>(pts.size());
        if (n < 3) return;

        ImU32 centerCol;
        std::vector<ImU32> edgeCol(n);

        if (st.slotGradientType == GradientType::Radial) {
            const ImVec2 gc = {center.x, center.y - st.slotGradientRadialOffset * r};
            centerCol = gStart;
            for (int i = 0; i < n; ++i) {
                const float dx = pts[i].x - gc.x;
                const float dy = pts[i].y - gc.y;
                const float dist = std::sqrt(dx * dx + dy * dy);
                const float t = std::clamp(dist / r, 0.f, 1.f);
                edgeCol[i] = LerpColor(gStart, gEnd, t);
            }

            const ImVec2 uv = dl->_Data->TexUvWhitePixel;
            dl->PrimReserve(n * 3, n * 3);
            for (int i = 0; i < n; ++i) {
                const int j = (i + 1) % n;
                dl->PrimVtx(gc, uv, centerCol);
                dl->PrimVtx(pts[i], uv, edgeCol[i]);
                dl->PrimVtx(pts[j], uv, edgeCol[j]);
            }
        } else {
            const float rad = st.slotGradientAngle * kPI / 180.f;
            const float ax = std::cos(rad);
            const float ay = std::sin(rad);
            float minP = 0.f;
            float maxP = 0.f;
            std::vector<float> proj(n);
            for (int i = 0; i < n; ++i) {
                proj[i] = (pts[i].x - center.x) * ax + (pts[i].y - center.y) * ay;
                minP = std::min(minP, proj[i]);
                maxP = std::max(maxP, proj[i]);
            }
            const float range = maxP - minP;
            const float centerProj = 0.f;
            const float ct = (range > 0.f) ? (centerProj - minP) / range : 0.5f;
            centerCol = LerpColor(gStart, gEnd, std::clamp(ct, 0.f, 1.f));
            for (int i = 0; i < n; ++i) {
                const float t = (range > 0.f) ? (proj[i] - minP) / range : 0.5f;
                edgeCol[i] = LerpColor(gStart, gEnd, std::clamp(t, 0.f, 1.f));
            }
            const ImVec2 uv = dl->_Data->TexUvWhitePixel;
            dl->PrimReserve(n * 3, n * 3);
            for (int i = 0; i < n; ++i) {
                const int j = (i + 1) % n;
                dl->PrimVtx(center, uv, centerCol);
                dl->PrimVtx(pts[i], uv, edgeCol[i]);
                dl->PrimVtx(pts[j], uv, edgeCol[j]);
            }
        }
    }

    ImU32 ComputeIconTint() {
        const auto& st = Style();
        float r = 1.f;
        float g = 1.f;
        float b = 1.f;
        const float alpha = st.iconAlpha / 255.f;

        if ((st.iconTintColor >> 24) > 0) {
            const float ta = ((st.iconTintColor >> 24) & 0xFF) / 255.f * std::clamp(st.iconTintStrength, 0.f, 1.f);
            const float tr = (st.iconTintColor & 0xFF) / 255.f;
            const float tg = ((st.iconTintColor >> 8) & 0xFF) / 255.f;
            const float tb = ((st.iconTintColor >> 16) & 0xFF) / 255.f;
            r = 1.f - ta + tr * ta;
            g = 1.f - ta + tg * ta;
            b = 1.f - ta + tb * ta;
        }

        if (st.iconSaturation < 255) {
            const float sat = st.iconSaturation / 255.f;
            const float gray = r * 0.299f + g * 0.587f + b * 0.114f;
            r = std::lerp(gray, r, sat);
            g = std::lerp(gray, g, sat);
            b = std::lerp(gray, b, sat);
        }

        const float bri = st.iconBrightness / 128.f;
        r = std::clamp(r * bri, 0.f, 1.f);
        g = std::clamp(g * bri, 0.f, 1.f);
        b = std::clamp(b * bri, 0.f, 1.f);

        return IM_COL32(static_cast<int>(r * 255.f), static_cast<int>(g * 255.f), static_cast<int>(b * 255.f),
                        static_cast<int>(alpha * 255.f));
    }

    void PathSlotShape(ImDrawList* dl, ImVec2 center, float r) {
        const auto& st = Style();
        const auto& shape = st.slotShape;
        if (shape.useCustomShape && shape.vertices.size() >= 3) {
            for (const auto& v : shape.vertices) dl->PathLineTo({center.x + v.x * r, center.y + v.y * r});
        } else {
            switch (st.slotCornerStyle) {
                using enum IntegratedMagic::CornerStyle;
                case Square:
                    dl->PathRect({center.x - r, center.y - r}, {center.x + r, center.y + r}, 0.f);
                    break;
                case Notched:
                case Chamfered: {
                    const float c = std::clamp(st.slotCornerSize, 0.f, r * 0.8f);
                    dl->PathLineTo({center.x - r + c, center.y - r});
                    dl->PathLineTo({center.x + r - c, center.y - r});
                    dl->PathLineTo({center.x + r, center.y - r + c});
                    dl->PathLineTo({center.x + r, center.y + r - c});
                    dl->PathLineTo({center.x + r - c, center.y + r});
                    dl->PathLineTo({center.x - r + c, center.y + r});
                    dl->PathLineTo({center.x - r, center.y + r - c});
                    dl->PathLineTo({center.x - r, center.y - r + c});
                    break;
                }
                case Round:
                default:
                    dl->PathArcTo(center, r, 0.f, 2.f * kPI, 48);
                    break;
            }
        }
    }

    void FillSlotShape(ImDrawList* dl, ImVec2 center, float r, ImU32 col) {
        const auto& st = Style();

        if (st.slotGradientType != GradientType::None) {
            FillSlotShapeGradient(dl, center, r);
            return;
        }
        const auto& shape = st.slotShape;
        if (shape.useCustomShape && shape.vertices.size() >= 3) {
            if (PolyFill::IsConvex(shape.vertices)) {
                for (const auto& v : shape.vertices) dl->PathLineTo({center.x + v.x * r, center.y + v.y * r});
                dl->PathFillConvex(col);
            } else {
                for (const auto& t : PolyFill::Triangulate(shape.vertices, center.x, center.y, r))
                    dl->AddTriangleFilled({t.ax, t.ay}, {t.bx, t.by}, {t.cx, t.cy}, col);
            }
        } else {
            PathSlotShape(dl, center, r);
            dl->PathFillConvex(col);
        }
    }

    void StrokeSlotShape(ImDrawList* dl, ImVec2 center, float r, ImU32 col, float thickness) {
        PathSlotShape(dl, center, r);
        dl->PathStroke(col, ImDrawFlags_Closed, thickness);
    }

    void DrawGlowShape(ImDrawList* dl, ImVec2 c, float r, ImU32 glowCol) {
        const auto& st = Style();
        const ImU32 base = glowCol & 0x00FFFFFFu;
        const auto baseA = static_cast<int>(((glowCol >> 24) & 0xFF) * std::clamp(st.glowIntensity, 0.f, 2.f));
        if (baseA == 0) return;

        const int n = std::clamp(static_cast<int>(st.glowLayers), 1, 5);
        const float step = std::max(0.5f, st.glowRadius);
        const bool custom = st.slotShape.useCustomShape && st.slotShape.vertices.size() >= 3;

        if (st.glowStyle == GlowStyle::Fill || st.glowStyle == GlowStyle::Both) {
            const ImU32 fillCol = base | (static_cast<ImU32>(baseA / 4) << 24);
            const float fillR = r + step * static_cast<float>(n);
            if (custom) {
                for (const auto& t : PolyFill::Triangulate(st.slotShape.vertices, c.x, c.y, fillR))
                    dl->AddTriangleFilled({t.ax, t.ay}, {t.bx, t.by}, {t.cx, t.cy}, fillCol);
            } else {
                PathSlotShape(dl, c, fillR);
                dl->PathFillConvex(fillCol);
            }
        }

        if (st.glowStyle == GlowStyle::Ring || st.glowStyle == GlowStyle::Both) {
            for (int i = n; i >= 1; --i) {
                const ImU32 layer = base | (static_cast<ImU32>(baseA / (i + 1)) << 24);
                const float layerR = r + static_cast<float>(i) * step;
                if (custom)
                    StrokeSlotShape(dl, c, layerR, layer, 1.2f);
                else
                    dl->AddCircle(c, layerR, layer, 48, 1.2f);
            }
        }
    }

    void DrawGlow(ImDrawList* dl, ImVec2 c, float r, ImU32 glowCol) {
        const ImU32 base = glowCol & 0x00FFFFFFu;
        const auto baseA = static_cast<int>((glowCol >> 24) & 0xFF);
        for (int i = 5; i >= 1; --i) {
            const ImU32 layer = base | (static_cast<ImU32>(baseA / (i + 1)) << 24);
            dl->AddCircle(c, r + static_cast<float>(i) * 2.5f, layer, 48, 1.2f);
        }
    }

    void DrawSpellIcon(ImDrawList* dl, const RE::SpellItem* spell, float cx, float cy, float iconSize) {
        const auto& img = TextureManager::GetSpellIcon(spell);
        if (!img.valid()) return;
        const float half = iconSize * 0.5f;
        dl->AddImage(reinterpret_cast<ImTextureID>(img.texture), {cx - half, cy - half}, {cx + half, cy + half},
                     {img.u0, img.v0}, {img.u1, img.v1}, ComputeIconTint());
    }

    void DrawCrackOverlay(ImDrawList* dl, ImVec2 center, float r) {
        struct CrackPoint {
            float x, y;
        };

        struct Crack {
            CrackPoint pts[8];
            int count;
            float thickness;
            ImU32 color;
        };

        static constexpr ImU32 kStrong = IM_COL32(255, 255, 255, 95);
        static constexpr ImU32 kMedium = IM_COL32(255, 255, 255, 72);
        static constexpr ImU32 kFaint = IM_COL32(255, 255, 255, 42);

        static constexpr Crack kCracks[] = {
            {{{0.00f, 0.00f},
              {-0.05f, -0.09f},
              {-0.02f, -0.18f},
              {0.06f, -0.16f},
              {0.10f, -0.06f},
              {0.07f, 0.02f},
              {0.00f, 0.00f}},
             7,
             1.6f,
             kStrong},
            {{{0.00f, 0.00f}, {-0.09f, -0.02f}, {-0.14f, -0.09f}, {-0.11f, -0.17f}, {-0.04f, -0.19f}},
             5,
             1.4f,
             kStrong},
            {{{0.00f, 0.00f}, {0.10f, -0.02f}, {0.16f, -0.09f}, {0.13f, -0.17f}, {0.06f, -0.19f}}, 5, 1.4f, kStrong},
            {{{0.00f, 0.00f}, {-0.05f, 0.09f}, {-0.03f, 0.18f}, {0.05f, 0.20f}, {0.10f, 0.12f}, {0.07f, 0.04f}},
             6,
             1.4f,
             kStrong},
            {{{0.00f, 0.00f}, {-0.05f, -0.16f}, {-0.12f, -0.32f}, {-0.22f, -0.50f}, {-0.32f, -0.66f}, {-0.41f, -0.82f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {0.08f, -0.16f}, {0.18f, -0.31f}, {0.30f, -0.48f}, {0.41f, -0.64f}, {0.51f, -0.84f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {-0.17f, -0.01f}, {-0.34f, -0.02f}, {-0.53f, -0.05f}, {-0.70f, -0.08f}, {-0.88f, -0.12f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {0.16f, 0.03f}, {0.33f, 0.08f}, {0.51f, 0.15f}, {0.68f, 0.22f}, {0.87f, 0.30f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {-0.03f, 0.16f}, {-0.06f, 0.33f}, {-0.10f, 0.50f}, {-0.13f, 0.68f}, {-0.16f, 0.88f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {0.08f, 0.13f}, {0.17f, 0.26f}, {0.27f, 0.40f}, {0.38f, 0.56f}, {0.49f, 0.73f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {-0.10f, 0.12f}, {-0.21f, 0.25f}, {-0.34f, 0.39f}, {-0.46f, 0.53f}, {-0.58f, 0.69f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {0.03f, -0.17f}, {0.07f, -0.34f}, {0.11f, -0.52f}, {0.16f, -0.69f}, {0.20f, -0.88f}},
             6,
             1.5f,
             kStrong},
            {{{-0.12f, -0.32f}, {-0.22f, -0.35f}, {-0.31f, -0.39f}, {-0.40f, -0.45f}}, 4, 1.2f, kMedium},
            {{{-0.12f, -0.32f}, {-0.08f, -0.42f}, {-0.04f, -0.51f}, {0.00f, -0.60f}}, 4, 1.1f, kMedium},
            {{{0.18f, -0.31f}, {0.28f, -0.35f}, {0.37f, -0.40f}, {0.46f, -0.47f}}, 4, 1.2f, kMedium},
            {{{0.18f, -0.31f}, {0.15f, -0.42f}, {0.13f, -0.51f}, {0.12f, -0.60f}}, 4, 1.1f, kMedium},
            {{{-0.34f, -0.02f}, {-0.43f, -0.10f}, {-0.51f, -0.18f}, {-0.60f, -0.25f}}, 4, 1.2f, kMedium},
            {{{-0.53f, -0.05f}, {-0.62f, 0.02f}, {-0.72f, 0.09f}, {-0.81f, 0.15f}}, 4, 1.1f, kMedium},
            {{{0.33f, 0.08f}, {0.42f, 0.00f}, {0.51f, -0.06f}, {0.61f, -0.12f}}, 4, 1.2f, kMedium},
            {{{0.51f, 0.15f}, {0.57f, 0.24f}, {0.64f, 0.33f}, {0.72f, 0.41f}}, 4, 1.1f, kMedium},
            {{{-0.06f, 0.33f}, {-0.15f, 0.40f}, {-0.24f, 0.48f}, {-0.33f, 0.56f}}, 4, 1.2f, kMedium},
            {{{-0.10f, 0.50f}, {-0.05f, 0.60f}, {-0.02f, 0.69f}, {0.02f, 0.79f}}, 4, 1.1f, kMedium},
            {{{0.17f, 0.26f}, {0.28f, 0.24f}, {0.39f, 0.23f}, {0.50f, 0.23f}}, 4, 1.2f, kMedium},
            {{{0.38f, 0.56f}, {0.35f, 0.65f}, {0.32f, 0.74f}, {0.30f, 0.83f}}, 4, 1.1f, kMedium},
            {{{-0.21f, 0.25f}, {-0.31f, 0.22f}, {-0.40f, 0.17f}, {-0.49f, 0.11f}}, 4, 1.2f, kMedium},
            {{{-0.34f, 0.39f}, {-0.42f, 0.46f}, {-0.49f, 0.53f}, {-0.56f, 0.62f}}, 4, 1.1f, kMedium},
            {{{0.07f, -0.34f}, {-0.01f, -0.38f}, {-0.09f, -0.42f}, {-0.17f, -0.47f}}, 4, 1.2f, kMedium},
            {{{0.11f, -0.52f}, {0.19f, -0.58f}, {0.27f, -0.64f}, {0.35f, -0.71f}}, 4, 1.1f, kMedium},
            {{{-0.05f, -0.09f}, {-0.11f, -0.13f}, {-0.16f, -0.18f}}, 3, 1.0f, kMedium},
            {{{-0.05f, -0.09f}, {-0.06f, -0.16f}, {-0.08f, -0.23f}}, 3, 1.0f, kMedium},
            {{{0.06f, -0.16f}, {0.13f, -0.20f}, {0.19f, -0.25f}}, 3, 1.0f, kMedium},
            {{{0.06f, -0.16f}, {0.08f, -0.24f}, {0.10f, -0.31f}}, 3, 1.0f, kMedium},
            {{{-0.05f, 0.09f}, {-0.12f, 0.15f}, {-0.18f, 0.21f}}, 3, 1.0f, kMedium},
            {{{0.05f, 0.20f}, {0.11f, 0.27f}, {0.17f, 0.33f}}, 3, 1.0f, kMedium},
            {{{0.07f, 0.04f}, {0.15f, 0.06f}, {0.23f, 0.09f}}, 3, 1.0f, kMedium},
            {{{-0.09f, -0.02f}, {-0.16f, -0.04f}, {-0.24f, -0.06f}}, 3, 1.0f, kMedium},
            {{{-0.03f, 0.18f}, {-0.05f, 0.25f}, {-0.07f, 0.32f}}, 3, 1.0f, kMedium},
            {{{0.10f, 0.12f}, {0.17f, 0.15f}, {0.24f, 0.20f}}, 3, 1.0f, kMedium},
            {{{-0.41f, -0.82f}, {-0.48f, -0.90f}, {-0.54f, -0.98f}}, 3, 0.9f, kFaint},
            {{{0.51f, -0.84f}, {0.58f, -0.92f}, {0.65f, -1.00f}}, 3, 0.9f, kFaint},
            {{{-0.88f, -0.12f}, {-0.98f, -0.16f}, {-1.08f, -0.20f}}, 3, 0.9f, kFaint},
            {{{0.87f, 0.30f}, {0.97f, 0.35f}, {1.08f, 0.40f}}, 3, 0.9f, kFaint},
            {{{-0.16f, 0.88f}, {-0.18f, 0.98f}, {-0.20f, 1.08f}}, 3, 0.9f, kFaint},
            {{{0.49f, 0.73f}, {0.56f, 0.82f}, {0.63f, 0.92f}}, 3, 0.9f, kFaint},
            {{{-0.58f, 0.69f}, {-0.65f, 0.78f}, {-0.72f, 0.88f}}, 3, 0.9f, kFaint},
            {{{0.20f, -0.88f}, {0.23f, -0.98f}, {0.26f, -1.08f}}, 3, 0.9f, kFaint},
        };

        for (const auto& crack : kCracks) {
            ImVec2 pts[8];

            for (int i = 0; i < crack.count; ++i) {
                ImVec2 local = {crack.pts[i].x, crack.pts[i].y};
                local = ClampCrackPointToSlotShape(local, 0.84f);
                pts[i] = {center.x + local.x * r, center.y + local.y * r};
            }

            const float thicknessScale = std::clamp(r / 32.0f, 0.85f, 1.75f);
            dl->AddPolyline(pts, crack.count, crack.color, 0, crack.thickness * thicknessScale);
        }
    }

    // 已知法术/龙吼 FormID 集合（每帧缓存一次，SpellHotbar2 方法：race + base + addedSpells）。
    // 用 pc->HasSpell 会漏掉种族/基础法术（如火舌术 Flames 是建档默认法术），导致误判为未学。
    const std::unordered_set<RE::FormID>& KnownFormIDs() {
        static std::unordered_set<RE::FormID> s_cache;
        static int s_frame = -1;
        const int frame = ImGui::GetFrameCount();
        if (frame != s_frame) {
            s_cache = IntegratedMagic::CollectKnownFormIDs();
            s_frame = frame;
        }
        return s_cache;
    }

    // 判断玩家是否已学该法术（未学则渲染"锁链"标记）。
    bool IsSpellKnown(const RE::SpellItem* spell) {
        if (!spell) return true;
        return KnownFormIDs().contains(spell->GetFormID());
    }

    bool IsShoutKnown(RE::FormID shoutFormID) {
        if (shoutFormID == 0) return true;
        return KnownFormIDs().contains(shoutFormID);
    }

    // "未学"锁头标记：锁体 + 锁梁 + 锁孔，叠加在未学的法术书图标上。
    void DrawLockedOverlay(ImDrawList* dl, ImVec2 center, float r) {
        dl->AddCircleFilled(center, r, IM_COL32(0, 0, 0, 70));

        const ImU32 body = IM_COL32(56, 40, 18, 245);
        const ImU32 gold = IM_COL32(232, 196, 120, 255);
        const ImU32 keyhole = IM_COL32(22, 16, 8, 255);

        dl->AddRectFilled({center.x - r * 0.55f, center.y - r * 0.02f}, {center.x + r * 0.55f, center.y + r * 0.62f},
                          body, r * 0.16f);
        dl->AddRect({center.x - r * 0.55f, center.y - r * 0.02f}, {center.x + r * 0.55f, center.y + r * 0.62f}, gold,
                    r * 0.16f, 0, r * 0.08f);

        dl->PathArcTo({center.x, center.y - r * 0.02f}, r * 0.40f, 3.14159265f, 6.2831853f, 24);
        dl->PathStroke(gold, 0, r * 0.16f);

        dl->AddCircleFilled({center.x, center.y + r * 0.28f}, r * 0.09f, keyhole, 12);
        dl->AddLine({center.x, center.y + r * 0.28f}, {center.x, center.y + r * 0.45f}, keyhole, r * 0.05f);
    }

    static ImU32 MulAlpha(ImU32 col, float alphaMul) {
        alphaMul = std::clamp(alphaMul, 0.0f, 1.0f);
        const auto a = static_cast<int>(((col >> 24) & 0xFF) * alphaMul);
        return (col & 0x00FFFFFFu) | (static_cast<ImU32>(a) << 24);
    }

    void DrawSpellIconTinted(ImDrawList* dl, const RE::SpellItem* spell, float cx, float cy, float iconSize,
                             ImU32 tint, bool notLearned = false) {
        const auto& img = notLearned ? TextureManager::GetIcon(SpellIconType::spell_default)
                                     : TextureManager::GetSpellIcon(spell);
        if (!img.valid()) return;
        const float half = iconSize * 0.5f * img.displayScale;
        dl->AddImage(reinterpret_cast<ImTextureID>(img.texture), {cx - half, cy - half}, {cx + half, cy + half},
                     {img.u0, img.v0}, {img.u1, img.v1}, tint);
    }

    static void DrawSlotContent(ImDrawList* dl, ImVec2 center, float r, bool isActive, RE::SpellItem const* rSpell,
                                RE::SpellItem const* lSpell, RE::FormID shoutFormID, bool forceOffset, float alphaMul) {
        const auto& st = Style();

        if (st.useTextureForSlotBg) {
            const bool isEmpty = (!rSpell && !lSpell && !shoutFormID);
            const auto& bgImg = [&]() -> const TextureManager::Image& {
                if (isEmpty) {
                    const auto& e = TextureManager::GetUiTexture(UiTextureType::slot_bg_empty);
                    if (e.valid()) return e;
                } else if (isActive) {
                    const auto& a = TextureManager::GetUiTexture(UiTextureType::slot_bg_active);
                    if (a.valid()) return a;
                }
                return TextureManager::GetUiTexture(UiTextureType::slot_bg);
            }();

            if (bgImg.valid()) {
                dl->AddImage(reinterpret_cast<ImTextureID>(bgImg.texture), {center.x - r, center.y - r},
                             {center.x + r, center.y + r}, {0.f, 0.f}, {1.f, 1.f},
                             IM_COL32(255, 255, 255, static_cast<int>(255.0f * alphaMul)));
            } else {
                FillSlotShape(dl, center, r, MulAlpha(isActive ? st.slotBgActive : st.slotBgInactive, alphaMul));
            }
        } else {
            FillSlotShape(dl, center, r, MulAlpha(isActive ? st.slotBgActive : st.slotBgInactive, alphaMul));
        }

        const ImU32 iconTint = MulAlpha(ComputeIconTint(), alphaMul);
        const float iconSize = r * st.iconSizeFactor;

        if (shoutFormID) {
            const auto& img = TextureManager::GetIconForForm(shoutFormID);
            if (img.valid()) {
                const float half = iconSize * 0.6f * img.displayScale;
                dl->AddImage(reinterpret_cast<ImTextureID>(img.texture), {center.x - half, center.y - half},
                             {center.x + half, center.y + half}, {img.u0, img.v0}, {img.u1, img.v1}, iconTint);
            }
            if (!IsShoutKnown(shoutFormID)) DrawLockedOverlay(dl, center, iconSize * 0.6f);
        } else {
            const bool sameSpell = rSpell && lSpell && (rSpell->GetFormID() == lSpell->GetFormID());
            const bool onlyOne = (rSpell != nullptr) != (lSpell != nullptr);

            if (!forceOffset && (sameSpell || onlyOne)) {
                const RE::SpellItem* sp = rSpell ? rSpell : lSpell;
                const bool known = IsSpellKnown(sp);
                // Match the shout icon's full-bleed sizing (iconSize * 1.2) so a merged
                // same-spell icon fills the slot instead of looking undersized.
                // 未学的法术用默认法术书（spell_default）+ 锁，而非普通图标（可能是卷轴）。
                DrawSpellIconTinted(dl, sp, center.x, center.y, iconSize * 1.2f, iconTint, !known);
                if (!known) DrawLockedOverlay(dl, {center.x, center.y}, iconSize * 0.6f);
            } else {
                // Two different spells share one slot: lay them out as a 2x2 grid that fills
                // the whole square slot — spell icons on the top row, their school icons on the
                // bottom row. No overlap, no stretching, no tinted background (so no color bleed
                // onto the icons).
                const float half = r * 0.5f;
                const float cell = r;
                const float iconW = cell;  // full-bleed: the four cells touch edge-to-edge

                const auto drawImg = [&](const IntegratedMagic::TextureManager::Image& img, float cx, float cy) {
                    if (!img.valid()) return;
                    const float h = iconW * 0.5f * img.displayScale;
                    dl->AddImage(reinterpret_cast<ImTextureID>(img.texture), {cx - h, cy - h}, {cx + h, cy + h},
                                 {img.u0, img.v0}, {img.u1, img.v1}, iconTint);
                };

                // top row: left-hand spell, right-hand spell
                if (lSpell) {
                    const bool lKnown = IsSpellKnown(lSpell);
                    DrawSpellIconTinted(dl, lSpell, center.x - half, center.y - half, iconW, iconTint, !lKnown);
                    if (!lKnown) DrawLockedOverlay(dl, {center.x - half, center.y - half}, iconW * 0.5f);
                }
                if (rSpell) {
                    const bool rKnown = IsSpellKnown(rSpell);
                    DrawSpellIconTinted(dl, rSpell, center.x + half, center.y - half, iconW, iconTint, !rKnown);
                    if (!rKnown) DrawLockedOverlay(dl, {center.x + half, center.y - half}, iconW * 0.5f);
                }
                // bottom row: corresponding school icons
                if (lSpell) drawImg(TextureManager::GetSchoolIcon(lSpell), center.x - half, center.y + half);
                if (rSpell) drawImg(TextureManager::GetSchoolIcon(rSpell), center.x + half, center.y + half);
            }
        }
    }

    void DrawSlotVisual(ImDrawList* dl, ImVec2 center, float r, bool isActive, RE::SpellItem const* rSpell,
                        RE::SpellItem const* lSpell, RE::FormID shoutFormID, bool forceOffset, bool canCast,
                        bool onCooldown, float cooldownProgress) {
        const auto rPal = SpellPalette(rSpell);
        const auto lPal = SpellPalette(lSpell);

        if (isActive) {
            DrawGlowShape(dl, center, r, rPal.glow);
            DrawGlowShape(dl, center, r, lPal.glow);
        }

        if (onCooldown) {
            const float p = std::clamp(cooldownProgress, 0.0f, 1.0f);

            DrawSlotContent(dl, center, r, isActive, rSpell, lSpell, shoutFormID, forceOffset, 0.25f);

            const float fillTopY = center.y + r - (2.0f * r * p);

            dl->PushClipRect({center.x - r - 2.0f, fillTopY}, {center.x + r + 2.0f, center.y + r + 2.0f}, true);

            DrawSlotContent(dl, center, r, isActive, rSpell, lSpell, shoutFormID, forceOffset, 1.0f);

            dl->PopClipRect();
        } else {
            DrawSlotContent(dl, center, r, isActive, rSpell, lSpell, shoutFormID, forceOffset, 1.0f);
        }

        const auto& st = Style();

        if (isActive) {
            const double t = ImGui::GetTime();
            const double pulse = 0.65 + 0.35 * std::sin(t * static_cast<double>(st.pulseSpeed));
            const ImU32 baseRGB = st.slotRingActive & 0x00FFFFFFu;
            const auto pulseAlpha = static_cast<int>(st.slotRingActiveAlpha * pulse);
            const ImU32 ring = baseRGB | (static_cast<ImU32>(pulseAlpha) << 24);

            StrokeSlotShape(dl, center, r, ring, st.slotRingWidthActive);

            const ImU32 halo = baseRGB | (static_cast<ImU32>(static_cast<int>(pulseAlpha * 0.28f)) << 24);
            StrokeSlotShape(dl, center, r + st.slotRingWidthActive + 0.5f, halo, 1.0f);
        } else {
            StrokeSlotShape(dl, center, r, st.slotRingInactive, st.slotRingWidth);
        }

        if ((st.slotOuterRingColor >> 24) > 0) {
            const float activeW = isActive ? st.slotRingWidthActive : st.slotRingWidth;
            const float outerR = r + activeW + 1.5f;
            StrokeSlotShape(dl, center, outerR, st.slotOuterRingColor, st.slotOuterRingWidth);
        }

        if (!rSpell && !lSpell && !shoutFormID) {
            const float d = r * 0.32f;
            const ImU32 xc = st.emptySlotColor;
            dl->AddLine({center.x - d, center.y - d}, {center.x + d, center.y + d}, xc, 1.f);
            dl->AddLine({center.x + d, center.y - d}, {center.x - d, center.y + d}, xc, 1.f);
        }

        if (!canCast) {
            DrawCrackOverlay(dl, center, r);
        }
    }

    void DrawRingCenter(ImDrawList* dl, ImVec2 c, float r) {
        const auto& st = Style();
        dl->AddCircleFilled(c, r, st.ringCenterFill, 16);
        dl->AddCircle(c, r, st.ringCenterBorder, 16, 1.f);
    }

    namespace {
        // 鼠标侧键（M4/M5）没有独立键帽素材：键帽用 M_Key_Dark.svg，数字画在它右侧。
        // 颜色与透明度跟随键帽 tint，另加一层淡阴影，保证压在世界画面上也看得清。
        void DrawSideDigit(ImDrawList* dl, int code, float x, float y, float iconSize, ImU32 tint) {
            const char* digit = KeyBadge::SideDigit(code);
            if (!digit) return;
            ImFont* font = ImGui::GetFont();
            if (!font) return;

            const float fontSize = iconSize * KeyBadge::kDigitHeightRatio;
            const ImVec2 ts = font->CalcTextSizeA(fontSize, FLT_MAX, -1.f, digit);
            const float slotW = iconSize * KeyBadge::kDigitSlotRatio;
            const float dx = x + iconSize + (slotW - ts.x) * 0.5f;
            const float dy = y + (iconSize - ts.y) * 0.5f;

            const int alpha = static_cast<int>((tint >> IM_COL32_A_SHIFT) & 0xFF);
            dl->AddText(font, fontSize, ImVec2(dx + 1.f, dy + 1.f), IM_COL32(0, 0, 0, alpha / 2), digit);
            dl->AddText(font, fontSize, ImVec2(dx, dy), tint, digit);
        }
    }

    void DrawSlotHotkeyIcons(ImDrawList* dl, ImVec2 center, float slotR, const SlotView& s, const HudView& v,
                             float extraUpOffset) {
        const auto& st = StyleConfig::Get();
        const auto iconType = st.buttonIconType;

        constexpr float kIconSize = 28.f;
        constexpr float kSpacing = 2.f;
        constexpr float kMarginY = 4.f;

        // Gating modifier icons (gold) drawn left of the button keys.
        const auto& gatingCodes = (iconType == ButtonIconType::Keyboard) ? s.gatingKbCodes : s.gatingGpCodes;
        const int gatingCount = (iconType == ButtonIconType::Keyboard) ? s.gatingKbCount : s.gatingGpCount;

        // Button keys, skipping any key that is itself a modifier.
        const auto& modifierCodes = (iconType == ButtonIconType::Keyboard) ? v.modifierKbCodes : v.modifierGpCodes;
        const auto isModifierCode = [&](int code) {
            return std::find(modifierCodes.begin(), modifierCodes.end(), code) != modifierCodes.end();
        };

        struct KeyEntry {
            bool isGamepad;
            int code;
        };
        KeyEntry keys[3]{};
        int keyCount = 0;

        if (iconType == ButtonIconType::Keyboard) {
            for (int c : s.kbCodes)
                if (c >= 0 && keyCount < 3 && !isModifierCode(c)) keys[keyCount++] = {false, c};
        } else {
            for (int c : s.gpCodes)
                if (c >= 0 && keyCount < 3 && !isModifierCode(c)) keys[keyCount++] = {true, c};
        }
        if (gatingCount == 0 && keyCount == 0) return;

        // 每项占位宽度按「是否需在键帽右侧补数字」累计：鼠标侧键（M4/M5）比普通键帽多一段，
        // 这样 M5+1 这类组合的整行居中和 Shift+1 走同一套算法。
        const bool gatingIsKeyboard = (iconType == ButtonIconType::Keyboard);
        float totalW = 0.f;
        int totalCount = 0;
        for (int k = 0; k < gatingCount; ++k) {
            totalW += gatingIsKeyboard ? KeyBadge::EntryWidth(gatingCodes[static_cast<std::size_t>(k)], kIconSize)
                                       : kIconSize;
            ++totalCount;
        }
        for (int k = 0; k < keyCount; ++k) {
            totalW += keys[k].isGamepad ? kIconSize : KeyBadge::EntryWidth(keys[k].code, kIconSize);
            ++totalCount;
        }
        if (totalCount > 1) totalW += static_cast<float>(totalCount - 1) * kSpacing;

        const float startX = center.x - totalW * 0.5f;
        const float startY = center.y - slotR - kMarginY - kIconSize - extraUpOffset;

        const ImU32 goldTint = IM_COL32(255, 180, 0, 255);
        float x = startX;
        for (int k = 0; k < gatingCount; ++k) {
            const int code = gatingCodes[static_cast<std::size_t>(k)];
            const auto& img = gatingIsKeyboard ? TextureManager::GetKeyboardIcon(code)
                                               : TextureManager::GetGamepadButtonIcon(code, iconType);
            if (!img.valid()) continue;
            dl->AddImage(reinterpret_cast<ImTextureID>(img.texture), {x, startY},
                         {x + kIconSize, startY + kIconSize}, {0.f, 0.f}, {1.f, 1.f}, goldTint);
            if (gatingIsKeyboard) DrawSideDigit(dl, code, x, startY, kIconSize, goldTint);
            x += (gatingIsKeyboard ? KeyBadge::EntryWidth(code, kIconSize) : kIconSize) + kSpacing;
        }
        for (int k = 0; k < keyCount; ++k) {
            const auto& img = keys[k].isGamepad ? TextureManager::GetGamepadButtonIcon(keys[k].code, iconType)
                                                : TextureManager::GetKeyboardIcon(keys[k].code);
            if (!img.valid()) continue;
            dl->AddImage(reinterpret_cast<ImTextureID>(img.texture), {x, startY},
                         {x + kIconSize, startY + kIconSize}, {0.f, 0.f}, {1.f, 1.f}, IM_COL32(255, 255, 255, 255));
            if (!keys[k].isGamepad) DrawSideDigit(dl, keys[k].code, x, startY, kIconSize, IM_COL32(255, 255, 255, 255));
            x += (keys[k].isGamepad ? kIconSize : KeyBadge::EntryWidth(keys[k].code, kIconSize)) + kSpacing;
        }
    }

    void DrawSlotButtonLabel(ImDrawList* dl, ImVec2 center, float slotR, const SlotView& s, const HudView& v,
                             ImVec2 hudOrigin, float alpha) {
        const auto& st = StyleConfig::Get();
        const auto iconType = st.buttonIconType;

        // Gating modifier icons (gold, always visible) — drawn left of the button keys.
        const auto& gatingCodes = (iconType == ButtonIconType::Keyboard) ? s.gatingKbCodes : s.gatingGpCodes;
        const int gatingCount = (iconType == ButtonIconType::Keyboard) ? s.gatingKbCount : s.gatingGpCount;

        // Button keys (white, faded by label alpha).
        struct KeyEntry {
            bool isGamepad;
            int code;
        };
        const auto& modifierCodes = (iconType == ButtonIconType::Keyboard) ? v.modifierKbCodes : v.modifierGpCodes;
        const auto isModifierCode = [&](int code) {
            return std::find(modifierCodes.begin(), modifierCodes.end(), code) != modifierCodes.end();
        };

        KeyEntry keys[3]{};
        int keyCount = 0;
        if (alpha > 0.f) {
            if (iconType == ButtonIconType::Keyboard) {
                for (int c : s.kbCodes)
                    if (c >= 0 && keyCount < 3 && !isModifierCode(c)) keys[keyCount++] = {false, c};
            } else {
                for (int c : s.gpCodes)
                    if (c >= 0 && keyCount < 3 && !isModifierCode(c)) keys[keyCount++] = {true, c};
            }
        }

        if (alpha <= 0.f || (gatingCount == 0 && keyCount == 0)) return;

        const float iconSize = st.buttonLabelIconSize;
        const float spacing = st.buttonLabelIconSpacing;
        const float margin = st.buttonLabelMargin;

        // 与 DrawSlotHotkeyIcons 同一套算法：侧键（M4/M5）比普通键帽多占一段数字宽度。
        const bool gatingIsKeyboard = (iconType == ButtonIconType::Keyboard);
        float totalW = 0.f;
        int totalCount = 0;
        for (int k = 0; k < gatingCount; ++k) {
            totalW += gatingIsKeyboard ? KeyBadge::EntryWidth(gatingCodes[static_cast<std::size_t>(k)], iconSize)
                                       : iconSize;
            ++totalCount;
        }
        for (int k = 0; k < keyCount; ++k) {
            totalW += keys[k].isGamepad ? iconSize : KeyBadge::EntryWidth(keys[k].code, iconSize);
            ++totalCount;
        }
        if (totalCount > 1) totalW += static_cast<float>(totalCount - 1) * spacing;

        const ImVec2 labelDir = [&]() -> ImVec2 {
            switch (st.buttonLabelCorner) {
                case ButtonLabelCorner::Top:
                    return {0.f, -1.f};
                case ButtonLabelCorner::Bottom:
                    return {0.f, 1.f};
                case ButtonLabelCorner::Left:
                    return {-1.f, 0.f};
                case ButtonLabelCorner::Right:
                    return {1.f, 0.f};
                case ButtonLabelCorner::TowardCenter: {
                    const float dx = hudOrigin.x - center.x, dy = hudOrigin.y - center.y;
                    const float len = std::sqrt(dx * dx + dy * dy);
                    return len > 0.5f ? ImVec2{dx / len, dy / len} : ImVec2{0.f, -1.f};
                }
                case ButtonLabelCorner::AwayFromCenter:
                default: {
                    const float dx = center.x - hudOrigin.x, dy = center.y - hudOrigin.y;
                    const float len = std::sqrt(dx * dx + dy * dy);
                    return len > 0.5f ? ImVec2{dx / len, dy / len} : ImVec2{0.f, 1.f};
                }
            }
        }();

        float startX = 0.f;
        float startY = 0.f;
        switch (st.buttonLabelCorner) {
            case ButtonLabelCorner::Top:
                startX = center.x - totalW * 0.5f;
                startY = center.y - slotR - margin - iconSize;
                break;
            case ButtonLabelCorner::Bottom:
                startX = center.x - totalW * 0.5f;
                startY = center.y + slotR + margin;
                break;
            case ButtonLabelCorner::Left:
                startX = center.x - slotR - margin - totalW;
                startY = center.y - iconSize * 0.5f;
                break;
            case ButtonLabelCorner::Right:
                startX = center.x + slotR + margin;
                startY = center.y - iconSize * 0.5f;
                break;
            case ButtonLabelCorner::TowardCenter:
            case ButtonLabelCorner::AwayFromCenter:
            default: {
                const float dist = slotR + margin + iconSize * 0.5f;
                const float ax = center.x + labelDir.x * dist;
                const float ay = center.y + labelDir.y * dist;
                startX = ax - totalW * 0.5f;
                startY = ay - iconSize * 0.5f;
                break;
            }
        }
        startX += st.buttonLabelOffsetX;
        startY += st.buttonLabelOffsetY;

        const ImU32 goldTint = IM_COL32(255, 180, 0, static_cast<int>(alpha * 255.f));
        const ImU32 keyTint = IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.f));

        float x = startX;
        for (int k = 0; k < gatingCount; ++k) {
            const int code = gatingCodes[static_cast<std::size_t>(k)];
            const auto& img = gatingIsKeyboard ? TextureManager::GetKeyboardIcon(code)
                                               : TextureManager::GetGamepadButtonIcon(code, iconType);
            if (!img.valid()) continue;
            dl->AddImage(reinterpret_cast<ImTextureID>(img.texture), {x, startY},
                         {x + iconSize, startY + iconSize}, {0.f, 0.f}, {1.f, 1.f}, goldTint);
            if (gatingIsKeyboard) DrawSideDigit(dl, code, x, startY, iconSize, goldTint);
            x += (gatingIsKeyboard ? KeyBadge::EntryWidth(code, iconSize) : iconSize) + spacing;
        }
        for (int k = 0; k < keyCount; ++k) {
            const auto& img = keys[k].isGamepad ? TextureManager::GetGamepadButtonIcon(keys[k].code, iconType)
                                                : TextureManager::GetKeyboardIcon(keys[k].code);
            if (!img.valid()) continue;
            dl->AddImage(reinterpret_cast<ImTextureID>(img.texture), {x, startY},
                         {x + iconSize, startY + iconSize}, {0.f, 0.f}, {1.f, 1.f}, keyTint);
            if (!keys[k].isGamepad) DrawSideDigit(dl, keys[k].code, x, startY, iconSize, keyTint);
            x += (keys[k].isGamepad ? iconSize : KeyBadge::EntryWidth(keys[k].code, iconSize)) + spacing;
        }
    }

    void DrawSmallHUD(const ImGuiIO& io) {
        const HudView v = SnapshotHudView();

        const auto& st = Style();
        const int n = std::min(v.slotCount, static_cast<int>(v.slots.size()));
        const int activeSlot = v.activeSlot;
        const bool modHeld = !v.spellSystemActive && v.modifierHeld;

        static bool s_modHeldPerSlot[SlotLayout::kMaxSlots]{};
        for (int i = 0; i < n; ++i) s_modHeldPerSlot[i] = !v.spellSystemActive && v.slots[i].modifierDown;
        SlotAnimator::Update(n, activeSlot, s_modHeldPerSlot, st.hudLayout, st.gridColumns);

        static float s_labelAlpha[SlotLayout::kMaxSlots]{};
        {
            using clock = std::chrono::steady_clock;
            static clock::time_point s_last = clock::now();
            const auto now = clock::now();
            float dt = std::chrono::duration<float>(now - s_last).count();
            s_last = now;
            if (dt < 0.f || dt > 0.25f) dt = 0.f;

            const bool slotActive = v.spellSystemActive;
            const float fadeSpeed = st.buttonLabelFadeTime > 0.f ? 1.f / st.buttonLabelFadeTime : 9999.f;

            for (int i = 0; i < n; ++i) {
                float target = 0.f;
                switch (st.buttonLabelVisibility) {
                    case ButtonLabelVisibility::Never:
                        target = 0.f;
                        break;
                    case ButtonLabelVisibility::Always:
                        target = 1.f;
                        break;
                    case ButtonLabelVisibility::OnModifier:
                        target = (modHeld && !slotActive) ? 1.f : 0.f;
                        break;
                }
                s_labelAlpha[i] += (target - s_labelAlpha[i]) * std::min(dt * fadeSpeed, 1.f);
                s_labelAlpha[i] = std::clamp(s_labelAlpha[i], 0.f, 1.f);
            }
            for (int i = n; i < SlotLayout::kMaxSlots; ++i) s_labelAlpha[i] = 0.f;
        }

        struct SlotManaAnim {
            bool wasCastable = true;
            float pulseT = -1.f;
        };
        struct SlotCooldownAnim {
            bool wasOnCooldown = false;
            float pulseT = -1.f;
        };
        static SlotCooldownAnim s_cooldownAnim[SlotLayout::kMaxSlots]{};
        static SlotManaAnim s_manaAnim[SlotLayout::kMaxSlots]{};
        {
            using clock = std::chrono::steady_clock;
            static clock::time_point s_manaLast = clock::now();
            const auto now = clock::now();
            float dt = std::chrono::duration<float>(now - s_manaLast).count();
            s_manaLast = now;
            if (dt < 0.f || dt > 0.25f) dt = 0.f;

            constexpr float kPulseDuration = 0.30f;

            for (int i = 0; i < n; ++i) {
                const auto& sv = v.slots[i];
                const bool castable = !sv.hasSpells || sv.canCast;
                auto& anim = s_manaAnim[i];

                if (castable && !anim.wasCastable && anim.pulseT < 0.f) anim.pulseT = 0.f;

                anim.wasCastable = castable;

                if (anim.pulseT >= 0.f) {
                    anim.pulseT += dt / kPulseDuration;
                    if (anim.pulseT >= 1.f) anim.pulseT = -1.f;
                }
            }
            for (int i = n; i < SlotLayout::kMaxSlots; ++i) s_manaAnim[i] = {};
        }

        auto GetManaPulseScale = [](int i) -> float {
            const float t = s_manaAnim[i].pulseT;
            if (t < 0.f) return 1.f;
            return 1.f + 0.28f * std::sin(t * kPI);
        };

        {
            using clock = std::chrono::steady_clock;
            static clock::time_point s_cdLast = clock::now();
            const auto now = clock::now();
            float dt = std::chrono::duration<float>(now - s_cdLast).count();
            s_cdLast = now;
            if (dt < 0.f || dt > 0.25f) dt = 0.f;

            constexpr float kPulseDuration = 0.30f;

            for (int i = 0; i < n; ++i) {
                const auto& sv = v.slots[i];
                auto& anim = s_cooldownAnim[i];

                if (sv.justFinishedCooldown && anim.pulseT < 0.f) {
                    anim.pulseT = 0.f;
                }

                anim.wasOnCooldown = sv.onCooldown;

                if (anim.pulseT >= 0.f) {
                    anim.pulseT += dt / kPulseDuration;
                    if (anim.pulseT >= 1.f) anim.pulseT = -1.f;
                }
            }

            for (int i = n; i < SlotLayout::kMaxSlots; ++i) {
                s_cooldownAnim[i] = {};
            }
        }

        auto GetCooldownPulseScale = [](int i) -> float {
            const float t = s_cooldownAnim[i].pulseT;
            if (t < 0.f) return 1.f;
            return 1.f + 0.28f * std::sin(t * kPI);
        };

        float maxScale = SlotAnimator::MaxPossibleScale();
        for (int i = 0; i < n; ++i) maxScale = std::max(maxScale, SlotAnimator::GetScale(i));

        const float scalePad = (SlotAnimator::MaxPossibleScale() - 1.f) * st.slotRadius + kGlowPad;

        // Slot gaps: the base "spacing" applies everywhere (as in the original mod), and the
        // X/Y extras stack on top independently per axis — X drives horizontal gaps, Y drives
        // vertical gaps; circular uses X as its ring gap (Y has no axis there).
        const float sx = st.slotSpacing + st.slotSpacingX;
        const float sy = st.slotSpacing + st.slotSpacingY;

        const LayoutVec2 baseHalf =
            SlotLayout::BoundingHalf(st.hudLayout, n, st.slotRadius, st.ringRadius, sx, sy, st.gridColumns);

        float textPadTop = 0.f, textPadBottom = 0.f, textPadLeft = 0.f, textPadRight = 0.f;
        if (st.showSpellNamesInHud) {
            const float textHeightReserve = ImGui::GetTextLineHeight() * 2.f + 8.f + st.spellNamePadding;

            const auto CalcMaxLabelWidth = [&]() -> float {
                float maxW = 0.f;
                for (int i = 0; i < n; ++i) {
                    const auto& sv = v.slots[i];
                    float w = 0.f;
                    if (sv.shoutFormID || sv.isTwoHanded) {
                        if (sv.labelForm) w = ImGui::CalcTextSize(sv.labelForm->GetName()).x;
                    } else {
                        const bool same =
                            sv.rightSpell && sv.leftSpell && (sv.rightSpell->GetFormID() == sv.leftSpell->GetFormID());
                        const bool onlyOne = (sv.rightSpell != nullptr) != (sv.leftSpell != nullptr);
                        if (same || onlyOne) {
                            if (const auto* sp = sv.rightSpell ? sv.rightSpell : sv.leftSpell)
                                w = ImGui::CalcTextSize(sp->GetName()).x;
                        } else if (sv.leftSpell && sv.rightSpell) {
                            const std::string combined =
                                std::string(sv.leftSpell->GetName()) + " | " + sv.rightSpell->GetName();
                            w = ImGui::CalcTextSize(combined.c_str()).x;
                        }
                    }
                    maxW = std::max(maxW, w);
                }
                return maxW + st.spellNamePadding + 8.f;
            };

            switch (st.spellNamePosition) {
                case ButtonLabelCorner::Top:
                    textPadTop = textHeightReserve;
                    break;
                case ButtonLabelCorner::Bottom:
                    textPadBottom = textHeightReserve;
                    break;
                case ButtonLabelCorner::Left:
                    textPadLeft = CalcMaxLabelWidth();
                    break;
                case ButtonLabelCorner::Right:
                    textPadRight = CalcMaxLabelWidth();
                    break;
                default:
                    textPadTop = textPadBottom = textPadLeft = textPadRight = textHeightReserve;
                    break;
            }
        }

        const LayoutVec2 stableHalf = {baseHalf.x + scalePad + std::max(textPadLeft, textPadRight),
                                       baseHalf.y + scalePad + std::max(textPadTop, textPadBottom)};

        ImGuiIO fakeIo = io;
        fakeIo.DisplaySize = IntegratedMagic::HUD::GetDisplaySize();
        const ImVec2 hudOrigin = ComputeHudCenter(fakeIo, {stableHalf.x, stableHalf.y});

        LayoutVec2 relPos[SlotLayout::kMaxSlots]{};
        SlotLayout::Compute(st.hudLayout, n, st.slotRadius, st.ringRadius, sx, sy, st.gridColumns, relPos);

        float slotScale[SlotLayout::kMaxSlots]{};
        float slotRadiusFinal[SlotLayout::kMaxSlots]{};
        ImVec2 slotCenter[SlotLayout::kMaxSlots]{};

        for (int i = 0; i < n; ++i) {
            slotScale[i] = SlotAnimator::GetScale(i) * std::max(GetManaPulseScale(i), GetCooldownPulseScale(i));
            slotRadiusFinal[i] = st.slotRadius * slotScale[i];
        }

        switch (st.hudLayout) {
            case HudLayoutType::Horizontal: {
                float totalW = 0.f;
                for (int i = 0; i < n; ++i) {
                    totalW += slotRadiusFinal[i] * 2.f;
                }
                totalW += (n - 1) * sx;

                float x = hudOrigin.x - totalW * 0.5f;
                for (int i = 0; i < n; ++i) {
                    x += slotRadiusFinal[i];
                    slotCenter[i] = {x, hudOrigin.y};
                    x += slotRadiusFinal[i] + sx;
                }
                break;
            }

            case HudLayoutType::Vertical: {
                float totalH = 0.f;
                for (int i = 0; i < n; ++i) {
                    totalH += slotRadiusFinal[i] * 2.f;
                }
                totalH += (n - 1) * sy;

                float y = hudOrigin.y - totalH * 0.5f;
                for (int i = 0; i < n; ++i) {
                    y += slotRadiusFinal[i];
                    slotCenter[i] = {hudOrigin.x, y};
                    y += slotRadiusFinal[i] + sy;
                }
                break;
            }

            case HudLayoutType::Circular:
            case HudLayoutType::Grid:
            default: {
                for (int i = 0; i < n; ++i) {
                    const float rx = relPos[i].x;
                    const float ry = relPos[i].y;
                    const float len = std::sqrt(rx * rx + ry * ry);

                    if (len <= 0.5f) {
                        slotCenter[i] = {hudOrigin.x + rx, hudOrigin.y + ry};
                    } else {
                        const float extra = slotRadiusFinal[i] - st.slotRadius;
                        const float finalLen = len + extra;
                        slotCenter[i] = {hudOrigin.x + (rx / len) * finalLen, hudOrigin.y + (ry / len) * finalLen};
                    }
                }
                break;
            }
        }

        const float winOffsetX = (textPadRight - textPadLeft) * 0.5f;
        const float winOffsetY = (textPadBottom - textPadTop) * 0.5f;

        ImGui::SetNextWindowPos({hudOrigin.x - stableHalf.x + winOffsetX, hudOrigin.y - stableHalf.y + winOffsetY},
                                ImGuiCond_Always);
        ImGui::SetNextWindowSize({stableHalf.x * 2.f, stableHalf.y * 2.f}, ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.f);
        ImGui::Begin(kHudWindowID, nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar |
                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBringToFrontOnFocus |
                         ImGuiWindowFlags_NoInputs);

        ImDrawList* dl = ImGui::GetWindowDrawList();

        if (SlotLayout::HasCenter(st.hudLayout)) DrawRingCenter(dl, hudOrigin);

        auto DrawSlot = [&](int i, bool active) {
            const auto& sv = v.slots[i];
            const ImVec2 center = slotCenter[i];
            const float slotR = slotRadiusFinal[i];

            const bool canCast = s_manaAnim[i].wasCastable;

            DrawSlotVisual(dl, center, slotR, active, sv.isTwoHanded ? nullptr : sv.rightSpell,
                           sv.isTwoHanded ? nullptr : sv.leftSpell, sv.isTwoHanded ? sv.leftSpellID : sv.shoutFormID,
                           false, canCast, sv.onCooldown, sv.cooldownProgress);

            if (st.showSpellNamesInHud && !v.spellSystemActive) {
                const ImVec2 toCenter = [&]() -> ImVec2 {
                    const float dx = hudOrigin.x - center.x;
                    const float dy = hudOrigin.y - center.y;
                    const float len = std::sqrt(dx * dx + dy * dy);
                    return len > 0.5f ? ImVec2{dx / len, dy / len} : ImVec2{0.f, -1.f};
                }();

                const ImVec2 nameDir = [&]() -> ImVec2 {
                    switch (st.spellNamePosition) {
                        case ButtonLabelCorner::Top:
                            return {0.f, -1.f};
                        case ButtonLabelCorner::Bottom:
                            return {0.f, 1.f};
                        case ButtonLabelCorner::Left:
                            return {-1.f, 0.f};
                        case ButtonLabelCorner::Right:
                            return {1.f, 0.f};
                        case ButtonLabelCorner::TowardCenter:
                            return toCenter;
                        case ButtonLabelCorner::AwayFromCenter:
                            return {-toCenter.x, -toCenter.y};
                        default:
                            return {0.f, 0.f};
                    }
                }();

                const ImVec2 labelDir = [&]() -> ImVec2 {
                    switch (st.buttonLabelCorner) {
                        case ButtonLabelCorner::Top:
                            return {0.f, -1.f};
                        case ButtonLabelCorner::Bottom:
                            return {0.f, 1.f};
                        case ButtonLabelCorner::Left:
                            return {-1.f, 0.f};
                        case ButtonLabelCorner::Right:
                            return {1.f, 0.f};
                        case ButtonLabelCorner::TowardCenter:
                            return toCenter;
                        case ButtonLabelCorner::AwayFromCenter:
                            return {-toCenter.x, -toCenter.y};
                        default:
                            return {0.f, 0.f};
                    }
                }();

                const float dot = labelDir.x * nameDir.x + labelDir.y * nameDir.y;
                const float extraNamePad = (dot > 0.1f) ? (st.buttonLabelIconSize + st.buttonLabelMargin) : 0.f;

                auto drawLabel = [&](const char* name) {
                    DrawSpellLabel(name, center, slotR, toCenter, st.spellNamePosition,
                                   st.spellNamePadding + extraNamePad);
                };

                if (sv.shoutFormID || sv.isTwoHanded) {
                    drawLabel(sv.labelForm ? sv.labelForm->GetName() : "");
                } else if (sv.rightSpell || sv.leftSpell) {
                    const bool same =
                        sv.rightSpell && sv.leftSpell && (sv.rightSpell->GetFormID() == sv.leftSpell->GetFormID());
                    const bool onlyOne = (sv.rightSpell != nullptr) != (sv.leftSpell != nullptr);
                    if (same || onlyOne) {
                        drawLabel((sv.rightSpell ? sv.rightSpell : sv.leftSpell)->GetName());
                    } else {
                        std::string combined = std::string(sv.leftSpell->GetName()) + " | " + sv.rightSpell->GetName();
                        drawLabel(combined.c_str());
                    }
                }
            }
        };

        for (int i = 0; i < n; ++i)
            if (i != activeSlot) DrawSlot(i, false);
        if (activeSlot >= 0 && activeSlot < n) DrawSlot(activeSlot, true);

        for (int i = 0; i < n; ++i)
            if (i != activeSlot)
                DrawSlotButtonLabel(dl, slotCenter[i], slotRadiusFinal[i], v.slots[i], v, hudOrigin, s_labelAlpha[i]);

        if (activeSlot >= 0 && activeSlot < n)
            DrawSlotButtonLabel(dl, slotCenter[activeSlot], slotRadiusFinal[activeSlot], v.slots[activeSlot], v,
                                hudOrigin, s_labelAlpha[activeSlot]);

        ImGui::End();
    }
}