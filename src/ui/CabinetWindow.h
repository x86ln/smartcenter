#pragma once
#include "core/Models.h"
#include "ui/AppBar.h"
#include "ui/RetroDraw.h"
#include <windows.h>
#include <d2d1.h>
#include <wil/com.h>
#include <vector>

namespace sc {

class App;

// The iconic docked horizontal SmartCenter filing-cabinet bar along the top or bottom
// edge of the desktop (faithful to Exploring SmartSuite 97, Chapter 6!).
class CabinetWindow {
public:
    static constexpr int kBarHeightDip = 28;
    static constexpr UINT kMsgDeferredCleanup = WM_APP + 220;

    explicit CabinetWindow(App& app);
    ~CabinetWindow();

    CabinetWindow(const CabinetWindow&) = delete;
    CabinetWindow& operator=(const CabinetWindow&) = delete;

    bool Create(bool disableAppBar);
    void Destroy();

    HWND Hwnd() const { return hwnd_; }
    UINT Dpi() const { return dpi_; }
    RECT BarRectPx() const { return appBar_.CurrentBarRect(); }

    void ApplySettingsAndLayout();
    void RelayoutSlots();
    void Invalidate();

    // Returns the screen-pixel rect of a drawer's slot in the cabinet bar (used to anchor DrawerWindow)
    bool GetDrawerSlotScreenRect(int64_t drawerId, RECT& outRectPx) const;

    // Ensures a drawer is scrolled into the visible carousel window
    void EnsureDrawerVisible(int64_t drawerId);

    // Auto-hide hover checks
    bool IsAutoHideCollapsed() const;

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

private:
    LRESULT WndProc(UINT msg, WPARAM wp, LPARAM lp);

    struct SlotLayout {
        int64_t drawerId = 0;
        D2D1_RECT_F rect{};
        bool isOpen = false;
        retro::OpenCapHitRects capHits{};
    };

    void EnsureRenderTarget();
    void ComputeLayout(float wDip, float hDip);
    void Paint();
    void ShowCabinetMenu();
    void CheckAutoHideTimer();
    void ExpandAutoHide();

    App& app_;
    AppBarManager appBar_;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    wil::com_ptr<ID2D1HwndRenderTarget> rt_;

    int scrollOffset_ = 0; // First visible drawer index in carousel
    int visibleSlots_ = 1;

    D2D1_RECT_F menuBtnRect_{};
    D2D1_RECT_F leftArrowRect_{};
    D2D1_RECT_F rightArrowRect_{};
    std::vector<SlotLayout> slots_;

    // Hover & press feedback
    bool trackingMouse_ = false;
    bool hoverMenuBtn_ = false;
    bool pressMenuBtn_ = false;
    bool hoverLeftArrow_ = false;
    bool pressLeftArrow_ = false;
    bool hoverRightArrow_ = false;
    bool pressRightArrow_ = false;
    int64_t hoverDrawerId_ = 0;
    int hoverCapSubBtn_ = 0; // 1=menu, 2=wider, 3=close
    int64_t pressDrawerId_ = 0;
    int pressCapSubBtn_ = 0;

    // Auto-hide state
    static constexpr UINT_PTR kAutoHideTimerId = 11;
    UINT taskbarCreatedMsg_ = 0;
    bool inApplyLayout_ = false;
    bool autoHideExpanded_ = true;
    DWORD lastPointerInsideTick_ = 0;
};

} // namespace sc
