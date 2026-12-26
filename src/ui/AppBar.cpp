#include "ui/AppBar.h"
#include <atomic>
#include <array>

namespace sc {

namespace {
// Lock-free, allocation-free emergency tracking table so CrashCleanupFilter never deadlocks or allocates
constexpr size_t kMaxTrackedAppBars = 8;
std::array<std::atomic<HWND>, kMaxTrackedAppBars> g_trackedHwnds{};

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

void AppBarManager::Unregister() {
    if (registered_ && hwnd_) {
        APPBARDATA abd{};
        abd.cbSize = sizeof(abd);
        abd.hWnd = hwnd_;
        SHAppBarMessage(ABM_REMOVE, &abd);
        UntrackHwnd(hwnd_);
    }
    registered_ = false;
    fullScreenActive_ = false;
    hwnd_ = nullptr;
}

void AppBarManager::OnTaskbarCreated() {
    if (!hwnd_ || disableReservation_) return;
    // Explorer restarted and dropped its AppBar list; clear local flag and re-register cleanly
    UntrackHwnd(hwnd_);
    registered_ = false;
    fullScreenActive_ = false;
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
    MonitorInfoEx mon = FindMonitorByDevice(monitorDevice);
    monitorBounds_ = mon.bounds;

    UINT uEdge = (edge == DockEdge::Top) ? ABE_TOP : ABE_BOTTOM;

    // Auto-hide mode: never reserve desktop work area; float over edge or retract to a DPI-scaled trigger strip
    if (autoHide || disableReservation_) {
        if (registered_) {
            APPBARDATA abd{};
            abd.cbSize = sizeof(abd);
            abd.hWnd = hwnd_;
            SHAppBarMessage(ABM_REMOVE, &abd);
            UntrackHwnd(hwnd_);
            registered_ = false;
        }
        fullScreenActive_ = false;

        // Check system fullscreen state so auto-hide bar respects fullscreen games/videos
        QUERY_USER_NOTIFICATION_STATE quns = QUNS_ACCEPTS_NOTIFICATIONS;
        bool isFullscreen = SUCCEEDED(SHQueryUserNotificationState(&quns)) &&
                            (quns == QUNS_BUSY || quns == QUNS_RUNNING_D3D_FULL_SCREEN || quns == QUNS_PRESENTATION_MODE);

        int visibleHeight = autoHide ? (autoHideExpanded ? barHeightPx : (collapsedHeightPx > 0 ? collapsedHeightPx : 4)) : barHeightPx;
        RECT rc = mon.bounds;
        if (edge == DockEdge::Top) {
            rc.bottom = rc.top + visibleHeight;
        } else {
            int bottomAnchor = autoHide ? mon.bounds.bottom : mon.workArea.bottom;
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
    abd.rc = mon.bounds;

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
        // Only invoke ABM_SETPOS if target rect changed (prevents redundant WM_SETTINGCHANGE broadcasts)
        if (memcmp(&abd.rc, &currentRect_, sizeof(RECT)) != 0) {
            SHAppBarMessage(ABM_SETPOS, &abd);
        }
    }

    currentRect_ = abd.rc;
    if (hwnd_) {
        HWND zOrder = fullScreenActive_ ? HWND_BOTTOM : HWND_TOPMOST;
        SetWindowPos(hwnd_, zOrder,
                     abd.rc.left, abd.rc.top,
                     abd.rc.right - abd.rc.left, abd.rc.bottom - abd.rc.top,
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
