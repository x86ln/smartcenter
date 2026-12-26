#include "ui/Theme.h"

namespace sc {

static const std::vector<ThemePalette>& BuildThemes() {
    static const std::vector<ThemePalette> kThemes = {
        // 0. Classic Slate (Lotus SmartSuite 97 iconic brushed pewter-slate steel!)
        ThemePalette{
            ThemeId::ClassicSlate,
            L"Classic Slate (1997)",
            0xB8BDC6, 0xEAEDF2, 0x4B515C,
            0x798AA2, 0x62738C, 0x4E5E76,
            0x899BB4, 0x5B6D88,
            0xFFFFFF, 0x1E2633, 0xBAC8DC, 0x293342,
            0xC8CBD1, 0xF0F2F5, 0x676B75,
            0xAEB3BC, 0x737882, 0x363A42,
            0x262930, 0x101217, 0xFFF7D6, 0xE6BD4C,
            true, false,
            0xF0F4FA, 0xA8B4C6, 0x323C4A,
            0xD4D0C8, 0xFFFFFF, 0x808080, 0x404040, 0x0A246A, 0xFFFFFF
        },
        // 1. Millennium Cobalt (matching Wikimedia SmartCenter 9.8 royal cobalt!)
        ThemePalette{
            ThemeId::MillenniumCobalt,
            L"Millennium Cobalt",
            0xC4C8D0, 0xF2F4F8, 0x404B66,
            0x4D80C9, 0x3666B0, 0x264D8F,
            0x5E91DA, 0x315DA6,
            0xFFFFFF, 0x102347, 0x99BEF0, 0x163163,
            0xCED1D8, 0xF5F6FA, 0x686D78,
            0xB4B8C2, 0x707582, 0x2F3646,
            0x1E2534, 0x0C101A, 0xFFF4C4, 0xF0C445,
            true, false,
            0xEEF5FF, 0x9CB8DF, 0x1C3461,
            0xD4D0C8, 0xFFFFFF, 0x808080, 0x404040, 0x0A246A, 0xFFFFFF
        },
        // 2. Warm Putty (Classic 90s beige desk organizer)
        ThemePalette{
            ThemeId::WarmPutty,
            L"Warm Office Putty",
            0xC7C0B2, 0xEFECE4, 0x5C5549,
            0xAFA695, 0x988F7D, 0x807766,
            0xBEB5A4, 0x8D8472,
            0xFFFFFF, 0x383228, 0xDFD9CC, 0x4C463B,
            0xD2CCC0, 0xF5F2EB, 0x7A7366,
            0xBEB7A8, 0x857E70, 0x443F37,
            0x2E2A24, 0x181511, 0xFFF8E0, 0xDFB44D,
            true, false,
            0xFAF4E4, 0xC9BC9E, 0x554B38,
            0xD4D0C8, 0xFFFFFF, 0x808080, 0x404040, 0x0A246A, 0xFFFFFF
        },
        // 3. Forest Sage (Deep 90s Lotus emerald-teal cabinet)
        ThemePalette{
            ThemeId::ForestSage,
            L"Lotus Forest Teal",
            0xAEBDB9, 0xE2ECE9, 0x2F4742,
            0x3E7B74, 0x2D645E, 0x214D48,
            0x4C8C84, 0x2A5E58,
            0xFFFFFF, 0x102825, 0x8CBFB9, 0x13322E,
            0xC2CFCB, 0xECF2F0, 0x566D68,
            0xA2B5B0, 0x5D736E, 0x253835,
            0x1A2E2B, 0x0C1816, 0xFFF6D4, 0xE8C252,
            true, false,
            0xEBF6F4, 0x9BBAB5, 0x1C3B37,
            0xD4D0C8, 0xFFFFFF, 0x808080, 0x404040, 0x0A246A, 0xFFFFFF
        },
        // 4. Burled Oak (Executive woodgrain filing cabinet)
        ThemePalette{
            ThemeId::BurledOak,
            L"Executive Oak",
            0xA88E72, 0xDEC9B0, 0x4A3420,
            0x8E633D, 0x764E2D, 0x5E3C20,
            0x9F724A, 0x6C4727,
            0xFFF6E5, 0x2B180A, 0xC9A079, 0x3A2310,
            0xC4AE95, 0xEFE1D0, 0x6A5038,
            0x9B7F62, 0x664D36, 0x352518,
            0x2B1D12, 0x160E08, 0xFFEBB8, 0xE5B54A,
            false, true,
            0xFFF0C4, 0xD2A858, 0x583E16,
            0xD4D0C8, 0xFFFFFF, 0x808080, 0x404040, 0x0A246A, 0xFFFFFF
        }
    };
    return kThemes;
}

const ThemePalette& GetThemePalette(ThemeId id) {
    const auto& themes = BuildThemes();
    int idx = static_cast<int>(id);
    if (idx < 0 || idx >= static_cast<int>(themes.size())) idx = 0;
    return themes[static_cast<size_t>(idx)];
}

std::vector<ThemePalette> GetAllThemes() {
    return BuildThemes();
}

const std::vector<NamedColor>& GetFolderTabColors() {
    static const std::vector<NamedColor> kColors = {
        { L"Lotus Teal",      0x007B7B },
        { L"Royal Purple",    0x6B2D7B },
        { L"Classic Navy",    0x1B3E7A },
        { L"Crimson Red",     0xA62639 },
        { L"Forest Green",    0x226F54 },
        { L"Deep Burgundy",   0x7A2444 },
        { L"Warm Ochre",      0x99631B },
        { L"Steel Blue",      0x3A5A8C },
        { L"Plum Violet",     0x53327A },
        { L"Pine Emerald",    0x2B6A42 },
        { L"Slate Charcoal",  0x4A5260 },
        { L"Russet Copper",   0x8F4324 },
    };
    return kColors;
}

const std::vector<NamedColor>& GetNotePastelColors() {
    static const std::vector<NamedColor> kColors = {
        { L"Canary Yellow",   0xFFF8B0 },
        { L"Soft Cream",      0xFFFDF0 },
        { L"Mint Green",      0xD8F5D0 },
        { L"Sky Blue",        0xD8ECFF },
        { L"Warm Peach",      0xFFE4C8 },
        { L"Soft Lilac",      0xEEDBFF },
    };
    return kColors;
}

const std::vector<std::wstring>& GetAvailableIcons() {
    static const std::vector<std::wstring> kIcons = {
        L"apps",
        L"reminders",
        L"calendar",
        L"addresses",
        L"folder",
        L"docs",
        L"globe",
        L"star",
    };
    return kIcons;
}

} // namespace sc
