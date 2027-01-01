#include "ui/DrawerWindow.h"
#include "ui/ShortcutsView.h"
#include "ui/RemindersView.h"
#include "ui/CalendarView.h"
#include "ui/AddressesView.h"
#include "ui/D2DContext.h"
#include "ui/RetroDraw.h"
#include "ui/Dialogs.h"
#include "app/App.h"
#include "core/WinUtil.h"
#include <shellapi.h>
#include <shellscalingapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>

namespace sc {

namespace {
constexpr const wchar_t* kDrawerClassName = L"SmartCenterDrawerWindowClass";
constexpr float kWallDip = 4.0f;
constexpr float kTabHeightDip = 22.0f;
constexpr float kHandleHeightDip = 24.0f;

bool EnsureDrawerClassRegistered(HINSTANCE hInst) {
    static bool reg = false;
    if (reg) return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = DrawerWindow::StaticWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kDrawerClassName;
    reg = (RegisterClassExW(&wc) != 0);
    return reg;
}

bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}
} // namespace

DrawerWindow::DrawerWindow(App& app, const DrawerModel& model)
    : app_(app), drawer_(model) {}

DrawerWindow::~DrawerWindow() {
    DestroyImmediate();
}

int DrawerWindow::TargetWidthDip() const {
    int pref = activeView_ ? activeView_->PreferredWidthDip() : 0;
    int base = std::clamp(drawer_.widthDip, 176, 520);
    return pref > 0 ? std::clamp(pref, 180, 1080) : base;
}

MonitorInfoEx DrawerWindow::MonitorForSlot() const {
    POINT pt{ (slotRectPx_.left + slotRectPx_.right) / 2, (slotRectPx_.top + slotRectPx_.bottom) / 2 };
    HMONITOR hmon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (hmon) {
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hmon, &mi)) {
            MonitorInfoEx out;
            out.hmon = hmon;
            out.deviceName = mi.szDevice;
            out.bounds = mi.rcMonitor;
            out.workArea = mi.rcWork;
            out.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
            UINT dpiX = 96, dpiY = 96;
            if (SUCCEEDED(GetDpiForMonitor(hmon, MDT_EFFECTIVE_DPI, &dpiX, &dpiY))) out.dpi = dpiX;
            return out;
        }
    }
    return FindMonitorByDevice(app_.Settings().monitorDevice);
}

int DrawerWindow::MaxAvailableHeightPx() const {
    MonitorInfoEx mon = MonitorForSlot();
    int availPx = (dockEdge_ == DockEdge::Top)
        ? (mon.workArea.bottom - slotRectPx_.bottom)
        : (slotRectPx_.top - mon.workArea.top);
    return std::max(DipToPx(160, dpi_), availPx);
}

int DrawerWindow::TargetHeightDip() const {
    if (drawer_.fullHeight) {
        return std::max(190, PxToDip(MaxAvailableHeightPx(), dpi_));
    }
    return std::max(190, drawer_.heightDip);
}

int DrawerWindow::TargetHeightPx() const {
    int maxH = MaxAvailableHeightPx();
    if (drawer_.fullHeight) {
        return maxH;
    }
    return std::clamp(DipToPx(std::max(190, drawer_.heightDip), dpi_), DipToPx(190, dpi_), maxH);
}

bool DrawerWindow::Open(RECT cabinetSlotRectPx, DockEdge dockEdge, bool animate) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!EnsureDrawerClassRegistered(hInst)) return false;

    slotRectPx_ = cabinetSlotRectPx;
    dockEdge_ = dockEdge;

    MonitorInfoEx mon = MonitorForSlot();
    dpi_ = mon.dpi;

    folders_ = app_.DB().LoadFolders(drawer_.id);
    if (!folders_.empty()) {
        bool found = false;
        for (const auto& f : folders_) {
            if (f.id == drawer_.activeFolderId) { found = true; break; }
        }
        if (!found) {
            drawer_.activeFolderId = folders_.front().id;
            app_.DB().UpdateDrawer(drawer_);
        }
    }
    BuildActiveFolderView();

    int fullHPx = TargetHeightPx();
    int startHPx = animate ? DipToPx(32, dpi_) : fullHPx;

    int wPx = std::max<int>(slotRectPx_.right - slotRectPx_.left, DipToPx(TargetWidthDip(), dpi_));
    int xPx = slotRectPx_.left;
    if (xPx + wPx > mon.bounds.right) {
        xPx = std::max<int>(mon.bounds.left, mon.bounds.right - wPx);
    }
    int yPx = (dockEdge_ == DockEdge::Top) ? slotRectPx_.bottom : (slotRectPx_.top - startHPx);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_ACCEPTFILES,
        kDrawerClassName,
        drawer_.name.c_str(),
        WS_POPUP | WS_CLIPCHILDREN,
        xPx, yPx, wPx, startHPx,
        nullptr, nullptr, hInst, this);
    if (!hwnd_) return false;

    dpi_ = GetWindowDpiSafe(hwnd_);
    DragAcceptFiles(hwnd_, TRUE);
    SetTimer(hwnd_, kMinuteTimerId, 60000, nullptr);

    // Reload active view now that hwnd_ exists (so DirWatcher can attach)
    if (activeView_) activeView_->Reload();

    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd_);

    if (animate) {
        animating_ = true;
        animClosing_ = false;
        animStartTick_ = GetTickCount();
        animFromH_ = startHPx;
        animToH_ = TargetHeightPx();
        SetTimer(hwnd_, kAnimTimerId, 15, nullptr);
    } else {
        ApplyCurrentRect(TargetHeightPx());
    }
    return true;
}

void DrawerWindow::Close(bool animate) {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    if (activeView_) activeView_->OnDeactivate();

    if (!animate) {
        ShowWindow(hwnd_, SW_HIDE);
        int64_t id = drawer_.id;
        app_.OnDrawerFinishedClosing(id);
        return;
    }

    RECT rc{};
    GetWindowRect(hwnd_, &rc);
    animating_ = true;
    animClosing_ = true;
    animStartTick_ = GetTickCount();
    animFromH_ = rc.bottom - rc.top;
    animToH_ = DipToPx(24, dpi_);
    SetTimer(hwnd_, kAnimTimerId, 15, nullptr);
}

void DrawerWindow::DestroyImmediate() {
    if (activeView_) {
        activeView_->OnDeactivate();
        activeView_.reset();
    }
    rt_.reset();
    if (hwnd_ && IsWindow(hwnd_)) {
        KillTimer(hwnd_, kAnimTimerId);
        KillTimer(hwnd_, kMinuteTimerId);
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    animating_ = false;
    animClosing_ = false;
}

void DrawerWindow::ApplyCurrentRect(int currentHeightPx) {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    MonitorInfoEx mon = MonitorForSlot();
    int slotW = slotRectPx_.right - slotRectPx_.left;
    int wPx = std::max(slotW, DipToPx(TargetWidthDip(), dpi_));
    int maxAvailH = MaxAvailableHeightPx();
    currentHeightPx = std::clamp(currentHeightPx, DipToPx(24, dpi_), maxAvailH);

    int xPx = slotRectPx_.left;
    if (xPx + wPx > mon.bounds.right) {
        xPx = std::max<int>(mon.bounds.left, mon.bounds.right - wPx);
    }
    int yPx = (dockEdge_ == DockEdge::Top) ? slotRectPx_.bottom : (slotRectPx_.top - currentHeightPx);

    SetWindowPos(hwnd_, HWND_TOPMOST, xPx, yPx, wPx, currentHeightPx, SWP_NOACTIVATE);
}

void DrawerWindow::RepositionToSlot(RECT cabinetSlotRectPx, DockEdge dockEdge) {
    slotRectPx_ = cabinetSlotRectPx;
    dockEdge_ = dockEdge;
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    if (!animating_) {
        ApplyCurrentRect(TargetHeightPx());
    }
    Invalidate();
}

void DrawerWindow::SyncPreferredWidth() {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    app_.OnDrawerWidthChanged(drawer_.id);
    ApplyCurrentRect(TargetHeightPx());
    Invalidate();
}

void DrawerWindow::ToggleWiderWidth() {
    drawer_.widthDip = (drawer_.widthDip < 290) ? 340 : 210;
    app_.DB().UpdateDrawer(drawer_);
    SyncPreferredWidth();
}

void DrawerWindow::UpdateDrawerModel(const DrawerModel& d) {
    drawer_ = d;
    if (hwnd_) {
        SetWindowTextW(hwnd_, drawer_.name.c_str());
        if (!animating_) ApplyCurrentRect(TargetHeightPx());
    }
    Invalidate();
}

void DrawerWindow::UpdateFolderModel(const FolderModel& f) {
    for (auto& existing : folders_) {
        if (existing.id == f.id) {
            existing = f;
            break;
        }
    }
    Invalidate();
}

void DrawerWindow::ReloadFoldersAndContent() {
    folders_ = app_.DB().LoadFolders(drawer_.id);
    if (folders_.empty()) {
        drawer_.activeFolderId = 0;
        activeView_.reset();
    } else {
        bool found = false;
        for (const auto& f : folders_) {
            if (f.id == drawer_.activeFolderId) { found = true; break; }
        }
        if (!found) {
            drawer_.activeFolderId = folders_.front().id;
            app_.DB().UpdateDrawer(drawer_);
        }
        BuildActiveFolderView();
    }
    SyncPreferredWidth();
    Invalidate();
}

void DrawerWindow::ReloadActiveView() {
    if (activeView_) activeView_->Reload();
}

void DrawerWindow::SetActiveFolder(int64_t folderId) {
    if (drawer_.activeFolderId == folderId && activeView_) return;
    if (activeView_) activeView_->OnDeactivate();
    drawer_.activeFolderId = folderId;
    app_.DB().UpdateDrawer(drawer_);
    BuildActiveFolderView();
    SyncPreferredWidth();
    Invalidate();
}

void DrawerWindow::BuildActiveFolderView() {
    if (activeView_) {
        activeView_->OnDeactivate();
        activeView_.reset();
    }
    const FolderModel* activeF = nullptr;
    for (const auto& f : folders_) {
        if (f.id == drawer_.activeFolderId) { activeF = &f; break; }
    }
    if (!activeF) return;

    switch (activeF->type) {
    case FolderType::Shortcuts:
    case FolderType::FileFolder:
        activeView_ = std::make_unique<ShortcutsView>(app_, *this);
        break;
    case FolderType::Reminders:
        activeView_ = std::make_unique<RemindersView>(app_, *this);
        break;
    case FolderType::Calendar:
        activeView_ = std::make_unique<CalendarView>(app_, *this);
        break;
    case FolderType::Addresses:
        activeView_ = std::make_unique<AddressesView>(app_, *this);
        break;
    }
    if (activeView_) {
        activeView_->SetFolder(*activeF);
    }
}

RemindersView* DrawerWindow::GetActiveRemindersView() {
    return dynamic_cast<RemindersView*>(activeView_.get());
}

void DrawerWindow::Invalidate() {
    if (hwnd_ && IsWindow(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void DrawerWindow::EnsureRenderTarget() {
    if (rt_ || !hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    rt_ = D2DContext::Instance().CreateHwndRenderTarget(
        hwnd_,
        static_cast<UINT>(std::max<LONG>(1, rc.right - rc.left)),
        static_cast<UINT>(std::max<LONG>(1, rc.bottom - rc.top)),
        dpi_);
}

void DrawerWindow::ComputeLayout(float wDip, float hDip) {
    tabLayouts_.clear();

    // Traveling drawer handle sits at BOTTOM when top-docked, or TOP when bottom-docked (explore.pdf p. 6-2!)
    float innerTop = 2.0f;
    float innerBot = hDip - 2.0f;

    if (dockEdge_ == DockEdge::Top) {
        handleFaceRect_ = D2D1::RectF(1.0f, std::max(2.0f, hDip - kHandleHeightDip - 1.0f),
                                      wDip - 1.0f, hDip - 1.0f);
        innerBot = handleFaceRect_.top - 2.0f;
    } else {
        handleFaceRect_ = D2D1::RectF(1.0f, 1.0f, wDip - 1.0f, std::min(hDip - 2.0f, 1.0f + kHandleHeightDip));
        innerTop = handleFaceRect_.bottom + 2.0f;
    }

    float leftX = kWallDip;
    float rightX = std::max(leftX + 30.0f, wDip - kWallDip);

    if (folders_.empty()) {
        contentRect_ = D2D1::RectF(leftX, innerTop, rightX, std::max(innerTop + 10.0f, innerBot));
        return;
    }

    int activeIdx = 0;
    for (int i = 0; i < static_cast<int>(folders_.size()); ++i) {
        if (folders_[static_cast<size_t>(i)].id == drawer_.activeFolderId) {
            activeIdx = i;
            break;
        }
    }

    // Folders 0..activeIdx stack cleanly at the TOP of the drawer cavity
    float curTop = innerTop;
    for (int i = 0; i <= activeIdx; ++i) {
        D2D1_RECT_F tr = D2D1::RectF(leftX, curTop, rightX, curTop + kTabHeightDip);
        tabLayouts_.push_back({ folders_[static_cast<size_t>(i)].id, tr, i == activeIdx });
        curTop += kTabHeightDip;
    }

    // Remaining folders (activeIdx+1 .. end) stack neatly at the BOTTOM above the handle
    int belowCount = static_cast<int>(folders_.size()) - 1 - activeIdx;
    float bottomStackTop = std::max(curTop + 40.0f, innerBot - static_cast<float>(belowCount) * kTabHeightDip);
    contentRect_ = D2D1::RectF(leftX, curTop, rightX, bottomStackTop);

    float curBotY = bottomStackTop;
    for (int i = activeIdx + 1; i < static_cast<int>(folders_.size()); ++i) {
        D2D1_RECT_F tr = D2D1::RectF(leftX, curBotY, rightX, curBotY + kTabHeightDip);
        tabLayouts_.push_back({ folders_[static_cast<size_t>(i)].id, tr, false });
        curBotY += kTabHeightDip;
    }
}

void DrawerWindow::Paint() {
    EnsureRenderTarget();
    if (!rt_) return;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float wDip = static_cast<float>(PxToDip(rc.right - rc.left, dpi_));
    float hDip = static_cast<float>(PxToDip(rc.bottom - rc.top, dpi_));
    const auto& theme = GetThemePalette(app_.Settings().theme);

    ComputeLayout(wDip, hDip);

    rt_->BeginDraw();
    rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    // Metallic beveled filing-cabinet drawer body & side walls
    rt_->Clear(ColorFromRgb(theme.drawerWallBg));
    retro::DrawThinBevel(rt_.get(), D2D1::RectF(0, 0, wDip, hDip),
                         ColorFromRgb(theme.openCapLight), ColorFromRgb(theme.drawerBevelDark));
    retro::DrawThinBevel(rt_.get(), D2D1::RectF(1.0f, 1.0f, wDip - 1.0f, hDip - 1.0f),
                         ColorFromRgb(theme.drawerWallBg), ColorFromRgb(theme.drawerWallInner));

    // Inner recessed drawer rails on left & right walls
    retro::FillSolid(rt_.get(), D2D1::RectF(2.0f, 2.0f, kWallDip, hDip - 2.0f), ColorFromRgb(theme.drawerWallInner));
    retro::FillSolid(rt_.get(), D2D1::RectF(wDip - kWallDip, 2.0f, wDip - 2.0f, hDip - 2.0f), ColorFromRgb(theme.openCapLight));

    // Paint active folder content area
    if (contentRect_.bottom - contentRect_.top >= 16.0f) {
        if (activeView_) {
            activeView_->Paint(rt_.get(), contentRect_, dpi_, theme);
        } else {
            retro::FillSolid(rt_.get(), contentRect_, ColorFromRgb(0xEFECE4));
            wil::com_ptr<ID2D1SolidColorBrush> hintB;
            rt_->CreateSolidColorBrush(ColorFromRgb(0x60646E), hintB.put());
            if (hintB) {
                const wchar_t* msg = L"This drawer has no folders yet.\n\nRight-click to add a Folder!";
                rt_->DrawTextW(msg, static_cast<UINT32>(wcslen(msg)), D2DContext::Instance().FontNote(),
                               D2D1::RectF(contentRect_.left + 10.0f, contentRect_.top + 14.0f,
                                           contentRect_.right - 10.0f, contentRect_.bottom - 10.0f),
                               hintB.get());
            }
        }
    }

    // Paint stacked angled hanging file folder tabs!
    for (const auto& tl : tabLayouts_) {
        for (const auto& f : folders_) {
            if (f.id == tl.folderId) {
                retro::DrawFolderTab(rt_.get(), tl.rect, f.tabColor, f.name, f.iconId,
                                     tl.isActive, hoverTabFolderId_ == f.id);
                break;
            }
        }
    }

    // Paint the signature traveling drawer front face / handle! (explore.pdf pp. 3-3, 6-2!)
    retro::DrawDrawerFace(rt_.get(), handleFaceRect_, theme, app_.Settings().handleStyle,
                          drawer_.name, drawer_.iconId, drawer_.colorOverride,
                          hoverHandle_, pressHandle_);

    HRESULT hr = rt_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        rt_.reset();
        if (activeView_) activeView_->InvalidateDeviceResources();
    }
}

void DrawerWindow::TickAnimation() {
    if (!animating_ || !hwnd_) return;
    DWORD elapsed = GetTickCount() - animStartTick_;
    float t = std::min(1.0f, static_cast<float>(elapsed) / static_cast<float>(animDurationMs_));
    // Snappy cubic ease-out
    float ease = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
    int curH = animFromH_ + static_cast<int>(std::round((animToH_ - animFromH_) * ease));
    ApplyCurrentRect(curH);
    Invalidate();

    if (t >= 1.0f) {
        KillTimer(hwnd_, kAnimTimerId);
        animating_ = false;
        if (animClosing_) {
            ShowWindow(hwnd_, SW_HIDE);
            app_.OnDrawerFinishedClosing(drawer_.id);
        }
    }
}

void DrawerWindow::CommitResizeToDb() {
    app_.DB().UpdateDrawer(drawer_);
}

void DrawerWindow::ShowFolderTabContextMenu(int64_t folderId, POINT screenPt) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 3001, L"Folder Properties...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 3002, L"New Folder...");
    AppendMenuW(menu, MF_STRING, 3003, L"Add File Folder...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 3004, L"Move Folder Up");
    AppendMenuW(menu, MF_STRING, 3005, L"Move Folder Down");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 3006, L"Delete Folder...");

    app_.PushModalBlock();
    SetForegroundWindow(hwnd_);
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    app_.PopModalBlock();

    switch (cmd) {
    case 3001: app_.EditFolderProperties(drawer_.id, folderId); break;
    case 3002: app_.PromptCreateFolder(drawer_.id, false); break;
    case 3003: app_.PromptCreateFolder(drawer_.id, true); break;
    case 3004: app_.MoveFolderOrder(drawer_.id, folderId, -1); break;
    case 3005: app_.MoveFolderOrder(drawer_.id, folderId, +1); break;
    case 3006: app_.ConfirmDeleteFolder(drawer_.id, folderId); break;
    default: break;
    }
}

LRESULT CALLBACK DrawerWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    DrawerWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<DrawerWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<DrawerWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT DrawerWindow::WndProc(UINT msg, WPARAM wp, LPARAM lp) {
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
    case WM_SIZE:
        if (rt_) {
            rt_->Resize(D2D1::SizeU(std::max<UINT>(1, LOWORD(lp)), std::max<UINT>(1, HIWORD(lp))));
        }
        Invalidate();
        return 0;
    case WM_TIMER:
        if (wp == kAnimTimerId) {
            TickAnimation();
            return 0;
        }
        if (wp == kMinuteTimerId) {
            if (activeView_) activeView_->OnMinuteTick();
            return 0;
        }
        break;
    case kMsgDirChanged:
        if (activeView_) activeView_->OnDirectoryChanged();
        return 0;
    case WM_DPICHANGED: {
        dpi_ = HIWORD(wp);
        if (rt_) rt_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
        if (activeView_) {
            activeView_->InvalidateDeviceResources();
            activeView_->OnDpiChanged(dpi_);
        }
        SyncPreferredWidth();
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && activeCursor_) {
            SetCursor(activeCursor_);
            return TRUE;
        }
        break;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        if (resizeMode_ != ResizeMode::None) {
            resizeMode_ = ResizeMode::None;
            CommitResizeToDb();
        }
        pressHandle_ = false;
        if (activeView_) activeView_->OnCaptureChanged();
        Invalidate();
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        hwnd_ = nullptr;
        return 0;
    case WM_DROPFILES: {
        HDROP hDrop = reinterpret_cast<HDROP>(wp);
        UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
        std::vector<std::wstring> paths;
        for (UINT i = 0; i < count; ++i) {
            UINT len = DragQueryFileW(hDrop, i, nullptr, 0);
            if (len > 0) {
                std::wstring p(len + 1, L'\0');
                DragQueryFileW(hDrop, i, p.data(), len + 1);
                p.resize(len);
                paths.push_back(std::move(p));
            }
        }
        DragFinish(hDrop);
        if (activeView_ && !paths.empty()) {
            activeView_->OnFilesDropped(paths);
        }
        return 0;
    }
    case WM_COMMAND:
        if (activeView_ && activeView_->OnCommand(wp, lp)) return 0;
        break;
    case WM_MOUSEMOVE: {
        if (!trackingMouse_) {
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
            TrackMouseEvent(&tme);
            trackingMouse_ = true;
        }

        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        float xDip = static_cast<float>(PxToDip(pt.x, dpi_));
        float yDip = static_cast<float>(PxToDip(pt.y, dpi_));

        if (resizeMode_ != ResizeMode::None) {
            POINT scr = pt;
            ClientToScreen(hwnd_, &scr);
            int dxDip = PxToDip(scr.x - resizeStartScreen_.x, dpi_);
            int dyDip = PxToDip(scr.y - resizeStartScreen_.y, dpi_);
            if (resizeMode_ == ResizeMode::RightWidth || resizeMode_ == ResizeMode::Corner) {
                drawer_.widthDip = std::clamp(resizeStartWDip_ + dxDip, 176, 520);
                app_.OnDrawerWidthChanged(drawer_.id);
            }
            if (resizeMode_ == ResizeMode::Height || resizeMode_ == ResizeMode::Corner) {
                int delta = (dockEdge_ == DockEdge::Top) ? dyDip : -dyDip;
                int maxHDip = std::max(190, PxToDip(MaxAvailableHeightPx(), dpi_));
                int newHDip = std::clamp(resizeStartHDip_ + delta, 190, maxHDip);
                drawer_.heightDip = newHDip;
                drawer_.fullHeight = (newHDip >= maxHDip - 6);
            }
            ApplyCurrentRect(TargetHeightPx());
            Invalidate();
            return 0;
        }

        RECT rc{};
        GetClientRect(hwnd_, &rc);
        float wDip = static_cast<float>(PxToDip(rc.right - rc.left, dpi_));
        float hDip = static_cast<float>(PxToDip(rc.bottom - rc.top, dpi_));

        bool nearRight = (xDip >= wDip - 5.0f) && (!activeView_ || activeView_->PreferredWidthDip() == 0);
        bool nearResizeEdge = (dockEdge_ == DockEdge::Top) ? (yDip >= hDip - 4.0f) : (yDip <= 4.0f);
        if (nearRight && nearResizeEdge) {
            activeCursor_ = LoadCursorW(nullptr, dockEdge_ == DockEdge::Top ? IDC_SIZENWSE : IDC_SIZENESW);
        } else if (nearRight) {
            activeCursor_ = LoadCursorW(nullptr, IDC_SIZEWE);
        } else if (nearResizeEdge) {
            activeCursor_ = LoadCursorW(nullptr, IDC_SIZENS);
        } else {
            activeCursor_ = LoadCursorW(nullptr, IDC_ARROW);
        }
        SetCursor(activeCursor_);

        bool hh = PtInRectF(handleFaceRect_, xDip, yDip) && !nearResizeEdge && !nearRight;
        int64_t ht = 0;
        for (const auto& tl : tabLayouts_) {
            if (PtInRectF(tl.rect, xDip, yDip)) { ht = tl.folderId; break; }
        }
        if (hh != hoverHandle_ || ht != hoverTabFolderId_) {
            hoverHandle_ = hh;
            hoverTabFolderId_ = ht;
            Invalidate();
        }
        if (activeView_) activeView_->OnMouseMove(xDip, yDip, wp);
        return 0;
    }
    case WM_MOUSELEAVE:
        trackingMouse_ = false;
        hoverHandle_ = false;
        hoverTabFolderId_ = 0;
        if (activeView_) activeView_->OnMouseLeave();
        Invalidate();
        return 0;
    case WM_LBUTTONDOWN: {
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        float xDip = static_cast<float>(PxToDip(pt.x, dpi_));
        float yDip = static_cast<float>(PxToDip(pt.y, dpi_));

        RECT rc{};
        GetClientRect(hwnd_, &rc);
        float wDip = static_cast<float>(PxToDip(rc.right - rc.left, dpi_));
        float hDip = static_cast<float>(PxToDip(rc.bottom - rc.top, dpi_));

        bool nearRight = (xDip >= wDip - 5.0f) && (!activeView_ || activeView_->PreferredWidthDip() == 0);
        bool nearResizeEdge = (dockEdge_ == DockEdge::Top) ? (yDip >= hDip - 4.0f) : (yDip <= 4.0f);
        if (nearRight || nearResizeEdge) {
            resizeMode_ = (nearRight && nearResizeEdge) ? ResizeMode::Corner
                        : (nearRight ? ResizeMode::RightWidth : ResizeMode::Height);
            POINT scr = pt;
            ClientToScreen(hwnd_, &scr);
            resizeStartScreen_ = scr;
            resizeStartWDip_ = TargetWidthDip();
            resizeStartHDip_ = TargetHeightDip();
            SetCapture(hwnd_);
            return 0;
        }

        // Clicking the traveling drawer front face pushes the drawer shut (explore.pdf p. 6-2!)
        if (PtInRectF(handleFaceRect_, xDip, yDip)) {
            pressHandle_ = true;
            SetCapture(hwnd_);
            Invalidate();
            return 0;
        }

        // Clicking any hanging file folder tab activates that folder!
        for (const auto& tl : tabLayouts_) {
            if (PtInRectF(tl.rect, xDip, yDip)) {
                SetActiveFolder(tl.folderId);
                return 0;
            }
        }

        // Forward to active folder view
        SetFocus(hwnd_);
        if (activeView_ && PtInRectF(contentRect_, xDip, yDip)) {
            activeView_->OnLButtonDown(xDip, yDip, wp);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        float xDip = static_cast<float>(PxToDip(pt.x, dpi_));
        float yDip = static_cast<float>(PxToDip(pt.y, dpi_));

        if (resizeMode_ != ResizeMode::None) {
            resizeMode_ = ResizeMode::None;
            ReleaseCapture();
            CommitResizeToDb();
            return 0;
        }
        if (pressHandle_) {
            pressHandle_ = false;
            ReleaseCapture();
            Invalidate();
            if (PtInRectF(handleFaceRect_, xDip, yDip)) {
                app_.ToggleDrawerOpen(drawer_.id);
            }
            return 0;
        }
        if (activeView_) activeView_->OnLButtonUp(xDip, yDip, wp);
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        float xDip = static_cast<float>(PxToDip(pt.x, dpi_));
        float yDip = static_cast<float>(PxToDip(pt.y, dpi_));
        if (activeView_ && PtInRectF(contentRect_, xDip, yDip)) {
            activeView_->OnLButtonDblClk(xDip, yDip);
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        float xDip = static_cast<float>(PxToDip(pt.x, dpi_));
        float yDip = static_cast<float>(PxToDip(pt.y, dpi_));
        POINT scr = pt;
        ClientToScreen(hwnd_, &scr);

        if (PtInRectF(handleFaceRect_, xDip, yDip)) {
            app_.ShowDrawerContextMenu(drawer_.id, scr);
            return 0;
        }
        for (const auto& tl : tabLayouts_) {
            if (PtInRectF(tl.rect, xDip, yDip)) {
                ShowFolderTabContextMenu(tl.folderId, scr);
                return 0;
            }
        }
        if (activeView_ && PtInRectF(contentRect_, xDip, yDip)) {
            activeView_->OnRButtonUp(xDip, yDip, scr);
            return 0;
        }
        app_.ShowDrawerContextMenu(drawer_.id, scr);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(hwnd_, &pt);
        float xDip = static_cast<float>(PxToDip(pt.x, dpi_));
        float yDip = static_cast<float>(PxToDip(pt.y, dpi_));
        if (activeView_) activeView_->OnMouseWheel(GET_WHEEL_DELTA_WPARAM(wp), xDip, yDip);
        return 0;
    }
    case WM_KEYDOWN:
        if (activeView_ && activeView_->OnKeyDown(wp)) return 0;
        if (wp == VK_ESCAPE) {
            app_.ToggleDrawerOpen(drawer_.id);
            return 0;
        }
        break;
    case WM_CHAR:
        if (activeView_ && activeView_->OnChar(static_cast<wchar_t>(wp))) return 0;
        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace sc
