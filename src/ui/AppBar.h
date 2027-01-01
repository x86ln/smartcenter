#pragma once
#include "core/Models.h"
#include "core/WinUtil.h"
#include <windows.h>
#include <shellapi.h>

namespace sc {

// Safe RAII manager for Windows Desktop AppBar docking via SHAppBarMessage.
// Guarantees ABM_REMOVE is invoked on unregister/destruction so desktop work-area
// space is NEVER leaked after SmartCenter exits.
class AppBarManager {
public:
    static constexpr UINT kAppBarCallbackMsg = WM_APP + 201;

    AppBarManager() = default;
    ~AppBarManager();

    AppBarManager(const AppBarManager&) = delete;
    AppBarManager& operator=(const AppBarManager&) = delete;

    // Register window with Explorer's AppBar manager (unless disabled by --no-appbar)
    bool Register(HWND hwnd, bool disableSystemReservation = false);
    void Unregister();
    void OnTaskbarCreated();
    bool IsRegistered() const { return registered_; }

    // Position the bar on top or bottom edge of the chosen monitor.
    // When autoHide is true, desktop space is NOT reserved; instead the bar sits
    // topmost at the edge (full height when shown, thin trigger strip when hidden).
    RECT ApplyDockLayout(DockEdge edge, const std::wstring& monitorDevice,
                         int barHeightPx, int collapsedHeightPx,
                         bool autoHide, bool autoHideExpanded);

    // Must be forwarded from the CabinetWindow WndProc
    void OnActivate(bool active);
    void OnWindowPosChanged();
    bool HandleCallbackMessage(WPARAM wp, LPARAM lp, bool& outFullScreenApp);

    // Emergency process-exit cleanup hook (called from atexit / CtrlHandler / unhandled exception)
    static void EmergencyCleanupAll();

    RECT CurrentBarRect() const { return currentRect_; }
    RECT CurrentMonitorBounds() const { return monitorBounds_; }
    bool IsFullScreenActive() const { return fullScreenActive_; }

private:
    struct SpanHelperBar {
        HWND hwnd = nullptr;
        RECT reservedRect{};
    };

    void ClearSpanHelpers();
    void ApplySpanHelperReservations(const std::vector<MonitorInfoEx>& extraMonitors,
                                     DockEdge edge, int barHeightPx);

    HWND hwnd_ = nullptr;
    bool registered_ = false;
    bool disableReservation_ = false;
    bool fullScreenActive_ = false;
    DockEdge edge_ = DockEdge::Top;
    RECT currentRect_{};
    RECT reservedPrimaryRect_{};
    RECT monitorBounds_{};
    std::vector<SpanHelperBar> spanHelpers_;
};

} // namespace sc
