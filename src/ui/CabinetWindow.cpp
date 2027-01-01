#include "ui/CabinetWindow.h"
#include "app/App.h"
#include "ui/D2DContext.h"
#include "ui/Theme.h"
#include "core/WinUtil.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>

namespace sc {

namespace {
constexpr const wchar_t* kCabinetClassName = L"SmartCenterCabinetBarClass";

bool EnsureCabinetClassRegistered(HINSTANCE hInst) {
    static bool reg = false;
    if (reg) return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = CabinetWindow::StaticWndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kCabinetClassName;
    reg = (RegisterClassExW(&wc) != 0);
    return reg;
}

bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}
} // namespace

CabinetWindow::CabinetWindow(App& app)
    : app_(app) {}

CabinetWindow::~CabinetWindow() {
    Destroy();
}

bool CabinetWindow::Create(bool disableAppBar) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!EnsureCabinetClassRegistered(hInst)) return false;

    MonitorInfoEx mon = (app_.Settings().monitorDevice == kMonitorSpanAll)
        ? FindMonitorByDevice(L"")
        : FindMonitorByDevice(app_.Settings().monitorDevice);
    dpi_ = mon.dpi;
    int barHPx = DipToPx(kBarHeightDip, dpi_);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kCabinetClassName,
        L"SmartCenter",
        WS_POPUP | WS_CLIPCHILDREN,
        mon.bounds.left, mon.bounds.top,
        mon.bounds.right - mon.bounds.left, barHPx,
        nullptr, nullptr, hInst, this);
    if (!hwnd_) return false;

    dpi_ = GetWindowDpiSafe(hwnd_);
    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");
    appBar_.Register(hwnd_, disableAppBar);
    autoHideExpanded_ = !app_.Settings().autoHide;

    ApplySettingsAndLayout();
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd_);

    SetTimer(hwnd_, kAutoHideTimerId, 200, nullptr);
    return true;
}

void CabinetWindow::Destroy() {
    rt_.reset();
    if (hwnd_ && IsWindow(hwnd_)) {
        KillTimer(hwnd_, kAutoHideTimerId);
    }
    appBar_.Unregister();
    if (hwnd_ && IsWindow(hwnd_)) {
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

void CabinetWindow::ApplySettingsAndLayout() {
    if (!hwnd_ || inApplyLayout_) return;
    inApplyLayout_ = true;
    const auto& s = app_.Settings();
    MonitorInfoEx mon = (s.monitorDevice == kMonitorSpanAll)
        ? FindMonitorByDevice(L"")
        : FindMonitorByDevice(s.monitorDevice);
    dpi_ = mon.dpi;
    int barHPx = DipToPx(kBarHeightDip, dpi_);
    int collapsedHPx = std::max(3, DipToPx(4, dpi_));

    if (!s.autoHide) {
        autoHideExpanded_ = true;
    }

    appBar_.ApplyDockLayout(s.dockEdge, s.monitorDevice, barHPx, collapsedHPx, s.autoHide, autoHideExpanded_);

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    if (rt_) {
        rt_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
        rt_->Resize(D2D1::SizeU(std::max<UINT>(1, rc.right - rc.left), std::max<UINT>(1, rc.bottom - rc.top)));
    }
    ComputeLayout(PxToDipF(rc.right - rc.left, dpi_), PxToDipF(rc.bottom - rc.top, dpi_));
    app_.RepositionAllOpenDrawers();
    Invalidate();
    inApplyLayout_ = false;
}

bool CabinetWindow::IsAutoHideCollapsed() const {
    return app_.Settings().autoHide && !autoHideExpanded_;
}

void CabinetWindow::Invalidate() {
    if (hwnd_ && IsWindow(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CabinetWindow::EnsureRenderTarget() {
    if (rt_ || !hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    rt_ = D2DContext::Instance().CreateHwndRenderTarget(
        hwnd_,
        static_cast<UINT>(std::max<LONG>(1, rc.right - rc.left)),
        static_cast<UINT>(std::max<LONG>(1, rc.bottom - rc.top)),
        dpi_);
}

void CabinetWindow::RelayoutSlots() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    ComputeLayout(static_cast<float>(PxToDip(rc.right - rc.left, dpi_)),
                  static_cast<float>(PxToDip(rc.bottom - rc.top, dpi_)));
    app_.RepositionAllOpenDrawers();
    Invalidate();
}

void CabinetWindow::ComputeLayout(float wDip, float hDip) {
    slots_.clear();

    float padY = 2.0f;
    float menuW = std::clamp(static_cast<float>(app_.Settings().cabinetLabel.size()) * 7.6f + 30.0f, 64.0f, 134.0f);
    menuBtnRect_ = D2D1::RectF(3.0f, padY, 3.0f + menuW, hDip - padY);

    float arrowW = 24.0f;
    rightArrowRect_ = D2D1::RectF(wDip - 3.0f - arrowW, padY, wDip - 3.0f, hDip - padY);
    leftArrowRect_  = D2D1::RectF(rightArrowRect_.left - 2.0f - arrowW, padY, rightArrowRect_.left - 2.0f, hDip - padY);

    float drawersLeft = menuBtnRect_.right + 4.0f;
    float drawersRight = leftArrowRect_.left - 4.0f;
    float availW = std::max(60.0f, drawersRight - drawersLeft);

    const auto& drawers = app_.Drawers();
    int total = static_cast<int>(drawers.size());
    scrollOffset_ = std::clamp(scrollOffset_, 0, std::max(0, total - 1));

    float x = drawersLeft;
    int shown = 0;
    for (int i = scrollOffset_; i < total; ++i) {
        float slotW = static_cast<float>(app_.GetDrawerDisplayWidthDip(drawers[static_cast<size_t>(i)].id));
        if (shown > 0 && x + std::min(slotW, 120.0f) > drawersRight) {
            break;
        }
        float rightEdge = std::min(drawersRight, x + slotW);
        SlotLayout sl;
        sl.drawerId = drawers[static_cast<size_t>(i)].id;
        sl.rect = D2D1::RectF(std::floor(x), padY, std::floor(rightEdge), hDip - padY);
        sl.isOpen = app_.IsDrawerOpen(sl.drawerId);
        slots_.push_back(sl);
        ++shown;
        x = rightEdge + 3.0f;
        if (x + 60.0f > drawersRight) break;
    }
    visibleSlots_ = std::max(1, shown);
    (void)availW;
}

bool CabinetWindow::GetDrawerSlotScreenRect(int64_t drawerId, RECT& outRectPx) const {
    if (!hwnd_) return false;
    RECT winRc{};
    GetWindowRect(hwnd_, &winRc);
    for (const auto& sl : slots_) {
        if (sl.drawerId == drawerId) {
            outRectPx.left   = winRc.left + DipToPx(static_cast<int>(sl.rect.left), dpi_);
            outRectPx.right  = winRc.left + DipToPx(static_cast<int>(sl.rect.right), dpi_);
            outRectPx.top    = winRc.top;
            outRectPx.bottom = winRc.bottom;
            return true;
        }
    }
    return false;
}

void CabinetWindow::EnsureDrawerVisible(int64_t drawerId) {
    const auto& drawers = app_.Drawers();
    for (int i = 0; i < static_cast<int>(drawers.size()); ++i) {
        if (drawers[static_cast<size_t>(i)].id == drawerId) {
            if (i < scrollOffset_) scrollOffset_ = i;
            else if (i >= scrollOffset_ + visibleSlots_) scrollOffset_ = std::max(0, i - visibleSlots_ + 1);
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            ComputeLayout(static_cast<float>(PxToDip(rc.right - rc.left, dpi_)),
                          static_cast<float>(PxToDip(rc.bottom - rc.top, dpi_)));
            app_.RepositionAllOpenDrawers();
            Invalidate();
            break;
        }
    }
}

void CabinetWindow::Paint() {
    EnsureRenderTarget();
    if (!rt_) return;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float wDip = static_cast<float>(PxToDip(rc.right - rc.left, dpi_));
    float hDip = static_cast<float>(PxToDip(rc.bottom - rc.top, dpi_));
    const auto& s = app_.Settings();
    const auto& theme = GetThemePalette(s.theme);

    rt_->BeginDraw();
    rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    // Collapsed auto-hide tactile trigger strip along screen edge
    if (IsAutoHideCollapsed()) {
        rt_->Clear(ColorFromRgb(theme.drawerFaceMid));
        retro::DrawThinBevel(rt_.get(), D2D1::RectF(0, 0, wDip, hDip),
                             ColorFromRgb(theme.drawerBevelLight), ColorFromRgb(theme.drawerBevelDark));
        if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) rt_.reset();
        return;
    }

    ComputeLayout(wDip, hDip);

    // Cabinet bar housing with authentic 90s top highlight & bottom frame shadow
    rt_->Clear(ColorFromRgb(theme.barBg));
    retro::DrawThinBevel(rt_.get(), D2D1::RectF(0, 0, wDip, hDip),
                         ColorFromRgb(theme.barTopHighlight), ColorFromRgb(theme.barBottomShadow));

    // Left jet-black Lotus / SmartCenter command button
    retro::DrawCabinetMenuButton(rt_.get(), menuBtnRect_, theme, s.cabinetLabel, pressMenuBtn_, hoverMenuBtn_);

    // Drawers across the bar
    const auto& drawers = app_.Drawers();
    for (auto& sl : slots_) {
        const DrawerModel* dm = nullptr;
        for (const auto& d : drawers) {
            if (d.id == sl.drawerId) { dm = &d; break; }
        }
        if (!dm) continue;

        if (sl.isOpen) {
            int hovBtn = (hoverDrawerId_ == sl.drawerId) ? hoverCapSubBtn_ : 0;
            int prsBtn = (pressDrawerId_ == sl.drawerId) ? pressCapSubBtn_ : 0;
            sl.capHits = retro::DrawOpenDrawerCap(rt_.get(), sl.rect, theme, s.dockEdge == DockEdge::Bottom, hovBtn, prsBtn);
        } else {
            bool hov = (hoverDrawerId_ == sl.drawerId);
            bool prs = (pressDrawerId_ == sl.drawerId);
            retro::DrawDrawerFace(rt_.get(), sl.rect, theme, s.handleStyle,
                                  dm->name, dm->iconId, dm->colorOverride, hov, prs);
        }
    }

    // Right ridged carousel scroll arrows: [◄ |||] [||| ►]
    bool canLeft = scrollOffset_ > 0;
    bool canRight = (scrollOffset_ + visibleSlots_) < static_cast<int>(drawers.size());
    retro::DrawCarouselArrowButton(rt_.get(), leftArrowRect_, theme, false, canLeft, hoverLeftArrow_, pressLeftArrow_);
    retro::DrawCarouselArrowButton(rt_.get(), rightArrowRect_, theme, true, canRight, hoverRightArrow_, pressRightArrow_);

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        rt_.reset();
    }
}

void CabinetWindow::ShowCabinetMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1001, L"Cabinet Properties...");
    AppendMenuW(menu, MF_STRING, 1002, L"New Drawer...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 1003, L"Close All Drawers");
    AppendMenuW(menu, MF_STRING, 1004, L"Backup Data Now...");
    AppendMenuW(menu, MF_STRING, 1008, L"Open Backups Folder...");
    AppendMenuW(menu, MF_STRING, 1005, L"Restore from Backup...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 1006, L"About SmartCenter...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 1007, L"Exit");

    RECT barWin{};
    GetWindowRect(hwnd_, &barWin);
    int x = barWin.left + DipToPx(static_cast<int>(menuBtnRect_.left), dpi_);
    int y = (app_.Settings().dockEdge == DockEdge::Top) ? barWin.bottom : barWin.top;
    UINT align = (app_.Settings().dockEdge == DockEdge::Top) ? TPM_TOPALIGN : TPM_BOTTOMALIGN;

    app_.PushModalBlock();
    SetForegroundWindow(hwnd_);
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | align, x, y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    app_.PopModalBlock();

    switch (cmd) {
    case 1001: app_.OpenCabinetPropertiesDialog(); break;
    case 1002: app_.PromptCreateDrawer(); break;
    case 1003: app_.CloseAllDrawers(); break;
    case 1004: app_.RunManualBackup(); break;
    case 1008: app_.OpenBackupsFolder(); break;
    case 1005: app_.RunRestoreBackupDialog(); break;
    case 1006: app_.ShowAbout(); break;
    case 1007: app_.RequestExit(); break;
    default: break;
    }
}

void CabinetWindow::ExpandAutoHide() {
    if (!app_.Settings().autoHide) return;
    lastPointerInsideTick_ = GetTickCount();
    if (!autoHideExpanded_) {
        autoHideExpanded_ = true;
        ApplySettingsAndLayout();
    }
}

void CabinetWindow::CheckAutoHideTimer() {
    if (!app_.Settings().autoHide) return;

    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;

    RECT barRc{};
    GetWindowRect(hwnd_, &barRc);
    // Small proximity zone near bar
    RECT hotRc = barRc;
    InflateRect(&hotRc, 2, 6);
    bool overBar = PtInRect(&hotRc, cursor) != FALSE;

    if (overBar || app_.HasAnyOpenDrawer() || app_.IsModalOrMenuActive()) {
        lastPointerInsideTick_ = GetTickCount();
        if (!autoHideExpanded_) {
            autoHideExpanded_ = true;
            ApplySettingsAndLayout();
        }
    } else if (autoHideExpanded_) {
        if (GetTickCount() - lastPointerInsideTick_ > 650) {
            autoHideExpanded_ = false;
            ApplySettingsAndLayout();
        }
    }
}

LRESULT CALLBACK CabinetWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    CabinetWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<CabinetWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<CabinetWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CabinetWindow::WndProc(UINT msg, WPARAM wp, LPARAM lp) {
    if (taskbarCreatedMsg_ != 0 && msg == taskbarCreatedMsg_) {
        appBar_.OnTaskbarCreated();
        ApplySettingsAndLayout();
        return 0;
    }
    if (msg == kMsgDeferredCleanup) {
        app_.ProcessDeferredCleanups();
        return 0;
    }
    if (msg == AppBarManager::kAppBarCallbackMsg) {
        bool fsActive = false;
        bool needRelayout = appBar_.HandleCallbackMessage(wp, lp, fsActive);
        if (wp == ABN_FULLSCREENAPP) {
            app_.OnFullScreenStateChanged(fsActive);
        }
        if (needRelayout) {
            ApplySettingsAndLayout();
        }
        return 0;
    }

    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd_, &ps);
        Paint();
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_ACTIVATE:
        appBar_.OnActivate(LOWORD(wp) != WA_INACTIVE);
        return 0;
    case WM_WINDOWPOSCHANGED:
        appBar_.OnWindowPosChanged();
        return DefWindowProcW(hwnd_, msg, wp, lp);
    case WM_DISPLAYCHANGE:
        ApplySettingsAndLayout();
        return 0;
    case WM_SETTINGCHANGE:
        if (wp == SPI_SETWORKAREA) {
            ApplySettingsAndLayout();
        }
        return 0;
    case WM_ENDSESSION:
        if (wp) {
            appBar_.Unregister();
        }
        return 0;
    case WM_DPICHANGED:
        dpi_ = HIWORD(wp);
        ApplySettingsAndLayout();
        return 0;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        pressDrawerId_ = 0;
        pressCapSubBtn_ = 0;
        pressMenuBtn_ = false;
        pressLeftArrow_ = false;
        pressRightArrow_ = false;
        Invalidate();
        return 0;
    case WM_TIMER:
        if (wp == kAutoHideTimerId) {
            CheckAutoHideTimer();
            return 0;
        }
        break;
    case WM_MOUSEMOVE: {
        if (!trackingMouse_) {
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
            TrackMouseEvent(&tme);
            trackingMouse_ = true;
        }
        if (IsAutoHideCollapsed()) {
            ExpandAutoHide();
            return 0;
        }
        float xDip = static_cast<float>(PxToDip(GET_X_LPARAM(lp), dpi_));
        float yDip = static_cast<float>(PxToDip(GET_Y_LPARAM(lp), dpi_));

        bool hm = PtInRectF(menuBtnRect_, xDip, yDip);
        bool hl = PtInRectF(leftArrowRect_, xDip, yDip);
        bool hr = PtInRectF(rightArrowRect_, xDip, yDip);
        int64_t hd = 0;
        int hSub = 0;
        for (const auto& sl : slots_) {
            if (PtInRectF(sl.rect, xDip, yDip)) {
                hd = sl.drawerId;
                if (sl.isOpen) {
                    if (PtInRectF(sl.capHits.menuBtn, xDip, yDip)) hSub = 1;
                    else if (PtInRectF(sl.capHits.widerBtn, xDip, yDip)) hSub = 2;
                    else if (PtInRectF(sl.capHits.closeBtn, xDip, yDip)) hSub = 3;
                }
                break;
            }
        }
        if (hm != hoverMenuBtn_ || hl != hoverLeftArrow_ || hr != hoverRightArrow_ ||
            hd != hoverDrawerId_ || hSub != hoverCapSubBtn_) {
            hoverMenuBtn_ = hm;
            hoverLeftArrow_ = hl;
            hoverRightArrow_ = hr;
            hoverDrawerId_ = hd;
            hoverCapSubBtn_ = hSub;
            Invalidate();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        trackingMouse_ = false;
        hoverMenuBtn_ = false;
        hoverLeftArrow_ = false;
        hoverRightArrow_ = false;
        hoverDrawerId_ = 0;
        hoverCapSubBtn_ = 0;
        Invalidate();
        return 0;
    case WM_LBUTTONDOWN: {
        if (IsAutoHideCollapsed()) {
            ExpandAutoHide();
            return 0;
        }
        float xDip = static_cast<float>(PxToDip(GET_X_LPARAM(lp), dpi_));
        float yDip = static_cast<float>(PxToDip(GET_Y_LPARAM(lp), dpi_));

        if (PtInRectF(menuBtnRect_, xDip, yDip)) {
            pressMenuBtn_ = true;
            Invalidate();
            ShowCabinetMenu();
            pressMenuBtn_ = false;
            Invalidate();
            return 0;
        }
        if (PtInRectF(leftArrowRect_, xDip, yDip)) {
            if (scrollOffset_ > 0) {
                --scrollOffset_;
                RECT rc{}; GetClientRect(hwnd_, &rc);
                ComputeLayout(static_cast<float>(PxToDip(rc.right - rc.left, dpi_)),
                              static_cast<float>(PxToDip(rc.bottom - rc.top, dpi_)));
                app_.RepositionAllOpenDrawers();
                Invalidate();
            }
            return 0;
        }
        if (PtInRectF(rightArrowRect_, xDip, yDip)) {
            int maxOffset = std::max(0, static_cast<int>(app_.Drawers().size()) - visibleSlots_);
            if (scrollOffset_ < maxOffset) {
                ++scrollOffset_;
                RECT rc{}; GetClientRect(hwnd_, &rc);
                ComputeLayout(static_cast<float>(PxToDip(rc.right - rc.left, dpi_)),
                              static_cast<float>(PxToDip(rc.bottom - rc.top, dpi_)));
                app_.RepositionAllOpenDrawers();
                Invalidate();
            }
            return 0;
        }

        for (const auto& sl : slots_) {
            if (PtInRectF(sl.rect, xDip, yDip)) {
                pressDrawerId_ = sl.drawerId;
                pressCapSubBtn_ = 0;
                if (sl.isOpen) {
                    if (PtInRectF(sl.capHits.menuBtn, xDip, yDip)) pressCapSubBtn_ = 1;
                    else if (PtInRectF(sl.capHits.widerBtn, xDip, yDip)) pressCapSubBtn_ = 2;
                    else if (PtInRectF(sl.capHits.closeBtn, xDip, yDip)) pressCapSubBtn_ = 3;
                }
                SetCapture(hwnd_);
                Invalidate();
                return 0;
            }
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (pressDrawerId_ != 0) {
            int64_t targetId = pressDrawerId_;
            int targetSub = pressCapSubBtn_;
            pressDrawerId_ = 0;
            pressCapSubBtn_ = 0;
            ReleaseCapture();
            Invalidate();

            float xDip = PxToDipF(GET_X_LPARAM(lp), dpi_);
            float yDip = PxToDipF(GET_Y_LPARAM(lp), dpi_);
            for (const auto& sl : slots_) {
                if (sl.drawerId == targetId && PtInRectF(sl.rect, xDip, yDip)) {
                    if (!sl.isOpen) {
                        app_.ToggleDrawerOpen(targetId);
                    } else if (targetSub == 1 && PtInRectF(sl.capHits.menuBtn, xDip, yDip)) {
                        POINT scr{};
                        GetCursorPos(&scr);
                        app_.ShowDrawerContextMenu(targetId, scr);
                    } else if (targetSub == 2 && PtInRectF(sl.capHits.widerBtn, xDip, yDip)) {
                        app_.ToggleDrawerWider(targetId);
                    } else if (targetSub == 3 && PtInRectF(sl.capHits.closeBtn, xDip, yDip)) {
                        app_.ToggleDrawerOpen(targetId);
                    } else if (targetSub == 0) {
                        app_.ToggleDrawerOpen(targetId);
                    }
                    break;
                }
            }
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        float xDip = static_cast<float>(PxToDip(pt.x, dpi_));
        float yDip = static_cast<float>(PxToDip(pt.y, dpi_));
        POINT scr = pt;
        ClientToScreen(hwnd_, &scr);

        for (const auto& sl : slots_) {
            if (PtInRectF(sl.rect, xDip, yDip)) {
                app_.ShowDrawerContextMenu(sl.drawerId, scr);
                return 0;
            }
        }
        ShowCabinetMenu();
        return 0;
    }
    case WM_CLOSE:
        app_.RequestExit();
        return 0;
    case WM_DESTROY:
        appBar_.Unregister();
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        hwnd_ = nullptr;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace sc
