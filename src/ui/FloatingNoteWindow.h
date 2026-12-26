#pragma once
#include "core/Models.h"
#include <windows.h>
#include <d2d1.h>
#include <wil/com.h>
#include <wil/resource.h>

namespace sc {

class App;

// Top-most floating sticky note window torn directly out of the Reminders drawer
// (faithful to Exploring SmartSuite 97, page 6-9).
class FloatingNoteWindow {
public:
    FloatingNoteWindow(App& app, const ReminderItem& item);
    ~FloatingNoteWindow();

    FloatingNoteWindow(const FloatingNoteWindow&) = delete;
    FloatingNoteWindow& operator=(const FloatingNoteWindow&) = delete;

    bool Create(bool startImmediateDrag = false, POINT grabOffsetPx = {40, 16});
    void Destroy();

    HWND Hwnd() const { return hwnd_; }
    int64_t ReminderId() const { return item_.id; }
    int64_t FolderId() const { return item_.folderId; }
    const ReminderItem& Item() const { return item_; }

    void UpdateFromModel(const ReminderItem& item);
    void BeginInlineEdit();

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                             UINT_PTR uIdSubclass, DWORD_PTR dwRefData);

private:
    LRESULT WndProc(UINT msg, WPARAM wp, LPARAM lp);

    void EnsureRenderTarget();
    void Paint();
    void CommitInlineEdit(bool save);
    void ShowContextMenu(POINT screenPt);
    void PersistGeometry();

    D2D1_RECT_F CheckboxRectDip() const;
    D2D1_RECT_F ReturnBtnRectDip() const;
    D2D1_RECT_F ResizeGripRectDip() const;

    App& app_;
    ReminderItem item_;
    HWND hwnd_ = nullptr;
    HWND editHwnd_ = nullptr;
    HFONT editFont_ = nullptr;
    wil::unique_hbrush editBgBrush_;
    COLORREF editBgColor_ = 0;
    HCURSOR activeCursor_ = nullptr;
    UINT dpi_ = 96;

    wil::com_ptr<ID2D1HwndRenderTarget> rt_;

    bool hovered_ = false;
    bool hoverCheckbox_ = false;
    bool hoverReturn_ = false;
    bool dragging_ = false;
    bool resizing_ = false;
    POINT dragOffsetPx_{};
    POINT resizeStartScreen_{};
    SIZE resizeStartSize_{};
    bool trackingMouse_ = false;
};

} // namespace sc
