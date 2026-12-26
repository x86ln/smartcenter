#pragma once
#include "core/Models.h"
#include <d2d1.h>
#include <cstdint>
#include <string>
#include <vector>

namespace sc {

inline D2D1_COLOR_F ColorFromRgb(uint32_t rgb, float alpha = 1.0f) {
    float r = static_cast<float>((rgb >> 16) & 0xFF) / 255.0f;
    float g = static_cast<float>((rgb >> 8) & 0xFF) / 255.0f;
    float b = static_cast<float>(rgb & 0xFF) / 255.0f;
    return D2D1::ColorF(r, g, b, alpha);
}

inline D2D1_COLOR_F AdjustBrightness(D2D1_COLOR_F c, float delta) {
    auto clamp01 = [](float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); };
    return D2D1::ColorF(clamp01(c.r + delta), clamp01(c.g + delta), clamp01(c.b + delta), c.a);
}

struct ThemePalette {
    ThemeId id = ThemeId::ClassicSlate;
    std::wstring displayName;

    // Cabinet bar housing & bevels
    uint32_t barBg = 0xB8BDC6;
    uint32_t barTopHighlight = 0xE6E9EE;
    uint32_t barBottomShadow = 0x525864;

    // Closed / traveling drawer front face
    uint32_t drawerFaceTop = 0x7A8CA5;
    uint32_t drawerFaceMid = 0x62748E;
    uint32_t drawerFaceBot = 0x4E5F78;
    uint32_t drawerFaceHoverTop = 0x899CB6;
    uint32_t drawerFaceHoverBot = 0x5B6E8A;
    uint32_t drawerFaceText = 0xFFFFFF;
    uint32_t drawerFaceTextShadow = 0x222C3A;
    uint32_t drawerBevelLight = 0xB8C7DC;
    uint32_t drawerBevelDark = 0x2B3646;

    // Open drawer cap in top bar + cabinet side walls
    uint32_t openCapBg = 0xC6C8CE;
    uint32_t openCapLight = 0xEFEFF2;
    uint32_t openCapDark = 0x6A6E78;
    uint32_t drawerWallBg = 0xAEB3BC;
    uint32_t drawerWallInner = 0x767B85;
    uint32_t drawerWellDark = 0x3D414A; // Dark recessed well (used behind reminder note cards)

    // Left main command button (classic black/charcoal Lotus-style button)
    uint32_t lotusBtnBgTop = 0x25282E;
    uint32_t lotusBtnBgBot = 0x101216;
    uint32_t lotusBtnText = 0xFFF7D6;
    uint32_t lotusBtnAccent = 0xE8C050;

    // Wood grain / brushed scanline hint
    bool brushedLines = true;
    bool woodGrain = false;

    // Chrome/brass handle colors
    uint32_t handleLight = 0xEDF2F8;
    uint32_t handleMid = 0xA8B4C4;
    uint32_t handleDark = 0x343D4B;

    // Classic Win95 control surfaces
    uint32_t winFace = 0xD4D0C8;
    uint32_t winLight = 0xFFFFFF;
    uint32_t winShadow = 0x808080;
    uint32_t winDarkShadow = 0x404040;
    uint32_t selectionBg = 0x0A246A;
    uint32_t selectionText = 0xFFFFFF;
};

struct NamedColor {
    std::wstring name;
    uint32_t rgb;
};

const ThemePalette& GetThemePalette(ThemeId id);
std::vector<ThemePalette> GetAllThemes();
const std::vector<NamedColor>& GetFolderTabColors();
const std::vector<NamedColor>& GetNotePastelColors();
const std::vector<std::wstring>& GetAvailableIcons();

} // namespace sc
