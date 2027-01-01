#pragma once
#include "ui/FolderView.h"
#include <vector>

namespace sc {

// Authentic Lotus SmartCenter 97 Reminders drawer view (explore.pdf pp. 6-3, 6-9):
// Dark recessed cabinet well holding stacked canary-yellow note cards with 3D checkboxes,
// inline text editing, a blank "Add reminder..." card at the bottom, and physical drag-out
// tear-off onto the desktop as a persistent WS_EX_TOPMOST floating note window!
class RemindersView : public IFolderView {
public:
    RemindersView(App& app, DrawerWindow& drawer);
    ~RemindersView() override;

    void SetFolder(const FolderModel& folder) override;
    void Reload() override;

    void Paint(ID2D1RenderTarget* rt, const D2D1_RECT_F& boundsDip, UINT dpi, const ThemePalette& theme) override;
    void OnMouseMove(float xDip, float yDip, WPARAM keys) override;
    void OnLButtonDown(float xDip, float yDip, WPARAM keys) override;
    void OnLButtonUp(float xDip, float yDip, WPARAM keys) override;
    void OnLButtonDblClk(float xDip, float yDip) override;
    void OnRButtonUp(float xDip, float yDip, POINT screenPt) override;
    void OnMouseWheel(int delta, float xDip, float yDip) override;
    void OnMouseLeave() override;
    void OnCaptureChanged() override;
    void OnDpiChanged(UINT dpi) override;
    bool OnKeyDown(WPARAM vk) override;
    bool OnCommand(WPARAM wp, LPARAM lp) override;
    void OnDeactivate() override;

    static LRESULT CALLBACK InlineEditSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                                   UINT_PTR uIdSubclass, DWORD_PTR dwRefData);

    void SetDockHighlight(bool highlight);
    int64_t FolderId() const { return folder_.id; }

private:
    struct CardLayout {
        int64_t reminderId = 0; // 0 = bottom "Add new reminder" blank card
        D2D1_RECT_F cardRect{};
        D2D1_RECT_F checkboxRect{};
        bool isFloatingIndicator = false;
    };

    void BeginEditCard(int64_t reminderId, const D2D1_RECT_F& cardRectDip, const std::wstring& initialText);
    void CommitEdit(bool save);
    void MoveReminderByDelta(int64_t reminderId, int delta);
    void MoveReminderToIndex(int64_t reminderId, int targetIndex);
    int HitTestCard(float xDip, float yDip, bool& outOnCheckbox) const;
    void ClampScroll();

    App& app_;
    DrawerWindow& drawer_;
    FolderModel folder_;
    std::vector<ReminderItem> items_;
    std::vector<CardLayout> layouts_;

    D2D1_RECT_F lastBounds_{};
    UINT lastDpi_ = 96;
    float scrollY_ = 0.0f;
    float contentHeight_ = 0.0f;
    int hoveredCardIdx_ = -1;
    bool hoveredCheckbox_ = false;
    bool dockHighlight_ = false;
    int64_t selectedReminderId_ = 0;

    // Drag gesture state (vertical drag inside drawer = reorder; drag outside drawer = tear-off!)
    bool pressActive_ = false;
    bool reorderDragging_ = false;
    int reorderTargetIdx_ = -1;
    int64_t pressReminderId_ = 0;
    D2D1_POINT_2F pressPtDip_{};
    D2D1_RECT_F pressCardRect_{};

    // Inline editor control inside drawer window
    HWND editHwnd_ = nullptr;
    HFONT editFont_ = nullptr;
    int64_t editingReminderId_ = -1; // 0 = creating new reminder, >0 = editing existing
};

} // namespace sc
