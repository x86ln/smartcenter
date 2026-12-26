#pragma once
#include "ui/Theme.h"
#include "core/Models.h"
#include <d2d1.h>
#include <dwrite.h>
#include <string>

namespace sc {

namespace retro {

// Crisp pixel-snapped solid fill
void FillSolid(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, D2D1_COLOR_F color);

// Classic Windows 95 / Lotus SmartCenter 3D raised or sunken bevel border
void DrawBevel(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
               D2D1_COLOR_F lightOuter, D2D1_COLOR_F darkOuter,
               D2D1_COLOR_F lightInner, D2D1_COLOR_F darkInner,
               bool sunken = false);

// Single-pixel crisp 3D bevel (light top/left, dark bottom/right)
void DrawThinBevel(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                   D2D1_COLOR_F topLeft, D2D1_COLOR_F bottomRight);

// Classic tactile Win95 push button
void DrawClassicButton(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                       const ThemePalette& theme, bool pressed, bool hovered = false);

// Iconic jet-black/charcoal Lotus/SmartCenter command button on far-left of cabinet bar
void DrawCabinetMenuButton(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                           const ThemePalette& theme, const std::wstring& label,
                           bool pressed, bool hovered);

// Sculpted filing-cabinet drawer front face (used both on closed bar slots and traveling drawer handle!)
void DrawDrawerFace(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                    const ThemePalette& theme, HandleStyle handleStyle,
                    const std::wstring& title, const std::wstring& iconId,
                    uint32_t colorOverride, bool hovered, bool pressed);

// Recessed open-drawer top cap in the cabinet bar (with [≡] menu button and [◄►] [▲] controls)
struct OpenCapHitRects {
    D2D1_RECT_F menuBtn{};
    D2D1_RECT_F widerBtn{};
    D2D1_RECT_F closeBtn{};
};
OpenCapHitRects DrawOpenDrawerCap(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                                  const ThemePalette& theme, bool bottomDocked,
                                  int hoveredBtn, int pressedBtn);

// Authentic ridged cabinet carousel scroll arrows: [◄ |||] and [||| ►]
void DrawCarouselArrowButton(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                             const ThemePalette& theme, bool rightArrow,
                             bool enabled, bool hovered, bool pressed);

// Iconic sloped hanging file folder tab (faithful to Exploring SmartSuite 97 pp. 3-4, 6-2, 6-5!)
void DrawFolderTab(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                   uint32_t tabRgb, const std::wstring& name, const std::wstring& iconId,
                   bool isActive, bool hovered);

// Crisp 3D square checkbox (for Reminders drawer & floating sticky notes)
void DrawCheckbox(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, bool checked, bool hovered);

// Authentic 1997 mini vector icons (16x16 DIPs)
void DrawRetroIcon(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, const std::wstring& iconId);

// Calendar specialty controls (from explore.pdf p. 6-7)
void DrawSunButton(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, bool hovered, bool pressed);
void DrawMoonButton(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, bool hovered, bool pressed);
void DrawRidgedBarsGrip(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, bool hovered, bool pressed);
void DrawTearOffDateCard(ID2D1RenderTarget* rt, const D2D1_RECT_F& r,
                         const std::wstring& weekday, int dayNum, const std::wstring& monthShort,
                         bool hovered, bool pressed);

// Helper to draw text with crisp optional 1px drop shadow
void DrawTextShadowed(ID2D1RenderTarget* rt, const std::wstring& text, IDWriteTextFormat* fmt,
                      const D2D1_RECT_F& r, D2D1_COLOR_F textColor, D2D1_COLOR_F shadowColor);

} // namespace retro
} // namespace sc
