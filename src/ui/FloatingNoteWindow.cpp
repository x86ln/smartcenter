#include "ui/FloatingNoteWindow.h"
#include "app/App.h"
#include "ui/D2DContext.h"
#include "ui/RetroDraw.h"
#include "ui/Theme.h"
#include "core/WinUtil.h"
#include <commctrl.h>
#include <shellscalingapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>

namespace sc {

namespace {
constexpr const wchar_t* kFloatingNoteClass = L"SmartCenterFloatingNoteClass";
constexpr int kEditCtrlId = 4101;

bool EnsureFloatingNoteClassRegistered(HINSTANCE hInst) {
    static bool registered = false;
    if (registered) return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = FloatingNoteWindow::StaticWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kFloatingNoteClass;
    registered = (RegisterClassExW(&wc) != 0);
    return registered;
}

bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}
} // namespace

FloatingNoteWindow::FloatingNoteWindow(App& app, const ReminderItem& item)
    : app_(app), item_(item) {}

FloatingNoteWindow::~FloatingNoteWindow() {
    Destroy();
}

bool FloatingNoteWindow::Create(bool startImmediateDrag, POINT grabOffsetPx) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!EnsureFloatingNoteClassRegistered(hInst)) return false;

    // Determine target monitor & DPI from the note's own saved coordinates (multi-monitor mixed-DPI safe!)
    HMONITOR hmon = MonitorFromPoint(POINT{ item_.floatX, item_.floatY }, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    RECT targetWork{};
    UINT dpiX = 96, dpiY = 96;
    if (hmon && GetMonitorInfoW(hmon, &mi)) {
        targetWork = mi.rcWork;
        if (SUCCEEDED(GetDpiForMonitor(hmon, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) && dpiX > 0) {
            dpi_ = dpiX;
        }
    } else {
        MonitorInfoEx mon = FindMonitorByDevice(app_.Settings().monitorDevice);
        targetWork = mon.workArea;
        dpi_ = mon.dpi;
    }

    int wPx = DipToPx(std::clamp(item_.floatW, 150, 480), dpi_);
    int hPx = DipToPx(std::clamp(item_.floatH, 54, 420), dpi_);

    int maxX = std::max<int>(targetWork.left + 4, targetWork.right - wPx - 4);
    int maxY = std::max<int>(targetWork.top + 4, targetWork.bottom - hPx - 4);
    int xPx = std::clamp<int>(item_.floatX, targetWork.left + 4, maxX);
    int yPx = std::clamp<int>(item_.floatY, targetWork.top + 4, maxY);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kFloatingNoteClass,
        L"SmartCenter Reminder",
        WS_POPUP | WS_CLIPCHILDREN,
        xPx, yPx, wPx, hPx,
        nullptr, nullptr, hInst, this);
    if (!hwnd_) return false;

    dpi_ = GetWindowDpiSafe(hwnd_);
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd_);

    if (startImmediateDrag) {
        dragging_ = true;
        dragOffsetPx_ = grabOffsetPx;
        SetCapture(hwnd_);
    }
    return true;
}

void FloatingNoteWindow::Destroy() {
    CommitInlineEdit(false);
    rt_.reset();
    if (editFont_) {
        DeleteObject(editFont_);
        editFont_ = nullptr;
    }
    editBgBrush_.reset();
    if (hwnd_ && IsWindow(hwnd_)) {
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

void FloatingNoteWindow::UpdateFromModel(const ReminderItem& item) {
    item_ = item;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

D2D1_RECT_F FloatingNoteWindow::CheckboxRectDip() const {
    return D2D1::RectF(10.0f, 11.0f, 24.0f, 25.0f);
}

D2D1_RECT_F FloatingNoteWindow::ReturnBtnRectDip() const {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float wDip = static_cast<float>(PxToDip(rc.right - rc.left, dpi_));
    return D2D1::RectF(wDip - 22.0f, 5.0f, wDip - 7.0f, 19.0f);
}

D2D1_RECT_F FloatingNoteWindow::ResizeGripRectDip() const {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float wDip = static_cast<float>(PxToDip(rc.right - rc.left, dpi_));
    float hDip = static_cast<float>(PxToDip(rc.bottom - rc.top, dpi_));
    return D2D1::RectF(wDip - 14.0f, hDip - 14.0f, wDip - 2.0f, hDip - 2.0f);
}

void FloatingNoteWindow::EnsureRenderTarget() {
    if (rt_ || !hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    rt_ = D2DContext::Instance().CreateHwndRenderTarget(
        hwnd_,
        static_cast<UINT>(std::max<LONG>(1, rc.right - rc.left)),
        static_cast<UINT>(std::max<LONG>(1, rc.bottom - rc.top)),
        dpi_);
}

void FloatingNoteWindow::Paint() {
    EnsureRenderTarget();
    if (!rt_) return;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float wDip = static_cast<float>(PxToDip(rc.right - rc.left, dpi_));
    float hDip = static_cast<float>(PxToDip(rc.bottom - rc.top, dpi_));

    rt_->BeginDraw();
    rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    // Classic 90s drop-shadow silhouette (matches explore.pdf p. 6-9!)
    rt_->Clear(ColorFromRgb(0x282828));

    D2D1_RECT_F card = D2D1::RectF(0.0f, 0.0f, wDip - 2.0f, hDip - 2.0f);
    D2D1_COLOR_F noteBg = ColorFromRgb(item_.noteColor ? item_.noteColor : 0xFFF8B0);
    retro::FillSolid(rt_.get(), card, noteBg);

    // Subtle top tear-strip highlight
    retro::FillSolid(rt_.get(), D2D1::RectF(1.0f, 1.0f, card.right - 1.0f, 5.0f),
                     AdjustBrightness(noteBg, -0.05f));

    // Crisp 1px black outer border + warm inner highlight
    wil::com_ptr<ID2D1SolidColorBrush> borderB;
    rt_->CreateSolidColorBrush(ColorFromRgb(0x1E1E1E), borderB.put());
    if (borderB) {
        rt_->DrawRectangle(D2D1::RectF(0.5f, 0.5f, card.right - 0.5f, card.bottom - 0.5f), borderB.get(), 1.0f);
    }
    retro::DrawThinBevel(rt_.get(),
        D2D1::RectF(1.0f, 1.0f, card.right - 1.0f, card.bottom - 1.0f),
        AdjustBrightness(noteBg, 0.08f),
        AdjustBrightness(noteBg, -0.14f));

    // Classic 3D square checkbox
    retro::DrawCheckbox(rt_.get(), CheckboxRectDip(), item_.completed, hoverCheckbox_);

    // Return-to-drawer micro button (visible on hover for clean classic appearance)
    if (hovered_ || hoverReturn_) {
        D2D1_RECT_F rb = ReturnBtnRectDip();
        retro::FillSolid(rt_.get(), rb, AdjustBrightness(noteBg, hoverReturn_ ? -0.14f : -0.06f));
        retro::DrawThinBevel(rt_.get(), rb,
            AdjustBrightness(noteBg, 0.06f), AdjustBrightness(noteBg, -0.26f));
        wil::com_ptr<ID2D1SolidColorBrush> xBrush;
        rt_->CreateSolidColorBrush(ColorFromRgb(0x303030), xBrush.put());
        if (xBrush) {
            rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            // Tiny return/close X
            rt_->DrawLine(D2D1::Point2F(rb.left + 3.5f, rb.top + 3.5f), D2D1::Point2F(rb.right - 3.5f, rb.bottom - 3.5f), xBrush.get(), 1.3f);
            rt_->DrawLine(D2D1::Point2F(rb.right - 3.5f, rb.top + 3.5f), D2D1::Point2F(rb.left + 3.5f, rb.bottom - 3.5f), xBrush.get(), 1.3f);
            rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        }
    }

    // Note text (unless inline edit box is currently open)
    if (!editHwnd_) {
        D2D1_RECT_F textR = D2D1::RectF(30.0f, 9.0f, card.right - (hovered_ ? 24.0f : 9.0f), card.bottom - 9.0f);
        wil::com_ptr<ID2D1SolidColorBrush> textBrush;
        rt_->CreateSolidColorBrush(ColorFromRgb(item_.completed ? 0x6A6858 : 0x161614), textBrush.put());
        if (textBrush) {
            wil::com_ptr<IDWriteTextLayout> layout;
            auto* dw = D2DContext::Instance().DWriteFactory();
            if (dw && SUCCEEDED(dw->CreateTextLayout(
                    item_.text.c_str(), static_cast<UINT32>(item_.text.size()),
                    D2DContext::Instance().FontNote(),
                    std::max(10.0f, textR.right - textR.left),
                    std::max(10.0f, textR.bottom - textR.top),
                    layout.put()))) {
                if (item_.completed) {
                    DWRITE_TEXT_RANGE rng{ 0, static_cast<UINT32>(item_.text.size()) };
                    layout->SetStrikethrough(TRUE, rng);
                }
                rt_->DrawTextLayout(D2D1::Point2F(textR.left, textR.top), layout.get(), textBrush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
    }

    // Subtle classic resize corner ticks
    wil::com_ptr<ID2D1SolidColorBrush> gripB;
    rt_->CreateSolidColorBrush(AdjustBrightness(noteBg, -0.28f), gripB.put());
    if (gripB) {
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        for (int i = 0; i < 3; ++i) {
            float off = 3.0f + i * 3.0f;
            rt_->DrawLine(D2D1::Point2F(card.right - off - 2.0f, card.bottom - 2.0f),
                          D2D1::Point2F(card.right - 2.0f, card.bottom - off - 2.0f), gripB.get(), 1.0f);
        }
    }

    HRESULT hr = rt_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        rt_.reset();
    }
}

LRESULT CALLBACK FloatingNoteWindow::EditSubclassProc(
    HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto* self = reinterpret_cast<FloatingNoteWindow*>(dwRefData);
    if (msg == WM_KEYDOWN) {
        if (wp == VK_ESCAPE) {
            if (self) self->CommitInlineEdit(false);
            return 0;
        }
        if (wp == VK_RETURN && (GetKeyState(VK_SHIFT) & 0x8000) == 0) {
            if (self) self->CommitInlineEdit(true);
            return 0;
        }
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, EditSubclassProc, uIdSubclass);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void FloatingNoteWindow::BeginInlineEdit() {
    if (editHwnd_ || !hwnd_) return;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int leftPx = DipToPx(29, dpi_);
    int topPx = DipToPx(8, dpi_);
    int wPx = std::max(40, static_cast<int>(rc.right - rc.left) - DipToPx(42, dpi_));
    int hPx = std::max(28, static_cast<int>(rc.bottom - rc.top) - DipToPx(18, dpi_));

    editHwnd_ = CreateWindowExW(
        0, L"EDIT", item_.text.c_str(),
        WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
        leftPx, topPx, wPx, hPx,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditCtrlId)),
        GetModuleHandleW(nullptr), nullptr);

    if (!editFont_) {
        editFont_ = CreateFontW(
            -DipToPx(11, dpi_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Tahoma");
    }
    if (editFont_ && editHwnd_) {
        SendMessageW(editHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), TRUE);
    }
    if (editHwnd_) {
        SetWindowSubclass(editHwnd_, EditSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
        SetForegroundWindow(hwnd_);
        SetFocus(editHwnd_);
        SendMessageW(editHwnd_, EM_SETSEL, 0, -1);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void FloatingNoteWindow::CommitInlineEdit(bool save) {
    if (!editHwnd_) return;
    if (save && IsWindow(editHwnd_)) {
        int len = GetWindowTextLengthW(editHwnd_);
        std::wstring text(static_cast<size_t>(len + 1), L'\0');
        GetWindowTextW(editHwnd_, text.data(), len + 1);
        text.resize(static_cast<size_t>(len));
        // Trim whitespace
        while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' ')) {
            text.pop_back();
        }
        if (!text.empty() && text != item_.text) {
            item_.text = text;
            app_.OnReminderUpdated(item_);
        }
    }
    HWND e = editHwnd_;
    editHwnd_ = nullptr;
    if (IsWindow(e)) DestroyWindow(e);
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void FloatingNoteWindow::PersistGeometry() {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    RECT rc{};
    GetWindowRect(hwnd_, &rc);
    item_.floatX = rc.left;
    item_.floatY = rc.top;
    item_.floatW = std::clamp(PxToDip(rc.right - rc.left, dpi_), 150, 480);
    item_.floatH = std::clamp(PxToDip(rc.bottom - rc.top, dpi_), 54, 420);
    app_.OnReminderUpdated(item_);
}

void FloatingNoteWindow::ShowContextMenu(POINT screenPt) {
    HMENU menu = CreatePopupMenu();
    HMENU colorSub = CreatePopupMenu();
    const auto& colors = GetNotePastelColors();
    for (size_t i = 0; i < colors.size(); ++i) {
        UINT flags = MF_STRING | (item_.noteColor == colors[i].rgb ? MF_CHECKED : 0);
        AppendMenuW(colorSub, flags, 5100 + i, colors[i].name.c_str());
    }

    AppendMenuW(menu, MF_STRING, 5001, L"Edit Note...");
    AppendMenuW(menu, MF_STRING | (item_.completed ? MF_CHECKED : 0), 5002, L"Mark Completed");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(colorSub), L"Note Color");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 5003, L"Return to Reminders Drawer");
    AppendMenuW(menu, MF_STRING, 5004, L"Delete Reminder");

    app_.PushModalBlock();
    SetForegroundWindow(hwnd_);
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    app_.PopModalBlock();

    if (cmd == 5001) {
        BeginInlineEdit();
    } else if (cmd == 5002) {
        item_.completed = !item_.completed;
        item_.completedAt = item_.completed ? CurrentTimestampIso() : L"";
        app_.OnReminderUpdated(item_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else if (cmd == 5003) {
        app_.DockReminderBackToDrawer(item_.id);
    } else if (cmd == 5004) {
        app_.DeleteReminderById(item_.id);
    } else if (cmd >= 5100 && cmd < 5100 + colors.size()) {
        item_.noteColor = colors[cmd - 5100].rgb;
        app_.OnReminderUpdated(item_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

LRESULT CALLBACK FloatingNoteWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    FloatingNoteWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<FloatingNoteWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<FloatingNoteWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT FloatingNoteWindow::WndProc(UINT msg, WPARAM wp, LPARAM lp) {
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
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_DPICHANGED: {
        dpi_ = HIWORD(wp);
        if (editHwnd_) CommitInlineEdit(true);
        if (editFont_) {
            DeleteObject(editFont_);
            editFont_ = nullptr;
        }
        auto* suggested = reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        if (rt_) rt_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
        InvalidateRect(hwnd_, nullptr, FALSE);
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
        if (dragging_) {
            dragging_ = false;
            app_.ClearReminderDockHighlight();
            PersistGeometry();
        }
        if (resizing_) {
            resizing_ = false;
            PersistGeometry();
        }
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        hwnd_ = nullptr;
        return 0;
    case WM_CTLCOLOREDIT: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        uint32_t rgb = item_.noteColor ? item_.noteColor : 0xFFF8B0;
        COLORREF cr = RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
        SetBkColor(hdc, cr);
        SetTextColor(hdc, RGB(20, 20, 20));
        if (!editBgBrush_ || editBgColor_ != cr) {
            editBgBrush_.reset(CreateSolidBrush(cr));
            editBgColor_ = cr;
        }
        return reinterpret_cast<LRESULT>(editBgBrush_.get());
    }
    case WM_COMMAND:
        if (LOWORD(wp) == kEditCtrlId && HIWORD(wp) == EN_KILLFOCUS) {
            CommitInlineEdit(true);
            return 0;
        }
        break;
    case WM_MOUSEMOVE: {
        if (!trackingMouse_) {
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
            TrackMouseEvent(&tme);
            trackingMouse_ = true;
            hovered_ = true;
        }
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (dragging_) {
            POINT scr = pt;
            ClientToScreen(hwnd_, &scr);
            int nx = scr.x - dragOffsetPx_.x;
            int ny = scr.y - dragOffsetPx_.y;
            SetWindowPos(hwnd_, HWND_TOPMOST, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            app_.HighlightReminderDockTarget(scr);
            return 0;
        }
        if (resizing_) {
            POINT scr = pt;
            ClientToScreen(hwnd_, &scr);
            int nw = std::clamp<int>(resizeStartSize_.cx + (scr.x - resizeStartScreen_.x), DipToPx(150, dpi_), DipToPx(480, dpi_));
            int nh = std::clamp<int>(resizeStartSize_.cy + (scr.y - resizeStartScreen_.y), DipToPx(54, dpi_), DipToPx(420, dpi_));
            SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, nw, nh, SWP_NOMOVE | SWP_NOACTIVATE);
            return 0;
        }

        float xDip = PxToDipF(pt.x, dpi_);
        float yDip = PxToDipF(pt.y, dpi_);
        bool hc = PtInRectF(CheckboxRectDip(), xDip, yDip);
        bool hr = PtInRectF(ReturnBtnRectDip(), xDip, yDip);
        bool hg = PtInRectF(ResizeGripRectDip(), xDip, yDip);
        activeCursor_ = LoadCursorW(nullptr, hg ? IDC_SIZENWSE : (hc || hr ? IDC_HAND : IDC_SIZEALL));
        SetCursor(activeCursor_);
        if (hc != hoverCheckbox_ || hr != hoverReturn_) {
            hoverCheckbox_ = hc;
            hoverReturn_ = hr;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        trackingMouse_ = false;
        hovered_ = false;
        hoverCheckbox_ = false;
        hoverReturn_ = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        if (editHwnd_) CommitInlineEdit(true);
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        float xDip = static_cast<float>(PxToDip(pt.x, dpi_));
        float yDip = static_cast<float>(PxToDip(pt.y, dpi_));

        if (PtInRectF(CheckboxRectDip(), xDip, yDip)) {
            item_.completed = !item_.completed;
            item_.completedAt = item_.completed ? CurrentTimestampIso() : L"";
            app_.OnReminderUpdated(item_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        if (PtInRectF(ReturnBtnRectDip(), xDip, yDip)) {
            app_.DockReminderBackToDrawer(item_.id);
            return 0;
        }
        if (PtInRectF(ResizeGripRectDip(), xDip, yDip)) {
            resizing_ = true;
            POINT scr = pt;
            ClientToScreen(hwnd_, &scr);
            resizeStartScreen_ = scr;
            RECT rc{};
            GetWindowRect(hwnd_, &rc);
            resizeStartSize_ = { rc.right - rc.left, rc.bottom - rc.top };
            SetCapture(hwnd_);
            return 0;
        }

        // Start smooth dragging of the floating note!
        dragging_ = true;
        dragOffsetPx_ = pt;
        SetCapture(hwnd_);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (dragging_) {
            dragging_ = false;
            ReleaseCapture();
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            POINT scr = pt;
            ClientToScreen(hwnd_, &scr);
            app_.ClearReminderDockHighlight();
            if (app_.TryDockFloatingReminderAtPoint(item_.id, scr)) {
                // Note has been docked back into drawer and this window is destroyed!
                return 0;
            }
            PersistGeometry();
            return 0;
        }
        if (resizing_) {
            resizing_ = false;
            ReleaseCapture();
            PersistGeometry();
            return 0;
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        float xDip = static_cast<float>(PxToDip(pt.x, dpi_));
        float yDip = static_cast<float>(PxToDip(pt.y, dpi_));
        if (!PtInRectF(CheckboxRectDip(), xDip, yDip) && !PtInRectF(ReturnBtnRectDip(), xDip, yDip)) {
            BeginInlineEdit();
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        if (editHwnd_) CommitInlineEdit(true);
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ClientToScreen(hwnd_, &pt);
        ShowContextMenu(pt);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE && editHwnd_) {
            CommitInlineEdit(false);
            return 0;
        }
        break;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE && editHwnd_) {
            CommitInlineEdit(true);
        }
        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace sc
