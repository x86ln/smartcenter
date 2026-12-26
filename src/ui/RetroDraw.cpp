#include "ui/RetroDraw.h"
#include "ui/D2DContext.h"
#include <wil/com.h>
#include <cmath>
#include <algorithm>

namespace sc::retro {

static wil::com_ptr<ID2D1SolidColorBrush> MakeBrush(ID2D1RenderTarget* rt, D2D1_COLOR_F c) {
    wil::com_ptr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(c, b.put());
    return b;
}

static wil::com_ptr<ID2D1LinearGradientBrush> MakeVertGradient(
    ID2D1RenderTarget* rt, float y0, float y1, D2D1_COLOR_F cTop, D2D1_COLOR_F cBot) {
    D2D1_GRADIENT_STOP stops[2] = { { 0.0f, cTop }, { 1.0f, cBot } };
    wil::com_ptr<ID2D1GradientStopCollection> coll;
    if (FAILED(rt->CreateGradientStopCollection(stops, 2, coll.put()))) return nullptr;
    wil::com_ptr<ID2D1LinearGradientBrush> brush;
    rt->CreateLinearGradientBrush(
        D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.0f, y0), D2D1::Point2F(0.0f, y1)),
        coll.get(), brush.put());
    return brush;
}

static wil::com_ptr<ID2D1LinearGradientBrush> MakeVert3Gradient(
    ID2D1RenderTarget* rt, float y0, float y1,
    D2D1_COLOR_F cTop, D2D1_COLOR_F cMid, D2D1_COLOR_F cBot) {
    D2D1_GRADIENT_STOP stops[3] = { { 0.0f, cTop }, { 0.48f, cMid }, { 1.0f, cBot } };
    wil::com_ptr<ID2D1GradientStopCollection> coll;
    if (FAILED(rt->CreateGradientStopCollection(stops, 3, coll.put()))) return nullptr;
    wil::com_ptr<ID2D1LinearGradientBrush> brush;
    rt->CreateLinearGradientBrush(
        D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.0f, y0), D2D1::Point2F(0.0f, y1)),
        coll.get(), brush.put());
    return brush;
}

void FillSolid(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, D2D1_COLOR_F color) {
    auto b = MakeBrush(rt, color);
    if (b) rt->FillRectangle(r, b.get());
}

void DrawThinBevel(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                   D2D1_COLOR_F topLeft, D2D1_COLOR_F bottomRight) {
    auto prev = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    auto bLight = MakeBrush(rt, topLeft);
    auto bDark = MakeBrush(rt, bottomRight);
    if (bLight && bDark) {
        // Top & left
        rt->FillRectangle(D2D1::RectF(r.left, r.top, r.right - 1.0f, r.top + 1.0f), bLight.get());
        rt->FillRectangle(D2D1::RectF(r.left, r.top, r.left + 1.0f, r.bottom - 1.0f), bLight.get());
        // Bottom & right
        rt->FillRectangle(D2D1::RectF(r.left, r.bottom - 1.0f, r.right, r.bottom), bDark.get());
        rt->FillRectangle(D2D1::RectF(r.right - 1.0f, r.top, r.right, r.bottom), bDark.get());
    }
    rt->SetAntialiasMode(prev);
}

void DrawBevel(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
               D2D1_COLOR_F lightOuter, D2D1_COLOR_F darkOuter,
               D2D1_COLOR_F lightInner, D2D1_COLOR_F darkInner,
               bool sunken) {
    if (!sunken) {
        DrawThinBevel(rt, r, lightOuter, darkOuter);
        DrawThinBevel(rt, D2D1::RectF(r.left + 1.0f, r.top + 1.0f, r.right - 1.0f, r.bottom - 1.0f),
                      lightInner, darkInner);
    } else {
        DrawThinBevel(rt, r, darkOuter, lightOuter);
        DrawThinBevel(rt, D2D1::RectF(r.left + 1.0f, r.top + 1.0f, r.right - 1.0f, r.bottom - 1.0f),
                      darkInner, lightInner);
    }
}

void DrawClassicButton(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                       const ThemePalette& theme, bool pressed, bool hovered) {
    auto prev = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    D2D1_COLOR_F face = ColorFromRgb(theme.winFace);
    if (hovered && !pressed) face = AdjustBrightness(face, 0.05f);
    if (pressed) face = AdjustBrightness(face, -0.05f);
    FillSolid(rt, r, face);

    DrawBevel(rt, r,
        ColorFromRgb(theme.winLight), ColorFromRgb(theme.winDarkShadow),
        AdjustBrightness(face, 0.08f), ColorFromRgb(theme.winShadow),
        pressed);

    rt->SetAntialiasMode(prev);
}

void DrawTextShadowed(ID2D1RenderTarget* rt, const std::wstring& text, IDWriteTextFormat* fmt,
                      const D2D1_RECT_F& r, D2D1_COLOR_F textColor, D2D1_COLOR_F shadowColor) {
    if (!fmt || text.empty()) return;
    auto sh = MakeBrush(rt, shadowColor);
    auto fg = MakeBrush(rt, textColor);
    if (sh) {
        D2D1_RECT_F sr = D2D1::RectF(r.left + 1.0f, r.top + 1.0f, r.right + 1.0f, r.bottom + 1.0f);
        rt->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt, sr, sh.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    if (fg) {
        rt->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt, r, fg.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
}

void DrawCabinetMenuButton(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                           const ThemePalette& theme, const std::wstring& label,
                           bool pressed, bool hovered) {
    auto prev = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    D2D1_COLOR_F topC = ColorFromRgb(theme.lotusBtnBgTop);
    D2D1_COLOR_F botC = ColorFromRgb(theme.lotusBtnBgBot);
    if (hovered && !pressed) {
        topC = AdjustBrightness(topC, 0.08f);
        botC = AdjustBrightness(botC, 0.06f);
    }
    if (pressed) {
        std::swap(topC, botC);
    }
    auto grad = MakeVertGradient(rt, r.top, r.bottom, topC, botC);
    if (grad) rt->FillRectangle(r, grad.get());

    // Classic tactile bevel around dark command button
    DrawBevel(rt, r,
        ColorFromRgb(0x707684), ColorFromRgb(0x050608),
        ColorFromRgb(0x444954), ColorFromRgb(0x16191F),
        pressed);

    float shift = pressed ? 1.0f : 0.0f;

    // Iconic 3-bar vertical stack emblem on the right side (faithful to SmartCenter 97 p. 6-1!)
    float barX = r.right - 12.0f + shift;
    float midY = (r.top + r.bottom) * 0.5f + shift;
    auto accentBrush = MakeBrush(rt, ColorFromRgb(theme.lotusBtnAccent));
    auto dimAccent = MakeBrush(rt, AdjustBrightness(ColorFromRgb(theme.lotusBtnAccent), -0.35f));
    if (accentBrush && dimAccent) {
        for (int i = -1; i <= 1; ++i) {
            float by = std::floor(midY + i * 4.5f - 1.5f);
            rt->FillRectangle(D2D1::RectF(barX, by, barX + 5.5f, by + 2.5f), accentBrush.get());
            rt->FillRectangle(D2D1::RectF(barX + 1.0f, by + 2.5f, barX + 6.0f, by + 3.5f), dimAccent.get());
        }
    }

    // Label text ("SmartCenter" or "Lotus")
    D2D1_RECT_F textR = D2D1::RectF(r.left + 7.0f + shift, r.top + shift, barX - 3.0f, r.bottom + shift);
    DrawTextShadowed(rt, label, D2DContext::Instance().FontLotusBtn(),
                     textR, ColorFromRgb(theme.lotusBtnText), ColorFromRgb(0x000000));

    rt->SetAntialiasMode(prev);
}

void DrawDrawerFace(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                    const ThemePalette& theme, HandleStyle handleStyle,
                    const std::wstring& title, const std::wstring& iconId,
                    uint32_t colorOverride, bool hovered, bool pressed) {
    auto prev = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    D2D1_COLOR_F topC = ColorFromRgb(hovered ? theme.drawerFaceHoverTop : theme.drawerFaceTop);
    D2D1_COLOR_F midC = ColorFromRgb(theme.drawerFaceMid);
    D2D1_COLOR_F botC = ColorFromRgb(hovered ? theme.drawerFaceHoverBot : theme.drawerFaceBot);
    D2D1_COLOR_F bevelL = ColorFromRgb(theme.drawerBevelLight);
    D2D1_COLOR_F bevelD = ColorFromRgb(theme.drawerBevelDark);

    if (colorOverride != 0) {
        midC = ColorFromRgb(colorOverride);
        topC = AdjustBrightness(midC, hovered ? 0.17f : 0.11f);
        botC = AdjustBrightness(midC, hovered ? -0.07f : -0.13f);
        bevelL = AdjustBrightness(midC, 0.28f);
        bevelD = AdjustBrightness(midC, -0.32f);
    }

    if (pressed) {
        std::swap(topC, botC);
    }

    auto grad = MakeVert3Gradient(rt, r.top, r.bottom, topC, midC, botC);
    if (grad) rt->FillRectangle(r, grad.get());

    // Subtle procedural 90s metallic brushed scanlines or executive woodgrain
    if (theme.brushedLines) {
        auto lineLight = MakeBrush(rt, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.055f));
        auto lineDark = MakeBrush(rt, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.05f));
        for (float y = r.top + 3.0f; y < r.bottom - 3.0f; y += 3.0f) {
            if (lineLight) rt->FillRectangle(D2D1::RectF(r.left + 2.0f, y, r.right - 2.0f, y + 1.0f), lineLight.get());
            if (lineDark && y + 1.0f < r.bottom - 3.0f) {
                rt->FillRectangle(D2D1::RectF(r.left + 2.0f, y + 1.0f, r.right - 2.0f, y + 2.0f), lineDark.get());
            }
        }
    } else if (theme.woodGrain) {
        auto grainDark = MakeBrush(rt, D2D1::ColorF(0.18f, 0.09f, 0.02f, 0.14f));
        auto grainLight = MakeBrush(rt, D2D1::ColorF(1.0f, 0.88f, 0.65f, 0.07f));
        for (float y = r.top + 3.0f; y < r.bottom - 3.0f; y += 4.0f) {
            if (grainDark) rt->FillRectangle(D2D1::RectF(r.left + 2.0f, y, r.right - 2.0f, y + 1.0f), grainDark.get());
            if (grainLight) rt->FillRectangle(D2D1::RectF(r.left + 2.0f, y + 2.0f, r.right - 2.0f, y + 3.0f), grainLight.get());
        }
    }

    // Crisp 3D outer + inner sculpted filing-cabinet bevel
    DrawBevel(rt, r,
        bevelL, bevelD,
        AdjustBrightness(topC, 0.08f), AdjustBrightness(botC, -0.10f),
        pressed);

    float shift = pressed ? 1.0f : 0.0f;

    // Optional physical drawer pull handle!
    float width = r.right - r.left;
    float midY = (r.top + r.bottom) * 0.5f + shift;
    if (handleStyle == HandleStyle::SculptedBar) {
        // Subtle tactile horizontal lip recess along lower-center edge (classic SmartCenter 97 feel)
        float hx0 = r.left + width * 0.52f;
        float hx1 = r.right - 28.0f;
        if (hx1 - hx0 >= 20.0f) {
            D2D1_RECT_F lip = D2D1::RectF(std::floor(hx0), std::floor(r.bottom - 6.0f + shift),
                                          std::floor(hx1), std::floor(r.bottom - 3.0f + shift));
            DrawThinBevel(rt, lip, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.35f), D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.32f));
        }
    } else if (handleStyle == HandleStyle::ChromePull && width >= 115.0f) {
        // Unmistakable miniature metallic filing-cabinet drawer pull handle!
        float pullW = std::min(32.0f, width * 0.22f);
        float px0 = std::floor(r.right - 28.0f - pullW - 6.0f + shift);
        float py0 = std::floor(midY - 3.5f);
        D2D1_RECT_F recess = D2D1::RectF(px0 - 2.0f, py0 - 1.0f, px0 + pullW + 2.0f, py0 + 8.0f);
        FillSolid(rt, recess, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.28f));
        DrawThinBevel(rt, recess, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.45f), D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.25f));

        D2D1_RECT_F bar = D2D1::RectF(px0, py0 + 1.0f, px0 + pullW, py0 + 6.0f);
        auto pullGrad = MakeVertGradient(rt, bar.top, bar.bottom,
            ColorFromRgb(theme.handleLight), ColorFromRgb(theme.handleMid));
        if (pullGrad) rt->FillRectangle(bar, pullGrad.get());
        DrawThinBevel(rt, bar, ColorFromRgb(theme.handleLight), ColorFromRgb(theme.handleDark));
    }

    // Drawer icon on the right (16x16 DIPs, faithful to SmartCenter 97 p. 6-1!)
    float iconSize = 16.0f;
    D2D1_RECT_F iconR = D2D1::RectF(
        std::floor(r.right - iconSize - 6.0f + shift),
        std::floor(midY - iconSize * 0.5f),
        std::floor(r.right - 6.0f + shift),
        std::floor(midY + iconSize * 0.5f));
    DrawRetroIcon(rt, iconR, iconId);

    // Drawer title label on the left with crisp 1px drop shadow
    float textRight = iconR.left - 4.0f;
    if (handleStyle == HandleStyle::ChromePull && width >= 115.0f) {
        textRight -= std::min(38.0f, width * 0.24f);
    }
    D2D1_RECT_F textR = D2D1::RectF(r.left + 8.0f + shift, r.top + 1.0f + shift,
                                    std::max(r.left + 24.0f, textRight), r.bottom - 1.0f + shift);
    DrawTextShadowed(rt, title, D2DContext::Instance().FontUi(),
                     textR, ColorFromRgb(theme.drawerFaceText), ColorFromRgb(theme.drawerFaceTextShadow));

    rt->SetAntialiasMode(prev);
}

OpenCapHitRects DrawOpenDrawerCap(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                                  const ThemePalette& theme, bool bottomDocked,
                                  int hoveredBtn, int pressedBtn) {
    OpenCapHitRects hits{};
    auto prev = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    // Recessed metallic top cap of an open drawer (matches explore.pdf p. 6-2 & Wikimedia PNG!)
    FillSolid(rt, r, ColorFromRgb(theme.openCapBg));
    DrawThinBevel(rt, r, ColorFromRgb(theme.openCapDark), ColorFromRgb(theme.openCapLight));

    // Inner recessed metallic channel strip
    D2D1_RECT_F inner = D2D1::RectF(r.left + 2.0f, r.top + 2.0f, r.right - 2.0f, r.bottom - 2.0f);
    auto grad = MakeVertGradient(rt, inner.top, inner.bottom,
        AdjustBrightness(ColorFromRgb(theme.openCapBg), 0.08f),
        AdjustBrightness(ColorFromRgb(theme.openCapBg), -0.06f));
    if (grad) rt->FillRectangle(inner, grad.get());

    float btnH = std::max(14.0f, (r.bottom - r.top) - 6.0f);
    float btnY = std::floor((r.top + r.bottom - btnH) * 0.5f);

    // Left [≡] Drawer menu button (authentic SmartCenter 97 drawer menu glyph!)
    hits.menuBtn = D2D1::RectF(r.left + 4.0f, btnY, r.left + 4.0f + btnH + 2.0f, btnY + btnH);
    DrawClassicButton(rt, hits.menuBtn, theme, pressedBtn == 1, hoveredBtn == 1);
    auto ink = MakeBrush(rt, ColorFromRgb(0x20242C));
    if (ink) {
        float s = (pressedBtn == 1) ? 1.0f : 0.0f;
        float lx0 = hits.menuBtn.left + 4.0f + s;
        float lx1 = hits.menuBtn.right - 4.0f + s;
        float my = std::floor((hits.menuBtn.top + hits.menuBtn.bottom) * 0.5f) + s;
        rt->FillRectangle(D2D1::RectF(lx0, my - 4.0f, lx1, my - 2.5f), ink.get());
        rt->FillRectangle(D2D1::RectF(lx0, my - 1.0f, lx1, my + 0.5f), ink.get());
        rt->FillRectangle(D2D1::RectF(lx0, my + 2.0f, lx1, my + 3.5f), ink.get());
    }

    // Subtle ridged metal grip lines across center of cap
    auto grooveDark = MakeBrush(rt, ColorFromRgb(theme.openCapDark));
    auto grooveLight = MakeBrush(rt, ColorFromRgb(theme.openCapLight));
    float gx0 = hits.menuBtn.right + 8.0f;
    float gx1 = r.right - (btnH * 2.0f + 16.0f);
    if (gx1 - gx0 > 12.0f && grooveDark && grooveLight) {
        float cy = std::floor((r.top + r.bottom) * 0.5f);
        rt->FillRectangle(D2D1::RectF(gx0, cy - 2.0f, gx1, cy - 1.0f), grooveDark.get());
        rt->FillRectangle(D2D1::RectF(gx0, cy - 1.0f, gx1, cy), grooveLight.get());
        rt->FillRectangle(D2D1::RectF(gx0, cy + 1.0f, gx1, cy + 2.0f), grooveDark.get());
        rt->FillRectangle(D2D1::RectF(gx0, cy + 2.0f, gx1, cy + 3.0f), grooveLight.get());
    }

    // Right close button (▲ when top-docked, ▼ when bottom-docked)
    hits.closeBtn = D2D1::RectF(r.right - 4.0f - btnH, btnY, r.right - 4.0f, btnY + btnH);
    DrawClassicButton(rt, hits.closeBtn, theme, pressedBtn == 3, hoveredBtn == 3);

    // Right wider/reset-width toggle button (◄►)
    hits.widerBtn = D2D1::RectF(hits.closeBtn.left - 2.0f - btnH, btnY, hits.closeBtn.left - 2.0f, btnY + btnH);
    DrawClassicButton(rt, hits.widerBtn, theme, pressedBtn == 2, hoveredBtn == 2);

    // Draw crisp pixel triangles on widerBtn and closeBtn
    if (ink) {
        // Wider button: tiny ◄► double chevron
        {
            float s = (pressedBtn == 2) ? 1.0f : 0.0f;
            float cx = std::floor((hits.widerBtn.left + hits.widerBtn.right) * 0.5f) + s;
            float cy = std::floor((hits.widerBtn.top + hits.widerBtn.bottom) * 0.5f) + s;
            // Left arrow
            rt->FillRectangle(D2D1::RectF(cx - 5.0f, cy, cx - 4.0f, cy + 1.0f), ink.get());
            rt->FillRectangle(D2D1::RectF(cx - 4.0f, cy - 1.0f, cx - 3.0f, cy + 2.0f), ink.get());
            rt->FillRectangle(D2D1::RectF(cx - 3.0f, cy - 2.0f, cx - 2.0f, cy + 3.0f), ink.get());
            // Right arrow
            rt->FillRectangle(D2D1::RectF(cx + 2.0f, cy - 2.0f, cx + 3.0f, cy + 3.0f), ink.get());
            rt->FillRectangle(D2D1::RectF(cx + 3.0f, cy - 1.0f, cx + 4.0f, cy + 2.0f), ink.get());
            rt->FillRectangle(D2D1::RectF(cx + 4.0f, cy, cx + 5.0f, cy + 1.0f), ink.get());
        }
        // Close drawer arrow (points toward bar: up if top-docked, down if bottom-docked)
        {
            float s = (pressedBtn == 3) ? 1.0f : 0.0f;
            float cx = std::floor((hits.closeBtn.left + hits.closeBtn.right) * 0.5f) + s;
            float cy = std::floor((hits.closeBtn.top + hits.closeBtn.bottom) * 0.5f) + s;
            for (int row = 0; row < 4; ++row) {
                float y = bottomDocked ? (cy - 2.0f + row) : (cy + 2.0f - row);
                float half = static_cast<float>(3 - row);
                rt->FillRectangle(D2D1::RectF(cx - half, y, cx + half + 1.0f, y + 1.0f), ink.get());
            }
        }
    }

    rt->SetAntialiasMode(prev);
    return hits;
}

void DrawCarouselArrowButton(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                             const ThemePalette& theme, bool rightArrow,
                             bool enabled, bool hovered, bool pressed) {
    auto prev = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    DrawClassicButton(rt, r, theme, pressed && enabled, hovered && enabled);

    float s = (pressed && enabled) ? 1.0f : 0.0f;
    auto fg = MakeBrush(rt, enabled ? ColorFromRgb(0x181C22) : ColorFromRgb(0x888C94));
    auto hi = MakeBrush(rt, ColorFromRgb(0xFFFFFF));

    float cx = std::floor((r.left + r.right) * 0.5f) + s;
    float cy = std::floor((r.top + r.bottom) * 0.5f) + s;

    // Faithful SmartCenter 97 carousel button: [◄ |||] and [||| ►] (explore.pdf p. 6-1!)
    if (fg) {
        if (!rightArrow) {
            // Left arrow on left, 3 tiny vertical ribs on right
            for (int i = 0; i < 4; ++i) {
                float x = cx - 6.0f + i;
                rt->FillRectangle(D2D1::RectF(x, cy - i, x + 1.0f, cy + i + 1.0f), fg.get());
            }
            for (int b = 0; b < 3; ++b) {
                float bx = cx + 1.0f + b * 2.0f;
                rt->FillRectangle(D2D1::RectF(bx, cy - 3.0f, bx + 1.0f, cy + 4.0f), fg.get());
                if (!enabled && hi) {
                    rt->FillRectangle(D2D1::RectF(bx + 1.0f, cy - 2.0f, bx + 2.0f, cy + 5.0f), hi.get());
                }
            }
        } else {
            // 3 tiny vertical ribs on left, right arrow on right
            for (int b = 0; b < 3; ++b) {
                float bx = cx - 6.0f + b * 2.0f;
                rt->FillRectangle(D2D1::RectF(bx, cy - 3.0f, bx + 1.0f, cy + 4.0f), fg.get());
            }
            for (int i = 0; i < 4; ++i) {
                float x = cx + 6.0f - i;
                rt->FillRectangle(D2D1::RectF(x, cy - i, x + 1.0f, cy + i + 1.0f), fg.get());
            }
        }
    }

    rt->SetAntialiasMode(prev);
}

void DrawFolderTab(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                   uint32_t tabRgb, const std::wstring& name, const std::wstring& iconId,
                   bool isActive, bool hovered) {
    auto* factory = D2DContext::Instance().D2DFactory();
    if (!factory) return;

    D2D1_COLOR_F base = ColorFromRgb(tabRgb);
    if (hovered) base = AdjustBrightness(base, 0.08f);
    D2D1_COLOR_F topC = AdjustBrightness(base, isActive ? 0.10f : 0.05f);
    D2D1_COLOR_F botC = AdjustBrightness(base, isActive ? -0.05f : -0.10f);
    D2D1_COLOR_F hiC  = AdjustBrightness(base, 0.28f);
    D2D1_COLOR_F shC  = AdjustBrightness(base, -0.32f);

    // Classic angled hanging file folder tab polygon (faithful to Exploring SmartSuite 97 pp. 3-4, 6-2!)
    // Top flat section -> angled shoulder down -> short right tab shelf -> bottom edge
    float h = r.bottom - r.top;
    float shoulderTopX = std::max(r.left + 40.0f, r.right - 22.0f);
    float shoulderBotX = std::max(shoulderTopX + 8.0f, r.right - 10.0f);
    float shelfY = r.top + std::min(8.0f, h * 0.42f);

    // Paint subtle backing edge in the cutaway notch so stacked folders read like physical layered folders
    FillSolid(rt, D2D1::RectF(shoulderTopX - 2.0f, r.top, r.right, shelfY + 1.0f), ColorFromRgb(0xC2C6CE));

    wil::com_ptr<ID2D1PathGeometry> geom;
    if (SUCCEEDED(factory->CreatePathGeometry(geom.put()))) {
        wil::com_ptr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(geom->Open(sink.put()))) {
            sink->BeginFigure(D2D1::Point2F(r.left, r.bottom), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(r.left, r.top + 1.0f));
            sink->AddLine(D2D1::Point2F(r.left + 2.0f, r.top));
            sink->AddLine(D2D1::Point2F(shoulderTopX, r.top));
            sink->AddLine(D2D1::Point2F(shoulderBotX, shelfY));
            sink->AddLine(D2D1::Point2F(r.right, shelfY));
            sink->AddLine(D2D1::Point2F(r.right, r.bottom));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
        }
        auto prevAA = rt->GetAntialiasMode();
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        auto grad = MakeVertGradient(rt, r.top, r.bottom, topC, botC);
        if (grad) rt->FillGeometry(geom.get(), grad.get());

        // Crisp highlight along top & angled shoulder
        auto hiBrush = MakeBrush(rt, hiC);
        auto shBrush = MakeBrush(rt, shC);
        if (hiBrush) {
            rt->DrawLine(D2D1::Point2F(r.left + 1.0f, r.top + 0.5f), D2D1::Point2F(shoulderTopX, r.top + 0.5f), hiBrush.get(), 1.0f);
            rt->DrawLine(D2D1::Point2F(shoulderTopX, r.top + 0.5f), D2D1::Point2F(shoulderBotX, shelfY + 0.5f), hiBrush.get(), 1.0f);
            rt->DrawLine(D2D1::Point2F(shoulderBotX, shelfY + 0.5f), D2D1::Point2F(r.right, shelfY + 0.5f), hiBrush.get(), 1.0f);
            rt->DrawLine(D2D1::Point2F(r.left + 0.5f, r.top + 1.0f), D2D1::Point2F(r.left + 0.5f, r.bottom), hiBrush.get(), 1.0f);
        }
        if (shBrush) {
            rt->DrawLine(D2D1::Point2F(r.left, r.bottom - 0.5f), D2D1::Point2F(r.right, r.bottom - 0.5f), shBrush.get(), 1.0f);
            rt->DrawLine(D2D1::Point2F(r.right - 0.5f, shelfY), D2D1::Point2F(r.right - 0.5f, r.bottom), shBrush.get(), 1.0f);
        }
        rt->SetAntialiasMode(prevAA);
    }

    // Small 14x14 icon on left of folder tab
    float iconSize = 14.0f;
    float midY = (r.top + r.bottom) * 0.5f;
    D2D1_RECT_F iconR = D2D1::RectF(r.left + 5.0f, std::floor(midY - iconSize * 0.5f),
                                    r.left + 5.0f + iconSize, std::floor(midY + iconSize * 0.5f));
    DrawRetroIcon(rt, iconR, iconId);

    // Tab title in crisp white with dark 1px shadow
    D2D1_RECT_F textR = D2D1::RectF(iconR.right + 4.0f, r.top + 1.0f, shoulderTopX - 2.0f, r.bottom - 1.0f);
    DrawTextShadowed(rt, name,
                     isActive ? D2DContext::Instance().FontUiBold() : D2DContext::Instance().FontUi(),
                     textR, ColorFromRgb(0xFFFFFF), D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.55f));
}

void DrawCheckbox(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, bool checked, bool hovered) {
    auto prev = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    FillSolid(rt, r, ColorFromRgb(hovered ? 0xFFFFFF : 0xFBFBFB));
    DrawBevel(rt, r,
        ColorFromRgb(0xFFFFFF), ColorFromRgb(0x404040),
        ColorFromRgb(0xDFDFDF), ColorFromRgb(0x808080),
        true);

    if (checked) {
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        auto checkBrush = MakeBrush(rt, ColorFromRgb(0x165E2A));
        if (checkBrush) {
            float w = r.right - r.left;
            float h = r.bottom - r.top;
            D2D1_POINT_2F p1 = D2D1::Point2F(r.left + w * 0.22f, r.top + h * 0.52f);
            D2D1_POINT_2F p2 = D2D1::Point2F(r.left + w * 0.43f, r.top + h * 0.74f);
            D2D1_POINT_2F p3 = D2D1::Point2F(r.left + w * 0.80f, r.top + h * 0.25f);
            rt->DrawLine(p1, p2, checkBrush.get(), 2.0f);
            rt->DrawLine(p2, p3, checkBrush.get(), 2.0f);
        }
    }

    rt->SetAntialiasMode(prev);
}

void DrawRetroIcon(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, const std::wstring& iconId) {
    auto prev = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    float w = r.right - r.left;
    float h = r.bottom - r.top;
    float x = r.left;
    float y = r.top;

    auto stroke = MakeBrush(rt, ColorFromRgb(0x1C2026));

    if (iconId == L"calendar") {
        // Classic tear-off "10" desk calendar icon (faithful to explore.pdf p. 6-1!)
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        D2D1_RECT_F body = D2D1::RectF(x + 1.0f, y + 1.0f, x + w - 1.0f, y + h - 1.0f);
        FillSolid(rt, body, ColorFromRgb(0xFFFFFF));
        FillSolid(rt, D2D1::RectF(body.left, body.top, body.right, body.top + h * 0.28f), ColorFromRgb(0xB82424));
        if (stroke) rt->DrawRectangle(body, stroke.get(), 1.0f);
        // Tiny crisp day number inside mini desk calendar icon
        auto txtB = MakeBrush(rt, ColorFromRgb(0x181818));
        if (txtB) {
            D2D1_RECT_F tr = D2D1::RectF(body.left, body.top + h * 0.25f, body.right, body.bottom - 0.5f);
            rt->DrawTextW(L"10", 2, D2DContext::Instance().FontTinyBold(), tr, txtB.get());
        }
    } else if (iconId == L"reminders") {
        // Classic bold gold/yellow checkmark over mini note (faithful to explore.pdf p. 6-1 & Wikimedia PNG!)
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        D2D1_RECT_F pad = D2D1::RectF(x + 1.0f, y + 2.0f, x + w - 3.0f, y + h - 1.0f);
        FillSolid(rt, pad, ColorFromRgb(0xFFF6A0));
        if (stroke) rt->DrawRectangle(pad, stroke.get(), 1.0f);
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        auto chkShadow = MakeBrush(rt, ColorFromRgb(0x183A18));
        auto chk = MakeBrush(rt, ColorFromRgb(0x2EA83E));
        D2D1_POINT_2F p1 = D2D1::Point2F(x + w * 0.20f, y + h * 0.52f);
        D2D1_POINT_2F p2 = D2D1::Point2F(x + w * 0.45f, y + h * 0.78f);
        D2D1_POINT_2F p3 = D2D1::Point2F(x + w * 0.90f, y + h * 0.16f);
        if (chkShadow) {
            rt->DrawLine(D2D1::Point2F(p1.x, p1.y + 1.0f), D2D1::Point2F(p2.x, p2.y + 1.0f), chkShadow.get(), 2.6f);
            rt->DrawLine(D2D1::Point2F(p2.x, p2.y + 1.0f), D2D1::Point2F(p3.x, p3.y + 1.0f), chkShadow.get(), 2.6f);
        }
        if (chk) {
            rt->DrawLine(p1, p2, chk.get(), 2.0f);
            rt->DrawLine(p2, p3, chk.get(), 2.0f);
        }
    } else if (iconId == L"addresses") {
        // Classic rolodex / address card icon (explore.pdf p. 6-1!)
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        D2D1_RECT_F card = D2D1::RectF(x + 1.0f, y + 3.0f, x + w - 1.0f, y + h - 2.0f);
        FillSolid(rt, D2D1::RectF(x + 3.0f, y + 1.0f, x + w * 0.55f, y + 4.0f), ColorFromRgb(0xE8D8A0));
        FillSolid(rt, card, ColorFromRgb(0xFAF6E6));
        if (stroke) rt->DrawRectangle(card, stroke.get(), 1.0f);
        // Tiny person silhouette + address lines
        auto accent = MakeBrush(rt, ColorFromRgb(0x285A9E));
        auto lines = MakeBrush(rt, ColorFromRgb(0x666A70));
        if (accent) rt->FillRectangle(D2D1::RectF(x + 3.0f, y + 5.0f, x + 6.0f, y + 9.0f), accent.get());
        if (lines) {
            rt->FillRectangle(D2D1::RectF(x + 8.0f, y + 5.5f, x + w - 3.0f, y + 6.5f), lines.get());
            rt->FillRectangle(D2D1::RectF(x + 8.0f, y + 8.0f, x + w - 3.0f, y + 9.0f), lines.get());
            rt->FillRectangle(D2D1::RectF(x + 3.0f, y + 10.5f, x + w - 4.0f, y + 11.5f), lines.get());
        }
    } else if (iconId == L"globe") {
        // Classic blue-and-green 90s Internet globe!
        D2D1_ELLIPSE el = D2D1::Ellipse(D2D1::Point2F(x + w * 0.5f, y + h * 0.5f), w * 0.43f, h * 0.43f);
        auto sea = MakeBrush(rt, ColorFromRgb(0x2E78C8));
        auto land = MakeBrush(rt, ColorFromRgb(0x4CB050));
        if (sea) rt->FillEllipse(el, sea.get());
        if (land) {
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + w * 0.40f, y + h * 0.42f), w * 0.18f, h * 0.22f), land.get());
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + w * 0.66f, y + h * 0.60f), w * 0.14f, h * 0.15f), land.get());
        }
        if (stroke) rt->DrawEllipse(el, stroke.get(), 1.0f);
    } else if (iconId == L"apps") {
        // Classic SmartSuite geometric tiles icon (colorful 4-tile jewel mosaic!)
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        float half = std::floor((w - 4.0f) * 0.5f);
        D2D1_RECT_F q1 = D2D1::RectF(x + 1.0f, y + 1.0f, x + 1.0f + half, y + 1.0f + half);
        D2D1_RECT_F q2 = D2D1::RectF(x + 2.0f + half, y + 1.0f, x + w - 1.0f, y + 1.0f + half);
        D2D1_RECT_F q3 = D2D1::RectF(x + 1.0f, y + 2.0f + half, x + 1.0f + half, y + h - 1.0f);
        D2D1_RECT_F q4 = D2D1::RectF(x + 2.0f + half, y + 2.0f + half, x + w - 1.0f, y + h - 1.0f);
        FillSolid(rt, q1, ColorFromRgb(0xE0A82E)); // Lotus gold
        FillSolid(rt, q2, ColorFromRgb(0x2E74B5)); // Blue
        FillSolid(rt, q3, ColorFromRgb(0xC83E3E)); // Crimson
        FillSolid(rt, q4, ColorFromRgb(0x2E8B57)); // Green
        if (stroke) {
            rt->DrawRectangle(q1, stroke.get(), 0.8f);
            rt->DrawRectangle(q2, stroke.get(), 0.8f);
            rt->DrawRectangle(q3, stroke.get(), 0.8f);
            rt->DrawRectangle(q4, stroke.get(), 0.8f);
        }
    } else if (iconId == L"docs") {
        // Classic dog-eared white document page with text lines
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        D2D1_RECT_F doc = D2D1::RectF(x + 2.0f, y + 1.0f, x + w - 2.0f, y + h - 1.0f);
        FillSolid(rt, doc, ColorFromRgb(0xFFFFFF));
        if (stroke) rt->DrawRectangle(doc, stroke.get(), 1.0f);
        auto ln = MakeBrush(rt, ColorFromRgb(0x3B5B8A));
        if (ln) {
            rt->FillRectangle(D2D1::RectF(doc.left + 2.0f, doc.top + 3.0f, doc.right - 3.0f, doc.top + 4.0f), ln.get());
            rt->FillRectangle(D2D1::RectF(doc.left + 2.0f, doc.top + 6.0f, doc.right - 2.0f, doc.top + 7.0f), ln.get());
            rt->FillRectangle(D2D1::RectF(doc.left + 2.0f, doc.top + 9.0f, doc.right - 4.0f, doc.top + 10.0f), ln.get());
        }
    } else if (iconId == L"star") {
        // Warm golden 5-point favorite star
        auto* factory = D2DContext::Instance().D2DFactory();
        wil::com_ptr<ID2D1PathGeometry> geom;
        if (factory && SUCCEEDED(factory->CreatePathGeometry(geom.put()))) {
            wil::com_ptr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(geom->Open(sink.put()))) {
                float cx = x + w * 0.5f, cy = y + h * 0.52f;
                float rOut = w * 0.44f, rIn = w * 0.20f;
                for (int i = 0; i < 10; ++i) {
                    float ang = -1.5707963f + static_cast<float>(i) * 0.6283185f;
                    float rad = (i % 2 == 0) ? rOut : rIn;
                    D2D1_POINT_2F pt = D2D1::Point2F(cx + std::cos(ang) * rad, cy + std::sin(ang) * rad);
                    if (i == 0) sink->BeginFigure(pt, D2D1_FIGURE_BEGIN_FILLED);
                    else sink->AddLine(pt);
                }
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
            }
            auto gold = MakeBrush(rt, ColorFromRgb(0xF6C93E));
            if (gold) rt->FillGeometry(geom.get(), gold.get());
            if (stroke) rt->DrawGeometry(geom.get(), stroke.get(), 1.0f);
        }
    } else {
        // Classic golden-yellow 90s manila file folder icon
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        D2D1_RECT_F tab = D2D1::RectF(x + 1.0f, y + 2.0f, x + w * 0.48f, y + 5.0f);
        D2D1_RECT_F body = D2D1::RectF(x + 1.0f, y + 4.0f, x + w - 1.0f, y + h - 2.0f);
        FillSolid(rt, tab, ColorFromRgb(0xE8B93A));
        FillSolid(rt, body, ColorFromRgb(0xF7D560));
        FillSolid(rt, D2D1::RectF(body.left + 1.0f, body.top + 1.0f, body.right - 1.0f, body.top + 2.0f), ColorFromRgb(0xFFF3B8));
        if (stroke) {
            rt->DrawRectangle(tab, stroke.get(), 1.0f);
            rt->DrawRectangle(body, stroke.get(), 1.0f);
        }
    }

    rt->SetAntialiasMode(prev);
}

void DrawSunButton(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, bool hovered, bool pressed) {
    // Classic SmartCenter Calendar sunrise triangle button (explore.pdf p. 6-7 & Wikimedia PNG!)
    auto* factory = D2DContext::Instance().D2DFactory();
    if (!factory) return;

    auto prev = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    float s = pressed ? 1.0f : 0.0f;
    float cx = (r.left + r.right) * 0.5f + s;
    float topY = r.top + 2.0f + s;
    float botY = r.bottom - 2.0f + s;

    wil::com_ptr<ID2D1PathGeometry> tri;
    if (SUCCEEDED(factory->CreatePathGeometry(tri.put()))) {
        wil::com_ptr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(tri->Open(sink.put()))) {
            sink->BeginFigure(D2D1::Point2F(cx, topY), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(r.right - 1.0f + s, botY));
            sink->AddLine(D2D1::Point2F(r.left + 1.0f + s, botY));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
        }
        auto sky = MakeBrush(rt, ColorFromRgb(hovered ? 0x244B8A : 0x163366));
        auto border = MakeBrush(rt, ColorFromRgb(0x0B1933));
        if (sky) rt->FillGeometry(tri.get(), sky.get());
        if (border) rt->DrawGeometry(tri.get(), border.get(), 1.0f);
    }

    // Golden sun disc + tiny rays peeking from bottom of triangle
    auto sun = MakeBrush(rt, ColorFromRgb(0xFFD840));
    if (sun) {
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, botY - 4.0f), 4.0f, 4.0f), sun.get());
        rt->DrawLine(D2D1::Point2F(cx, botY - 11.0f), D2D1::Point2F(cx, botY - 9.0f), sun.get(), 1.2f);
        rt->DrawLine(D2D1::Point2F(cx - 5.0f, botY - 8.0f), D2D1::Point2F(cx - 3.5f, botY - 6.5f), sun.get(), 1.2f);
        rt->DrawLine(D2D1::Point2F(cx + 5.0f, botY - 8.0f), D2D1::Point2F(cx + 3.5f, botY - 6.5f), sun.get(), 1.2f);
    }
    rt->SetAntialiasMode(prev);
}

void DrawMoonButton(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, bool hovered, bool pressed) {
    // Classic SmartCenter Calendar crescent moon downward triangle button (explore.pdf p. 6-7!)
    auto* factory = D2DContext::Instance().D2DFactory();
    if (!factory) return;

    auto prev = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    float s = pressed ? 1.0f : 0.0f;
    float cx = (r.left + r.right) * 0.5f + s;
    float topY = r.top + 2.0f + s;
    float botY = r.bottom - 2.0f + s;

    wil::com_ptr<ID2D1PathGeometry> tri;
    if (SUCCEEDED(factory->CreatePathGeometry(tri.put()))) {
        wil::com_ptr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(tri->Open(sink.put()))) {
            sink->BeginFigure(D2D1::Point2F(r.left + 1.0f + s, topY), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(r.right - 1.0f + s, topY));
            sink->AddLine(D2D1::Point2F(cx, botY));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
        }
        auto night = MakeBrush(rt, ColorFromRgb(hovered ? 0x262B40 : 0x151826));
        auto border = MakeBrush(rt, ColorFromRgb(0x080A12));
        if (night) rt->FillGeometry(tri.get(), night.get());
        if (border) rt->DrawGeometry(tri.get(), border.get(), 1.0f);
    }

    // Pale crescent moon
    auto moon = MakeBrush(rt, ColorFromRgb(0xF5F2C8));
    auto cut = MakeBrush(rt, ColorFromRgb(hovered ? 0x262B40 : 0x151826));
    if (moon && cut) {
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 1.0f, topY + 6.0f), 4.2f, 4.2f), moon.get());
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 1.5f, topY + 5.0f), 3.6f, 3.6f), cut.get());
    }
    rt->SetAntialiasMode(prev);
}

void DrawRidgedBarsGrip(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, bool hovered, bool pressed) {
    // Classic SmartCenter Calendar ridged vertical bars [||||||] to toggle 1..7 days (explore.pdf p. 6-7!)
    auto prev = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    D2D1_COLOR_F bg = ColorFromRgb(hovered ? 0xE2DFD7 : 0xD4D0C8);
    if (pressed) bg = AdjustBrightness(bg, -0.06f);
    FillSolid(rt, r, bg);
    DrawBevel(rt, r,
        ColorFromRgb(0xFFFFFF), ColorFromRgb(0x303030),
        ColorFromRgb(0xE8E6E0), ColorFromRgb(0x808080),
        pressed);

    auto dark = MakeBrush(rt, ColorFromRgb(0x4E5056));
    auto light = MakeBrush(rt, ColorFromRgb(0xFFFFFF));
    float s = pressed ? 1.0f : 0.0f;
    if (dark && light) {
        for (float x = r.left + 5.0f; x < r.right - 5.0f; x += 4.0f) {
            rt->FillRectangle(D2D1::RectF(x + s, r.top + 4.0f + s, x + 1.0f + s, r.bottom - 4.0f + s), dark.get());
            rt->FillRectangle(D2D1::RectF(x + 1.0f + s, r.top + 4.0f + s, x + 2.0f + s, r.bottom - 4.0f + s), light.get());
        }
    }
    rt->SetAntialiasMode(prev);
}

void DrawTearOffDateCard(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                         const std::wstring& weekday, int dayNum, const std::wstring& monthShort,
                         bool hovered, bool pressed) {
    // Iconic white tear-off desk calendar page with tack holes, crisp shadow, and bold red day numeral!
    auto prev = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    float s = pressed ? 1.0f : 0.0f;
    // Crisp 2px classic shadow
    FillSolid(rt, D2D1::RectF(r.left + 2.0f, r.top + 2.0f, r.right + 2.0f, r.bottom + 2.0f),
              D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.35f));

    D2D1_RECT_F card = D2D1::RectF(r.left + s, r.top + s, r.right + s, r.bottom + s);
    FillSolid(rt, card, ColorFromRgb(hovered ? 0xFFFDF2 : 0xFFFFFF));
    DrawThinBevel(rt, card, ColorFromRgb(0xE0E0E0), ColorFromRgb(0x383838));

    // Tiny spiral/tack pin holes at top corners (visible on explore.pdf p. 6-7!)
    auto hole = MakeBrush(rt, ColorFromRgb(0x5A6666));
    if (hole) {
        rt->FillRectangle(D2D1::RectF(card.left + 4.0f, card.top + 3.0f, card.left + 7.0f, card.top + 6.0f), hole.get());
        rt->FillRectangle(D2D1::RectF(card.right - 7.0f, card.top + 3.0f, card.right - 4.0f, card.top + 6.0f), hole.get());
    }

    auto blackB = MakeBrush(rt, ColorFromRgb(0x181818));
    auto redB = MakeBrush(rt, ColorFromRgb(0xC81E1E));
    float h = card.bottom - card.top;

    // Weekday (top)
    if (blackB) {
        D2D1_RECT_F wdR = D2D1::RectF(card.left + 2.0f, card.top + 2.0f, card.right - 2.0f, card.top + h * 0.30f);
        rt->DrawTextW(weekday.c_str(), static_cast<UINT32>(weekday.size()),
                      D2DContext::Instance().FontSmallBold(), wdR, blackB.get());
    }
    // Red bold day number (middle)
    if (redB) {
        std::wstring dayStr = std::to_wstring(dayNum);
        D2D1_RECT_F numR = D2D1::RectF(card.left, card.top + h * 0.23f, card.right, card.top + h * 0.76f);
        rt->DrawTextW(dayStr.c_str(), static_cast<UINT32>(dayStr.size()),
                      D2DContext::Instance().FontCalNum(), numR, redB.get());
    }
    // Month abbreviation (bottom)
    if (blackB) {
        D2D1_RECT_F moR = D2D1::RectF(card.left + 2.0f, card.top + h * 0.70f, card.right - 2.0f, card.bottom - 1.0f);
        rt->DrawTextW(monthShort.c_str(), static_cast<UINT32>(monthShort.size()),
                      D2DContext::Instance().FontSmallBold(), moR, blackB.get());
    }

    rt->SetAntialiasMode(prev);
}

} // namespace sc::retro
