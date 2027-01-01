#include "ui/AppBar.h"
#include <atomic>
#include <array>
#include <algorithm>

namespace sc {

namespace {
constexpr const wchar_t* kSpanHelperClass = L"SmartCenterSpanAppBarHelperClass";

// Lock-free, allocation-free emergency tracking table so CrashCleanupFilter never deadlocks or allocates
constexpr size_t kMaxTrackedAppBars = 16;
std::array<std::atomic<HWND>, kMaxTrackedAppBars> g_trackedHwnds{};

bool EnsureSpanHelperClassRegistered() {
    static bool reg = false;
    if (reg) return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kSpanHelperClass;
    reg = (RegisterClassExW(&wc) != 0);
    return reg;
}

void TrackHwnd(HWND h) {
    if (!h) return;
    for (auto& slot : g_trackedHwnds) {
        if (slot.load(std::memory_order_relaxed) == h) return;
    }
    for (auto& slot : g_trackedHwnds) {
        HWND expected = nullptr;
        if (slot.compare_exchange_strong(expected, h, std::memory_order_acq_rel)) return;
    }
}

void UntrackHwnd(HWND h) {
    if (!h) return;
    for (auto& slot : g_trackedHwnds) {
        HWND expected = h;
        slot.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);
    }
}
} // namespace

AppBarManager::~AppBarManager() {
    Unregister();
}

bool AppBarManager::Register(HWND hwnd, bool disableSystemReservation) {
    Unregister();
    hwnd_ = hwnd;
    disableReservation_ = disableSystemReservation;
    fullScreenActive_ = false;
    if (!hwnd_) return false;
    if (disableReservation_) {
        return true;
    }

    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = hwnd_;
    abd.uCallbackMessage = kAppBarCallbackMsg;
    if (SHAppBarMessage(ABM_NEW, &abd)) {
        registered_ = true;
        TrackHwnd(hwnd_);
        return true;
    }
    return false;
}

void AppBarManager::ClearSpanHelpers() {
    for (auto& h : spanHelpers_) {
        if (h.hwnd) {
            APPBARDATA abd{};
            abd.cbSize = sizeof(abd);
            abd.hWnd = h.hwnd;
            SHAppBarMessage(ABM_REMOVE, &abd);
            UntrackHwnd(h.hwnd);
            if (IsWindow(h.hwnd)) DestroyWindow(h.hwnd);
        }
    }
    spanHelpers_.clear();
}

void AppBarManager::ApplySpanHelperReservations(const std::vector<MonitorInfoEx>& extraMonitors,
                                                DockEdge edge, int barHeightPx) {
    if (extraMonitors.empty()) {
        ClearSpanHelpers();
        return;
    }
    if (!EnsureSpanHelperClassRegistered()) return;

    // Recreate helper windows cleanly if monitor count changed
    if (spanHelpers_.size() != extraMonitors.size()) {
        ClearSpanHelpers();
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        for (size_t i = 0; i < extraMonitors.size(); ++i) {
            HWND h = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kSpanHelperClass, L"",
                                     WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, hInst, nullptr);
            if (!h) continue;
            APPBARDATA abd{};
            abd.cbSize = sizeof(abd);
            abd.hWnd = h;
            abd.uCallbackMessage = kAppBarCallbackMsg;
            if (SHAppBarMessage(ABM_NEW, &abd)) {
                TrackHwnd(h);
                spanHelpers_.push_back({ h, {} });
            } else {
                DestroyWindow(h);
            }
        }
    }

    UINT uEdge = (edge == DockEdge::Top) ? ABE_TOP : ABE_BOTTOM;
    for (size_t i = 0; i < spanHelpers_.size() && i < extraMonitors.size(); ++i) {
        const auto& m = extraMonitors[i];
        APPBARDATA abd{};
        abd.cbSize = sizeof(abd);
        abd.hWnd = spanHelpers_[i].hwnd;
        abd.uEdge = uEdge;
        abd.rc = m.bounds;
        if (edge == DockEdge::Top) abd.rc.bottom = abd.rc.top + barHeightPx;
        else abd.rc.top = abd.rc.bottom - barHeightPx;

        SHAppBarMessage(ABM_QUERYPOS, &abd);
        if (edge == DockEdge::Top) abd.rc.bottom = abd.rc.top + barHeightPx;
        else abd.rc.top = abd.rc.bottom - barHeightPx;

        if (memcmp(&abd.rc, &spanHelpers_[i].reservedRect, sizeof(RECT)) != 0) {
            SHAppBarMessage(ABM_SETPOS, &abd);
            spanHelpers_[i].reservedRect = abd.rc;
        }
    }
}

void AppBarManager::Unregister() {
    ClearSpanHelpers();
    if (registered_ && hwnd_) {
        APPBARDATA abd{};
        abd.cbSize = sizeof(abd);
        abd.hWnd = hwnd_;
        SHAppBarMessage(ABM_REMOVE, &abd);
        UntrackHwnd(hwnd_);
    }
    registered_ = false;
    fullScreenActive_ = false;
    reservedPrimaryRect_ = {};
    hwnd_ = nullptr;
}

void AppBarManager::OnTaskbarCreated() {
    if (!hwnd_ || disableReservation_) return;
    ClearSpanHelpers();
    UntrackHwnd(hwnd_);
    registered_ = false;
    fullScreenActive_ = false;
    reservedPrimaryRect_ = {};
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = hwnd_;
    abd.uCallbackMessage = kAppBarCallbackMsg;
    if (SHAppBarMessage(ABM_NEW, &abd)) {
        registered_ = true;
        TrackHwnd(hwnd_);
    }
}

void AppBarManager::EmergencyCleanupAll() {
    for (auto& slot : g_trackedHwnds) {
        HWND h = slot.exchange(nullptr, std::memory_order_acq_rel);
        if (h) {
            APPBARDATA abd{};
            abd.cbSize = sizeof(abd);
            abd.hWnd = h;
            SHAppBarMessage(ABM_REMOVE, &abd);
        }
    }
}

RECT AppBarManager::ApplyDockLayout(DockEdge edge, const std::wstring& monitorDevice,
                                    int barHeightPx, int collapsedHeightPx,
                                    bool autoHide, bool autoHideExpanded) {
    edge_ = edge;
    bool spanAll = (monitorDevice == kMonitorSpanAll);
    auto allMons = EnumerateMonitors();
    std::sort(allMons.begin(), allMons.end(), [](const MonitorInfoEx& a, const MonitorInfoEx& b) {
        return a.bounds.left < b.bounds.left;
    });

    MonitorInfoEx primaryMon = spanAll ? FindMonitorByDevice(L"") : FindMonitorByDevice(monitorDevice);
    RECT spanBounds = primaryMon.bounds;
    std::vector<MonitorInfoEx> extraMonitors;

    if (spanAll && allMons.size() > 1) {
        spanBounds.left = allMons.front().bounds.left;
        spanBounds.right = allMons.front().bounds.right;
        for (const auto& m : allMons) {
            spanBounds.left = std::min(spanBounds.left, m.bounds.left);
            spanBounds.right = std::max(spanBounds.right, m.bounds.right);
            if (m.hmon != primaryMon.hmon) {
                extraMonitors.push_back(m);
            }
        }
    }
    monitorBounds_ = spanBounds;

    UINT uEdge = (edge == DockEdge::Top) ? ABE_TOP : ABE_BOTTOM;

    // Auto-hide mode: never reserve desktop work area; float over edge or retract to a DPI-scaled trigger strip
    if (autoHide || disableReservation_) {
        ClearSpanHelpers();
        if (registered_) {
            APPBARDATA abd{};
            abd.cbSize = sizeof(abd);
            abd.hWnd = hwnd_;
            SHAppBarMessage(ABM_REMOVE, &abd);
            UntrackHwnd(hwnd_);
            registered_ = false;
            reservedPrimaryRect_ = {};
        }
        fullScreenActive_ = false;

        QUERY_USER_NOTIFICATION_STATE quns = QUNS_ACCEPTS_NOTIFICATIONS;
        bool isFullscreen = SUCCEEDED(SHQueryUserNotificationState(&quns)) &&
                            (quns == QUNS_BUSY || quns == QUNS_RUNNING_D3D_FULL_SCREEN || quns == QUNS_PRESENTATION_MODE);

        int visibleHeight = autoHide ? (autoHideExpanded ? barHeightPx : (collapsedHeightPx > 0 ? collapsedHeightPx : 4)) : barHeightPx;
        RECT rc = spanBounds;
        if (edge == DockEdge::Top) {
            rc.top = primaryMon.bounds.top;
            rc.bottom = rc.top + visibleHeight;
        } else {
            int bottomAnchor = autoHide ? primaryMon.bounds.bottom : primaryMon.workArea.bottom;
            rc.bottom = bottomAnchor;
            rc.top = rc.bottom - visibleHeight;
        }
        currentRect_ = rc;
        if (hwnd_) {
            HWND zOrder = isFullscreen ? HWND_BOTTOM : HWND_TOPMOST;
            SetWindowPos(hwnd_, zOrder, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                         SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
        return currentRect_;
    }

    // Standard docked mode: ensure registered and query/set desktop work area reservation
    if (!registered_ && hwnd_) {
        Register(hwnd_, false);
    }

    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = hwnd_;
    abd.uEdge = uEdge;
    abd.rc = primaryMon.bounds;

    if (edge == DockEdge::Top) {
        abd.rc.bottom = abd.rc.top + barHeightPx;
    } else {
        abd.rc.top = abd.rc.bottom - barHeightPx;
    }

    if (registered_) {
        SHAppBarMessage(ABM_QUERYPOS, &abd);
        if (edge == DockEdge::Top) {
            abd.rc.bottom = abd.rc.top + barHeightPx;
        } else {
            abd.rc.top = abd.rc.bottom - barHeightPx;
        }
        if (memcmp(&abd.rc, &reservedPrimaryRect_, sizeof(RECT)) != 0) {
            SHAppBarMessage(ABM_SETPOS, &abd);
            reservedPrimaryRect_ = abd.rc;
        }
        // Reserve matching work area on every additional monitor when spanning across monitors!
        ApplySpanHelperReservations(extraMonitors, edge, barHeightPx);
    }

    RECT barRc = abd.rc;
    if (spanAll && allMons.size() > 1) {
        barRc.left = spanBounds.left;
        barRc.right = spanBounds.right;
    }

    currentRect_ = barRc;
    if (hwnd_) {
        HWND zOrder = fullScreenActive_ ? HWND_BOTTOM : HWND_TOPMOST;
        SetWindowPos(hwnd_, zOrder,
                     barRc.left, barRc.top,
                     barRc.right - barRc.left, barRc.bottom - barRc.top,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    return currentRect_;
}

void AppBarManager::OnActivate(bool active) {
    if (!registered_ || !hwnd_) return;
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = hwnd_;
    abd.lParam = active ? TRUE : FALSE;
    SHAppBarMessage(ABM_ACTIVATE, &abd);
}

void AppBarManager::OnWindowPosChanged() {
    if (!registered_ || !hwnd_) return;
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = hwnd_;
    SHAppBarMessage(ABM_WINDOWPOSCHANGED, &abd);
}

bool AppBarManager::HandleCallbackMessage(WPARAM wp, LPARAM lp, bool& outFullScreenApp) {
    outFullScreenApp = fullScreenActive_;
    switch (wp) {
    case ABN_POSCHANGED:
        return true; // Caller should re-run ApplyDockLayout
    case ABN_FULLSCREENAPP:
        fullScreenActive_ = (lp != 0);
        outFullScreenApp = fullScreenActive_;
        if (hwnd_) {
            SetWindowPos(hwnd_, fullScreenActive_ ? HWND_BOTTOM : HWND_TOPMOST,
                         0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return false;
    default:
        return false;
    }
}

} // namespace sc
