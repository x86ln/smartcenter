#include "ui/RemindersView.h"
#include "ui/DrawerWindow.h"
#include "app/App.h"
#include "ui/D2DContext.h"
#include "ui/RetroDraw.h"
#include "core/WinUtil.h"
#include <commctrl.h>
#include <algorithm>
#include <cmath>
#include <optional>

namespace sc {

namespace {
constexpr int kInlineRemEditId = 4201;

bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}
} // namespace

RemindersView::RemindersView(App& app, DrawerWindow& drawer)
    : app_(app), drawer_(drawer) {}

RemindersView::~RemindersView() {
    CommitEdit(false);
    if (editFont_) {
        DeleteObject(editFont_);
        editFont_ = nullptr;
    }
}

void RemindersView::SetFolder(const FolderModel& folder) {
    CommitEdit(true);
    folder_ = folder;
    scrollY_ = 0.0f;
    hoveredCardIdx_ = -1;
    Reload();
}

void RemindersView::Reload() {
    items_ = app_.DB().LoadReminders(folder_.id);
    ClampScroll();
    drawer_.Invalidate();
}

void RemindersView::SetDockHighlight(bool highlight) {
    if (dockHighlight_ != highlight) {
        dockHighlight_ = highlight;
        drawer_.Invalidate();
    }
}

void RemindersView::ClampScroll() {
    float viewH = std::max(1.0f, lastBounds_.bottom - lastBounds_.top);
    float maxScroll = std::max(0.0f, contentHeight_ - viewH);
    scrollY_ = std::clamp(scrollY_, 0.0f, maxScroll);
}

void RemindersView::Paint(ID2D1RenderTarget* rt, const D2D1_RECT_F& boundsDip, UINT dpi, const ThemePalette& theme) {
    lastBounds_ = boundsDip;
    lastDpi_ = dpi;
    layouts_.clear();

    // Authentic dark recessed well behind sticky note cards (explore.pdf pp. 6-3 & 6-9!)
    retro::FillSolid(rt, boundsDip, ColorFromRgb(dockHighlight_ ? 0x2F4E3E : theme.drawerWellDark));
    retro::DrawThinBevel(rt, boundsDip, ColorFromRgb(0x1E2126), ColorFromRgb(0x6D727E));

    D2D1_RECT_F inner = D2D1::RectF(boundsDip.left + 6.0f, boundsDip.top + 6.0f,
                                    boundsDip.right - 6.0f, boundsDip.bottom - 6.0f);
    float innerW = std::max(40.0f, inner.right - inner.left);
    float innerH = std::max(30.0f, inner.bottom - inner.top);

    // Measure cards first
    struct MeasuredCard {
        const ReminderItem* item = nullptr; // nullptr for the bottom blank "Add note" card
        float height = 36.0f;
    };
    std::vector<MeasuredCard> cards;
    float totalH = 4.0f;
    // Reserve room for scrollbar & pinned badge so wrapped note text never clips
    float textAvailW = std::max(40.0f, innerW - 60.0f);

    for (const auto& it : items_) {
        float th = D2DContext::Instance().MeasureTextHeight(D2DContext::Instance().FontNote(), it.text, textAvailW);
        float ch = std::clamp(std::ceil(th) + 14.0f, 30.0f, 128.0f);
        cards.push_back({ &it, ch });
        totalH += ch + 6.0f;
    }
    // Bottom blank "Type a new reminder..." card (just like explore.pdf p. 6-3!)
    cards.push_back({ nullptr, 30.0f });
    totalH += 36.0f;

    contentHeight_ = totalH;
    bool needScroll = contentHeight_ > innerH;
    float sbW = needScroll ? 12.0f : 0.0f;
    ClampScroll();

    float cardRight = inner.right - sbW - 2.0f;
    D2D1_RECT_F clipR = D2D1::RectF(boundsDip.left + 2.0f, boundsDip.top + 2.0f,
                                    inner.right - sbW + 2.0f, boundsDip.bottom - 2.0f);

    rt->PushAxisAlignedClip(clipR, D2D1_ANTIALIAS_MODE_ALIASED);

    float y = inner.top - scrollY_;
    for (int i = 0; i < static_cast<int>(cards.size()); ++i) {
        const auto& mc = cards[static_cast<size_t>(i)];
        D2D1_RECT_F cardR = D2D1::RectF(inner.left, std::floor(y), std::floor(cardRight), std::floor(y + mc.height));
        D2D1_RECT_F cbR = D2D1::RectF(cardR.left + 7.0f, cardR.top + 8.0f, cardR.left + 20.0f, cardR.top + 21.0f);

        CardLayout cl;
        cl.reminderId = mc.item ? mc.item->id : 0;
        cl.cardRect = cardR;
        cl.checkboxRect = cbR;
        cl.isFloatingIndicator = mc.item ? mc.item->isFloating : false;
        layouts_.push_back(cl);

        if (cardR.bottom >= clipR.top && cardR.top <= clipR.bottom) {
            bool hov = (i == hoveredCardIdx_);
            if (mc.item) {
                const auto& r = *mc.item;
                // Crisp 2px classic 90s drop shadow (explore.pdf p. 6-3 & p. 6-9!)
                retro::FillSolid(rt, D2D1::RectF(cardR.left + 2.0f, cardR.top + 2.0f, cardR.right + 2.0f, cardR.bottom + 2.0f),
                                 ColorFromRgb(0x16181C));

                D2D1_COLOR_F bg = ColorFromRgb(r.noteColor ? r.noteColor : 0xFFF8B0);
                if (reorderDragging_ && pressReminderId_ == r.id) {
                    bg = AdjustBrightness(bg, -0.18f);
                } else if (r.isFloating) {
                    // Subtle muted card ghost when currently torn out onto desktop
                    bg = AdjustBrightness(bg, -0.14f);
                } else if (hov) {
                    bg = AdjustBrightness(bg, 0.04f);
                }
                retro::FillSolid(rt, cardR, bg);

                wil::com_ptr<ID2D1SolidColorBrush> borderB;
                bool isSel = (selectedReminderId_ == r.id);
                rt->CreateSolidColorBrush(ColorFromRgb(isSel ? 0x0A246A : 0x161616), borderB.put());
                if (borderB) {
                    rt->DrawRectangle(D2D1::RectF(cardR.left + 0.5f, cardR.top + 0.5f, cardR.right - 0.5f, cardR.bottom - 0.5f),
                                      borderB.get(), isSel ? 1.8f : 1.0f);
                }

                retro::DrawCheckbox(rt, cbR, r.completed, hov && hoveredCheckbox_);

                // Tiny pinned-on-desktop badge if currently floating
                if (r.isFloating) {
                    D2D1_RECT_F badgeR = D2D1::RectF(cardR.right - 16.0f, cardR.top + 4.0f, cardR.right - 4.0f, cardR.top + 15.0f);
                    retro::FillSolid(rt, badgeR, ColorFromRgb(0x30588A));
                    wil::com_ptr<ID2D1SolidColorBrush> wB;
                    rt->CreateSolidColorBrush(ColorFromRgb(0xFFFFFF), wB.put());
                    if (wB) {
                        rt->DrawTextW(L"^", 1, D2DContext::Instance().FontSmallBold(), badgeR, wB.get());
                    }
                }

                // Draw text if not currently being edited inline
                if (!(editHwnd_ && editingReminderId_ == r.id)) {
                    D2D1_RECT_F textR = D2D1::RectF(cbR.right + 6.0f, cardR.top + 6.0f,
                                                    cardR.right - (r.isFloating ? 18.0f : 6.0f), cardR.bottom - 5.0f);
                    wil::com_ptr<ID2D1SolidColorBrush> textB;
                    rt->CreateSolidColorBrush(ColorFromRgb(r.completed ? 0x706D5E : 0x161614), textB.put());
                    if (textB) {
                        wil::com_ptr<IDWriteTextLayout> layout;
                        if (SUCCEEDED(D2DContext::Instance().DWriteFactory()->CreateTextLayout(
                                r.text.c_str(), static_cast<UINT32>(r.text.size()),
                                D2DContext::Instance().FontNote(),
                                std::max(10.0f, textR.right - textR.left),
                                std::max(10.0f, textR.bottom - textR.top),
                                layout.put()))) {
                            if (r.completed) {
                                DWRITE_TEXT_RANGE rng{ 0, static_cast<UINT32>(r.text.size()) };
                                layout->SetStrikethrough(TRUE, rng);
                            }
                            rt->DrawTextLayout(D2D1::Point2F(textR.left, textR.top), layout.get(), textB.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                        }
                    }
                }
            } else {
                // Bottom blank "New Reminder..." slot card (explore.pdf p. 6-3!)
                retro::FillSolid(rt, cardR, ColorFromRgb(hov ? 0x555A66 : 0x474C56));
                retro::DrawThinBevel(rt, cardR, ColorFromRgb(0x2A2D34), ColorFromRgb(0x747A88));
                if (!(editHwnd_ && editingReminderId_ == 0)) {
                    wil::com_ptr<ID2D1SolidColorBrush> hintB;
                    rt->CreateSolidColorBrush(ColorFromRgb(0xD8DCE4), hintB.put());
                    if (hintB) {
                        D2D1_RECT_F tr = D2D1::RectF(cardR.left + 8.0f, cardR.top, cardR.right - 8.0f, cardR.bottom);
                        rt->DrawTextW(L"+ Click to type a new reminder...", 33,
                                      D2DContext::Instance().FontUi(), tr, hintB.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    }
                }
            }
        }
        y += mc.height + 6.0f;
    }

    if (reorderDragging_ && reorderTargetIdx_ >= 0 && !items_.empty()) {
        float barY = inner.top - scrollY_;
        if (reorderTargetIdx_ < static_cast<int>(items_.size()) &&
            reorderTargetIdx_ < static_cast<int>(layouts_.size())) {
            barY = layouts_[static_cast<size_t>(reorderTargetIdx_)].cardRect.top - 3.0f;
        } else if (items_.size() <= layouts_.size() && !items_.empty()) {
            barY = layouts_[items_.size() - 1].cardRect.bottom + 3.0f;
        }
        retro::FillSolid(rt, D2D1::RectF(inner.left - 2.0f, barY - 1.5f, cardRight + 2.0f, barY + 1.5f),
                         ColorFromRgb(0xF6C93E));
        retro::FillSolid(rt, D2D1::RectF(inner.left - 2.0f, barY - 3.5f, inner.left + 3.0f, barY + 3.5f),
                         ColorFromRgb(0xF6C93E));
        retro::FillSolid(rt, D2D1::RectF(cardRight - 3.0f, barY - 3.5f, cardRight + 2.0f, barY + 3.5f),
                         ColorFromRgb(0xF6C93E));
    }

    if (dockHighlight_) {
        wil::com_ptr<ID2D1SolidColorBrush> hiB;
        rt->CreateSolidColorBrush(ColorFromRgb(0x88E8A8), hiB.put());
        if (hiB) {
            rt->DrawRectangle(D2D1::RectF(boundsDip.left + 3.0f, boundsDip.top + 3.0f,
                                          boundsDip.right - 3.0f, boundsDip.bottom - 3.0f),
                              hiB.get(), 2.0f);
        }
    }

    rt->PopAxisAlignedClip();

    if (needScroll) {
        D2D1_RECT_F sbTrack = D2D1::RectF(inner.right - sbW + 2.0f, boundsDip.top + 2.0f, boundsDip.right - 2.0f, boundsDip.bottom - 2.0f);
        retro::FillSolid(rt, sbTrack, ColorFromRgb(0x2D3138));
        float trackH = sbTrack.bottom - sbTrack.top;
        float thumbH = std::max(22.0f, trackH * (innerH / contentHeight_));
        float maxScroll = std::max(1.0f, contentHeight_ - innerH);
        float thumbY = sbTrack.top + (scrollY_ / maxScroll) * (trackH - thumbH);
        retro::DrawClassicButton(rt, D2D1::RectF(sbTrack.left + 1.0f, thumbY, sbTrack.right - 1.0f, thumbY + thumbH),
                                 theme, false, false);
    }
}

int RemindersView::HitTestCard(float xDip, float yDip, bool& outOnCheckbox) const {
    outOnCheckbox = false;
    if (!PtInRectF(lastBounds_, xDip, yDip)) return -1;
    for (int i = 0; i < static_cast<int>(layouts_.size()); ++i) {
        if (PtInRectF(layouts_[static_cast<size_t>(i)].cardRect, xDip, yDip)) {
            outOnCheckbox = (layouts_[static_cast<size_t>(i)].reminderId != 0) &&
                            PtInRectF(layouts_[static_cast<size_t>(i)].checkboxRect, xDip, yDip);
            return i;
        }
    }
    return -1;
}

LRESULT CALLBACK RemindersView::InlineEditSubclassProc(
    HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto* self = reinterpret_cast<RemindersView*>(dwRefData);
    if (msg == WM_KEYDOWN) {
        if (wp == VK_ESCAPE) {
            if (self) self->CommitEdit(false);
            return 0;
        }
        if (wp == VK_RETURN && (GetKeyState(VK_SHIFT) & 0x8000) == 0) {
            if (self) self->CommitEdit(true);
            return 0;
        }
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, InlineEditSubclassProc, uIdSubclass);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void RemindersView::OnCaptureChanged() {
    pressActive_ = false;
    reorderDragging_ = false;
    reorderTargetIdx_ = -1;
    pressReminderId_ = 0;
    drawer_.Invalidate();
}

void RemindersView::MoveReminderByDelta(int64_t reminderId, int delta) {
    int idx = -1;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (items_[static_cast<size_t>(i)].id == reminderId) { idx = i; break; }
    }
    if (idx < 0) return;
    int target = std::clamp(idx + delta, 0, static_cast<int>(items_.size()) - 1);
    if (target == idx) return;
    MoveReminderToIndex(reminderId, target > idx ? target + 1 : target);
}

void RemindersView::MoveReminderToIndex(int64_t reminderId, int targetIndex) {
    int fromIdx = -1;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (items_[static_cast<size_t>(i)].id == reminderId) { fromIdx = i; break; }
    }
    if (fromIdx < 0) return;
    int n = static_cast<int>(items_.size());
    int insertIdx = std::clamp(targetIndex, 0, n);
    if (insertIdx == fromIdx || insertIdx == fromIdx + 1) return;

    ReminderItem moved = items_[static_cast<size_t>(fromIdx)];
    items_.erase(items_.begin() + fromIdx);
    if (insertIdx > fromIdx) --insertIdx;
    items_.insert(items_.begin() + insertIdx, std::move(moved));

    std::vector<int64_t> orderedIds;
    orderedIds.reserve(items_.size());
    for (const auto& it : items_) orderedIds.push_back(it.id);
    app_.DB().ReorderReminders(folder_.id, orderedIds);
    selectedReminderId_ = reminderId;
    Reload();
}

void RemindersView::OnDpiChanged(UINT dpi) {
    lastDpi_ = dpi;
    if (editFont_) {
        DeleteObject(editFont_);
        editFont_ = nullptr;
    }
    if (editHwnd_) CommitEdit(true);
}

void RemindersView::BeginEditCard(int64_t reminderId, const D2D1_RECT_F& cardRectDip, const std::wstring& initialText) {
    CommitEdit(true);
    if (!drawer_.Hwnd()) return;

    editingReminderId_ = reminderId;
    int leftPx = DipToPx(static_cast<int>(cardRectDip.left + (reminderId == 0 ? 4 : 24)), lastDpi_);
    int topPx  = DipToPx(static_cast<int>(cardRectDip.top + 4), lastDpi_);
    int wPx    = std::max(40, DipToPx(static_cast<int>(cardRectDip.right - cardRectDip.left - (reminderId == 0 ? 8 : 30)), lastDpi_));
    int hPx    = std::max(24, DipToPx(static_cast<int>(cardRectDip.bottom - cardRectDip.top - 8), lastDpi_));

    editHwnd_ = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", initialText.c_str(),
        WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL,
        leftPx, topPx, wPx, hPx,
        drawer_.Hwnd(), reinterpret_cast<HMENU>(static_cast<INT_PTR>(kInlineRemEditId)),
        GetModuleHandleW(nullptr), nullptr);

    if (!editFont_) {
        editFont_ = CreateFontW(
            -DipToPx(11, lastDpi_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Tahoma");
    }
    if (editFont_ && editHwnd_) {
        SendMessageW(editHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), TRUE);
    }
    if (editHwnd_) {
        SetWindowSubclass(editHwnd_, InlineEditSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
        SetForegroundWindow(drawer_.Hwnd());
        SetFocus(editHwnd_);
        SendMessageW(editHwnd_, EM_SETSEL, 0, -1);
    }
    drawer_.Invalidate();
}

void RemindersView::CommitEdit(bool save) {
    if (!editHwnd_) return;
    HWND e = editHwnd_;
    int64_t targetId = editingReminderId_;
    editHwnd_ = nullptr;
    editingReminderId_ = -1;

    if (save && IsWindow(e)) {
        int len = GetWindowTextLengthW(e);
        std::wstring text(static_cast<size_t>(len + 1), L'\0');
        GetWindowTextW(e, text.data(), len + 1);
        text.resize(static_cast<size_t>(len));
        while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' ')) {
            text.pop_back();
        }

        if (!text.empty()) {
            if (targetId == 0) {
                ReminderItem ri;
                ri.folderId = folder_.id;
                ri.text = text;
                ri.sortOrder = static_cast<int>(items_.size());
                ri.noteColor = 0xFFF8B0;
                ri.createdAt = CurrentTimestampIso();
                app_.DB().CreateReminder(ri);
                Reload();
            } else {
                for (auto& it : items_) {
                    if (it.id == targetId) {
                        if (it.text != text) {
                            it.text = text;
                            app_.OnReminderUpdated(it);
                        }
                        break;
                    }
                }
            }
        }
    }

    if (IsWindow(e)) DestroyWindow(e);
    drawer_.Invalidate();
}

void RemindersView::OnDeactivate() {
    CommitEdit(true);
}

bool RemindersView::OnCommand(WPARAM wp, LPARAM lp) {
    (void)lp;
    if (LOWORD(wp) == kInlineRemEditId && HIWORD(wp) == EN_KILLFOCUS) {
        CommitEdit(true);
        return true;
    }
    return false;
}

bool RemindersView::OnKeyDown(WPARAM vk) {
    if (editHwnd_) {
        if (vk == VK_ESCAPE) {
            CommitEdit(false);
            return true;
        }
        if (vk == VK_RETURN && (GetKeyState(VK_SHIFT) & 0x8000) == 0) {
            CommitEdit(true);
            return true;
        }
        return false;
    }
    if (selectedReminderId_ > 0 && (GetKeyState(VK_MENU) & 0x8000) != 0) {
        if (vk == VK_UP) {
            MoveReminderByDelta(selectedReminderId_, -1);
            return true;
        }
        if (vk == VK_DOWN) {
            MoveReminderByDelta(selectedReminderId_, +1);
            return true;
        }
    }
    return false;
}

void RemindersView::OnMouseMove(float xDip, float yDip, WPARAM keys) {
    if (pressActive_ && (keys & MK_LBUTTON) && pressReminderId_ > 0) {
        float dx = xDip - pressPtDip_.x;
        float dy = yDip - pressPtDip_.y;
        // Dragging outside the drawer bounds tears the note physically out onto the desktop!
        bool outsideHoriz = (xDip < lastBounds_.left - 8.0f || xDip > lastBounds_.right + 8.0f);
        bool outsideVert  = (yDip < lastBounds_.top - 16.0f || yDip > lastBounds_.bottom + 16.0f);
        if (outsideHoriz || outsideVert) {
            int64_t remId = pressReminderId_;
            pressActive_ = false;
            reorderDragging_ = false;
            reorderTargetIdx_ = -1;
            pressReminderId_ = 0;
            ReleaseCapture();

            POINT cursorScreen{};
            GetCursorPos(&cursorScreen);
            int grabX = std::clamp(DipToPx(static_cast<int>(pressPtDip_.x - pressCardRect_.left), lastDpi_), 24, DipToPx(160, lastDpi_));
            int grabY = std::clamp(DipToPx(static_cast<int>(pressPtDip_.y - pressCardRect_.top), lastDpi_), 10, DipToPx(40, lastDpi_));
            app_.TearOffReminderToDesktop(remId, cursorScreen, POINT{ grabX, grabY }, true);
            return;
        }

        // Dragging vertically INSIDE the drawer reorders the reminder cards smoothly!
        if (!reorderDragging_ && std::fabs(dy) >= 8.0f && std::fabs(dy) >= std::fabs(dx)) {
            reorderDragging_ = true;
        }
        if (reorderDragging_) {
            int newTarget = static_cast<int>(items_.size());
            for (int i = 0; i < static_cast<int>(items_.size()) && i < static_cast<int>(layouts_.size()); ++i) {
                float midY = (layouts_[static_cast<size_t>(i)].cardRect.top + layouts_[static_cast<size_t>(i)].cardRect.bottom) * 0.5f;
                if (yDip < midY) {
                    newTarget = i;
                    break;
                }
            }
            if (newTarget != reorderTargetIdx_) {
                reorderTargetIdx_ = newTarget;
                drawer_.Invalidate();
            }
            return;
        }
    }

    bool onCb = false;
    int idx = HitTestCard(xDip, yDip, onCb);
    if (idx != hoveredCardIdx_ || onCb != hoveredCheckbox_) {
        hoveredCardIdx_ = idx;
        hoveredCheckbox_ = onCb;
        drawer_.Invalidate();
    }
}

void RemindersView::OnMouseLeave() {
    if (!pressActive_ && hoveredCardIdx_ != -1) {
        hoveredCardIdx_ = -1;
        hoveredCheckbox_ = false;
        drawer_.Invalidate();
    }
}

void RemindersView::OnLButtonDown(float xDip, float yDip, WPARAM keys) {
    (void)keys;
    if (editHwnd_) CommitEdit(true);

    bool onCb = false;
    int idx = HitTestCard(xDip, yDip, onCb);
    if (idx < 0) return;

    const auto& cl = layouts_[static_cast<size_t>(idx)];
    if (cl.reminderId == 0) {
        // Clicked the bottom blank "Add reminder..." card!
        BeginEditCard(0, cl.cardRect, L"");
        return;
    }

    if (onCb) {
        for (auto& it : items_) {
            if (it.id == cl.reminderId) {
                it.completed = !it.completed;
                it.completedAt = it.completed ? CurrentTimestampIso() : L"";
                app_.OnReminderUpdated(it);
                break;
            }
        }
        return;
    }

    // Select card & begin potential vertical reorder or horizontal tear-off gesture
    selectedReminderId_ = cl.reminderId;
    pressActive_ = true;
    reorderDragging_ = false;
    reorderTargetIdx_ = -1;
    pressReminderId_ = cl.reminderId;
    pressPtDip_ = D2D1::Point2F(xDip, yDip);
    pressCardRect_ = cl.cardRect;
    SetCapture(drawer_.Hwnd());
    drawer_.Invalidate();
}

void RemindersView::OnLButtonUp(float xDip, float yDip, WPARAM keys) {
    (void)xDip; (void)yDip; (void)keys;
    if (pressActive_) {
        bool wasReordering = reorderDragging_;
        int targetIdx = reorderTargetIdx_;
        int64_t remId = pressReminderId_;
        pressActive_ = false;
        reorderDragging_ = false;
        reorderTargetIdx_ = -1;
        pressReminderId_ = 0;
        if (GetCapture() == drawer_.Hwnd()) {
            ReleaseCapture();
        }
        if (wasReordering && targetIdx >= 0 && remId > 0) {
            MoveReminderToIndex(remId, targetIdx);
        } else {
            drawer_.Invalidate();
        }
    }
}

void RemindersView::OnLButtonDblClk(float xDip, float yDip) {
    bool onCb = false;
    int idx = HitTestCard(xDip, yDip, onCb);
    if (idx < 0 || onCb) return;
    const auto& cl = layouts_[static_cast<size_t>(idx)];
    if (cl.reminderId == 0) {
        BeginEditCard(0, cl.cardRect, L"");
        return;
    }
    for (const auto& it : items_) {
        if (it.id == cl.reminderId) {
            BeginEditCard(it.id, cl.cardRect, it.text);
            break;
        }
    }
}

void RemindersView::OnRButtonUp(float xDip, float yDip, POINT screenPt) {
    if (editHwnd_) CommitEdit(true);
    bool onCb = false;
    int idx = HitTestCard(xDip, yDip, onCb);

    HMENU menu = CreatePopupMenu();
    std::optional<ReminderItem> clickedItem;
    D2D1_RECT_F clickedRect{};
    if (idx >= 0 && idx < static_cast<int>(layouts_.size()) && layouts_[static_cast<size_t>(idx)].reminderId > 0) {
        int64_t rid = layouts_[static_cast<size_t>(idx)].reminderId;
        clickedRect = layouts_[static_cast<size_t>(idx)].cardRect;
        for (const auto& it : items_) {
            if (it.id == rid) { clickedItem = it; break; }
        }
    }

    const auto& colors = GetNotePastelColors();
    HMENU colorSub = nullptr;
    int clickedItemIdx = -1;
    if (clickedItem) {
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            if (items_[static_cast<size_t>(i)].id == clickedItem->id) { clickedItemIdx = i; break; }
        }
        colorSub = CreatePopupMenu();
        for (size_t i = 0; i < colors.size(); ++i) {
            AppendMenuW(colorSub, MF_STRING | (clickedItem->noteColor == colors[i].rgb ? MF_CHECKED : 0),
                        7100 + i, colors[i].name.c_str());
        }
        AppendMenuW(menu, MF_STRING, 7001, L"Edit Reminder");
        AppendMenuW(menu, MF_STRING | (clickedItem->completed ? MF_CHECKED : 0), 7002, L"Mark Completed");
        AppendMenuW(menu, MF_STRING, 7003, clickedItem->isFloating ? L"Return Floating Note to Drawer" : L"Float Note on Desktop");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(colorSub), L"Note Color");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        UINT upFlags = MF_STRING | (clickedItemIdx <= 0 ? MF_GRAYED : 0);
        UINT dnFlags = MF_STRING | (clickedItemIdx < 0 || clickedItemIdx >= static_cast<int>(items_.size()) - 1 ? MF_GRAYED : 0);
        AppendMenuW(menu, upFlags, 7007, L"Move Up\tAlt+Up");
        AppendMenuW(menu, dnFlags, 7008, L"Move Down\tAlt+Down");
        AppendMenuW(menu, upFlags, 7009, L"Move to Top");
        AppendMenuW(menu, dnFlags, 7010, L"Move to Bottom");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 7004, L"Delete Reminder");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(menu, MF_STRING, 7005, L"New Reminder...");
    AppendMenuW(menu, MF_STRING, 7011, L"New Folder in This Drawer...");
    AppendMenuW(menu, MF_STRING, 7006, L"Clear Completed Reminders");

    app_.PushModalBlock();
    SetForegroundWindow(drawer_.Hwnd());
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, drawer_.Hwnd(), nullptr);
    PostMessageW(drawer_.Hwnd(), WM_NULL, 0, 0);
    DestroyMenu(menu);
    app_.PopModalBlock();

    if (cmd == 7001 && clickedItem) {
        BeginEditCard(clickedItem->id, clickedRect, clickedItem->text);
    } else if (cmd == 7002 && clickedItem) {
        ReminderItem updated = *clickedItem;
        updated.completed = !updated.completed;
        updated.completedAt = updated.completed ? CurrentTimestampIso() : L"";
        app_.OnReminderUpdated(updated);
    } else if (cmd == 7003 && clickedItem) {
        if (clickedItem->isFloating) {
            app_.DockReminderBackToDrawer(clickedItem->id);
        } else {
            POINT pt = screenPt;
            pt.x += 40;
            app_.TearOffReminderToDesktop(clickedItem->id, pt, POINT{ 20, 20 }, false);
        }
    } else if (cmd == 7004 && clickedItem) {
        app_.DeleteReminderById(clickedItem->id);
    } else if (cmd == 7005 && !layouts_.empty()) {
        BeginEditCard(0, layouts_.back().cardRect, L"");
    } else if (cmd == 7006) {
        std::vector<int64_t> toDelete;
        for (const auto& it : items_) {
            if (it.completed) toDelete.push_back(it.id);
        }
        for (int64_t id : toDelete) app_.DeleteReminderById(id);
    } else if (cmd == 7007 && clickedItem) {
        MoveReminderByDelta(clickedItem->id, -1);
    } else if (cmd == 7008 && clickedItem) {
        MoveReminderByDelta(clickedItem->id, +1);
    } else if (cmd == 7009 && clickedItem) {
        MoveReminderToIndex(clickedItem->id, 0);
    } else if (cmd == 7010 && clickedItem) {
        MoveReminderToIndex(clickedItem->id, static_cast<int>(items_.size()));
    } else if (cmd == 7011) {
        app_.PromptCreateFolder(drawer_.DrawerId(), false);
    } else if (clickedItem && cmd >= 7100 && cmd < 7100 + colors.size()) {
        ReminderItem updated = *clickedItem;
        updated.noteColor = colors[cmd - 7100].rgb;
        app_.OnReminderUpdated(updated);
    }
}

void RemindersView::OnMouseWheel(int delta, float xDip, float yDip) {
    (void)xDip; (void)yDip;
    if (editHwnd_) CommitEdit(true);
    scrollY_ -= (static_cast<float>(delta) / 120.0f) * 44.0f;
    ClampScroll();
    drawer_.Invalidate();
}

} // namespace sc
