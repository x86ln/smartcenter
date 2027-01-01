#pragma once
#include "core/Models.h"
#include "core/WinUtil.h"
#include "ui/FolderView.h"
#include <windows.h>
#include <d2d1.h>
#include <wil/com.h>
#include <memory>
#include <vector>

namespace sc {

class App;
class RemindersView;

// Pull-out animated filing-cabinet drawer window anchored flush against the CabinetWindow.
// Renders beveled side walls, stacked sloped hanging file folder tabs above & below the
// active folder content pane, and the traveling drawer front face/handle strip!
class DrawerWindow {
public:
    static constexpr UINT kMsgDirChanged = WM_APP + 210;

    DrawerWindow(App& app, const DrawerModel& model);
    ~DrawerWindow();

    DrawerWindow(const DrawerWindow&) = delete;
    DrawerWindow& operator=(const DrawerWindow&) = delete;

    bool Open(RECT cabinetSlotRectPx, DockEdge dockEdge, bool animate);
    void Close(bool animate);
    void DestroyImmediate();

    HWND Hwnd() const { return hwnd_; }
    int64_t DrawerId() const { return drawer_.id; }
    const DrawerModel& Model() const { return drawer_; }
    bool IsClosing() const { return animClosing_; }

    void RepositionToSlot(RECT cabinetSlotRectPx, DockEdge dockEdge);
    void ReloadFoldersAndContent();
    void ReloadActiveView();
    void UpdateDrawerModel(const DrawerModel& d);
    void UpdateFolderModel(const FolderModel& f);
    void SetActiveFolder(int64_t folderId);
    void SyncPreferredWidth();
    void ToggleWiderWidth();
    void Invalidate();
    int TargetWidthDip() const;

    // Used when dragging a floating sticky note back over an open Reminders drawer
    RemindersView* GetActiveRemindersView();

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

private:
    LRESULT WndProc(UINT msg, WPARAM wp, LPARAM lp);

    struct TabLayout {
        int64_t folderId = 0;
        D2D1_RECT_F rect{};
        bool isActive = false;
    };

    void EnsureRenderTarget();
    void BuildActiveFolderView();
    void ComputeLayout(float wDip, float hDip);
    void Paint();
    void TickAnimation();
    MonitorInfoEx MonitorForSlot() const;
    int MaxAvailableHeightPx() const;
    int TargetHeightPx() const;
    int TargetHeightDip() const;
    void ApplyCurrentRect(int currentHeightPx);
    void ShowFolderTabContextMenu(int64_t folderId, POINT screenPt);
    void CommitResizeToDb();

    App& app_;
    DrawerModel drawer_;
    std::vector<FolderModel> folders_;
    std::unique_ptr<IFolderView> activeView_;

    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    RECT slotRectPx_{};
    DockEdge dockEdge_ = DockEdge::Top;

    wil::com_ptr<ID2D1HwndRenderTarget> rt_;

    // Layout rects (in DIPs)
    D2D1_RECT_F handleFaceRect_{};
    D2D1_RECT_F contentRect_{};
    std::vector<TabLayout> tabLayouts_;

    // Animation & minute clock timer state
    static constexpr UINT_PTR kAnimTimerId = 1;
    static constexpr UINT_PTR kMinuteTimerId = 2;
    bool animating_ = false;
    bool animClosing_ = false;
    DWORD animStartTick_ = 0;
    int animDurationMs_ = 125;
    int animFromH_ = 0;
    int animToH_ = 0;

    // Hover & resize state
    bool trackingMouse_ = false;
    bool hoverHandle_ = false;
    bool pressHandle_ = false;
    int64_t hoverTabFolderId_ = 0;

    enum class ResizeMode { None, Height, RightWidth, Corner };
    ResizeMode resizeMode_ = ResizeMode::None;
    POINT resizeStartScreen_{};
    int resizeStartWDip_ = 0;
    int resizeStartHDip_ = 0;
    HCURSOR activeCursor_ = nullptr;
};

} // namespace sc
