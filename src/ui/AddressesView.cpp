#include "ui/AddressesView.h"
#include "ui/DrawerWindow.h"
#include "app/App.h"
#include "ui/D2DContext.h"
#include "ui/RetroDraw.h"
#include "ui/Dialogs.h"
#include "core/WinUtil.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <optional>

namespace sc {

namespace {
constexpr const wchar_t* kCardPopupClass = L"SmartCenterContactCardClass";

bool EnsureCardPopupClass(HINSTANCE hInst) {
    static bool reg = false;
    if (reg) return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = AddressesView::CardPopupWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kCardPopupClass;
    reg = (RegisterClassExW(&wc) != 0);
    return reg;
}

bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

bool ContainsCaseInsensitive(const std::wstring& hay, const std::wstring& needle) {
    if (needle.empty()) return true;
    std::wstring h = hay, n = needle;
    std::transform(h.begin(), h.end(), h.begin(), ::towlower);
    std::transform(n.begin(), n.end(), n.begin(), ::towlower);
    return h.find(n) != std::wstring::npos;
}
} // namespace

AddressesView::AddressesView(App& app, DrawerWindow& drawer)
    : app_(app), drawer_(drawer) {}

AddressesView::~AddressesView() {
    CloseContactCard();
}

void AddressesView::SetFolder(const FolderModel& folder) {
    CloseContactCard();
    folder_ = folder;
    activeLetter_ = 0;
    searchFilter_.clear();
    scrollY_ = 0.0f;
    selectedContactIdx_ = -1;
    Reload();
}

void AddressesView::Reload() {
    allContacts_ = app_.DB().LoadContacts(folder_.id);
    RebuildFilteredList();
    drawer_.Invalidate();
}

void AddressesView::RebuildFilteredList() {
    filteredContacts_.clear();
    for (const auto& c : allContacts_) {
        if (activeLetter_ != 0 && c.IndexLetter() != activeLetter_) {
            continue;
        }
        if (!searchFilter_.empty()) {
            bool match = ContainsCaseInsensitive(c.DisplayName(), searchFilter_) ||
                         ContainsCaseInsensitive(c.company, searchFilter_) ||
                         ContainsCaseInsensitive(c.busPhone, searchFilter_) ||
                         ContainsCaseInsensitive(c.homePhone, searchFilter_) ||
                         ContainsCaseInsensitive(c.mobilePhone, searchFilter_);
            if (!match) continue;
        }
        filteredContacts_.push_back(c);
    }
    ClampScroll();
}

void AddressesView::ClampScroll() {
    float viewH = std::max(1.0f, lastBounds_.bottom - lastBounds_.top - 22.0f);
    float maxScroll = std::max(0.0f, contentHeight_ - viewH);
    scrollY_ = std::clamp(scrollY_, 0.0f, maxScroll);
}

void AddressesView::Paint(ID2D1RenderTarget* rt, const D2D1_RECT_F& boundsDip, UINT dpi, const ThemePalette& theme) {
    lastBounds_ = boundsDip;
    lastDpi_ = dpi;
    letterTabs_.clear();
    rowHits_.clear();

    retro::FillSolid(rt, boundsDip, ColorFromRgb(0xFFFFFF));
    retro::DrawThinBevel(rt, boundsDip, ColorFromRgb(0x767A82), ColorFromRgb(0xF0F2F5));

    // Left vertical Rolodex A–Z + '#' tab column (iconic detail from explore.pdf pp. 6-2 & 6-8!)
    float tabColW = 19.0f;
    D2D1_RECT_F tabStrip = D2D1::RectF(boundsDip.left + 2.0f, boundsDip.top + 2.0f,
                                       boundsDip.left + 2.0f + tabColW, boundsDip.bottom - 2.0f);
    retro::FillSolid(rt, tabStrip, ColorFromRgb(0xB4B8C0));

    // Build letter presence mask so letters with entries stand out crisply
    bool hasLetter[28]{};
    for (const auto& c : allContacts_) {
        wchar_t ch = c.IndexLetter();
        if (ch >= L'A' && ch <= L'Z') hasLetter[ch - L'A' + 1] = true;
        else hasLetter[27] = true;
    }

    static const wchar_t kLetters[] = L"*ABCDEFGHIJKLMNOPQRSTUVWXYZ#";
    int numTabs = 28;
    float tabH = std::max(10.0f, (tabStrip.bottom - tabStrip.top) / static_cast<float>(numTabs));

    wil::com_ptr<ID2D1SolidColorBrush> activeInk, presentInk, emptyInk;
    rt->CreateSolidColorBrush(ColorFromRgb(0x000000), activeInk.put());
    rt->CreateSolidColorBrush(ColorFromRgb(0x1C2434), presentInk.put());
    rt->CreateSolidColorBrush(ColorFromRgb(0x6E737D), emptyInk.put());

    for (int i = 0; i < numTabs; ++i) {
        wchar_t ch = (i == 0) ? 0 : kLetters[i];
        float y0 = std::floor(tabStrip.top + i * tabH);
        float y1 = std::floor(tabStrip.top + (i + 1) * tabH);
        D2D1_RECT_F tr = D2D1::RectF(tabStrip.left, y0, tabStrip.right, y1);
        letterTabs_.push_back({ ch, tr });

        bool isAct = (activeLetter_ == ch);
        if (isAct) {
            retro::FillSolid(rt, tr, ColorFromRgb(0xFFFFFF));
            retro::DrawThinBevel(rt, tr, ColorFromRgb(0xFFFFFF), ColorFromRgb(0x767A82));
        } else {
            retro::FillSolid(rt, tr, ColorFromRgb(hasLetter[i] || i == 0 ? 0xD2D0C8 : 0xBEBDB6));
            retro::DrawThinBevel(rt, tr, ColorFromRgb(0xECEAE4), ColorFromRgb(0x6E7076));
        }
        wchar_t disp[2] = { kLetters[i], 0 };
        ID2D1SolidColorBrush* br = isAct ? activeInk.get() : ((i == 0 || hasLetter[i]) ? presentInk.get() : emptyInk.get());
        if (br) {
            rt->DrawTextW(disp, 1, isAct ? D2DContext::Instance().FontSmallBold() : D2DContext::Instance().FontSmallCenter(),
                          tr, br);
        }
    }

    // Right side: compact search hint bar + ruled address book paper
    float listLeft = tabStrip.right + 2.0f;
    float listRight = boundsDip.right - 2.0f;
    D2D1_RECT_F searchR = D2D1::RectF(listLeft + 2.0f, boundsDip.top + 4.0f, listRight - 2.0f, boundsDip.top + 22.0f);
    retro::FillSolid(rt, searchR, ColorFromRgb(0xF8F8F4));
    retro::DrawThinBevel(rt, searchR, ColorFromRgb(0x808080), ColorFromRgb(0xFFFFFF));
    {
        std::wstring sTxt = searchFilter_.empty() ? L"Type to search..." : searchFilter_;
        wil::com_ptr<ID2D1SolidColorBrush> sB;
        rt->CreateSolidColorBrush(ColorFromRgb(searchFilter_.empty() ? 0x8A8E96 : 0x161616), sB.put());
        if (sB) {
            rt->DrawTextW(sTxt.c_str(), static_cast<UINT32>(sTxt.size()),
                          D2DContext::Instance().FontSmall(),
                          D2D1::RectF(searchR.left + 4.0f, searchR.top, searchR.right - 4.0f, searchR.bottom),
                          sB.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }

    D2D1_RECT_F listArea = D2D1::RectF(listLeft, searchR.bottom + 3.0f, listRight, boundsDip.bottom - 2.0f);
    listArea_ = listArea;
    float rowH = 22.0f;
    contentHeight_ = static_cast<float>(filteredContacts_.size() + 1) * rowH + 6.0f;
    ClampScroll();

    rt->PushAxisAlignedClip(listArea, D2D1_ANTIALIAS_MODE_ALIASED);

    wil::com_ptr<ID2D1SolidColorBrush> ruleB, nameB, addB, selTxtB;
    rt->CreateSolidColorBrush(ColorFromRgb(0xE6E4DC), ruleB.put());
    rt->CreateSolidColorBrush(ColorFromRgb(0x16181C), nameB.put());
    rt->CreateSolidColorBrush(ColorFromRgb(0x6E727C), addB.put());
    rt->CreateSolidColorBrush(ColorFromRgb(theme.selectionText), selTxtB.put());

    // Subtle ruled paper lines
    for (float ry = listArea.top + rowH; ry < listArea.bottom; ry += rowH) {
        if (ruleB) rt->FillRectangle(D2D1::RectF(listArea.left + 2.0f, ry, listArea.right - 2.0f, ry + 1.0f), ruleB.get());
    }

    float y = listArea.top - scrollY_;
    for (int i = 0; i < static_cast<int>(filteredContacts_.size()); ++i) {
        const auto& c = filteredContacts_[static_cast<size_t>(i)];
        D2D1_RECT_F rr = D2D1::RectF(listArea.left + 1.0f, y, listArea.right - 1.0f, y + rowH);
        rowHits_.push_back({ c.id, rr });

        if (rr.bottom >= listArea.top && rr.top <= listArea.bottom) {
            bool sel = (i == selectedContactIdx_);
            bool hov = (i == hoveredRowIdx_);
            if (sel) retro::FillSolid(rt, rr, ColorFromRgb(theme.selectionBg));
            else if (hov) retro::FillSolid(rt, rr, ColorFromRgb(0xE8EFFA));

            std::wstring name = c.DisplayName();
            if (auto* br = sel ? selTxtB.get() : nameB.get()) {
                rt->DrawTextW(name.c_str(), static_cast<UINT32>(name.size()),
                              D2DContext::Instance().FontUi(),
                              D2D1::RectF(rr.left + 5.0f, rr.top, rr.right - 4.0f, rr.bottom),
                              br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
        y += rowH;
    }

    // Authentic "Add Name..." slot right below entries (explore.pdf pp. 6-2 & 6-8!)
    {
        D2D1_RECT_F addR = D2D1::RectF(listArea.left + 1.0f, y, listArea.right - 1.0f, y + rowH);
        int addIdx = static_cast<int>(rowHits_.size());
        rowHits_.push_back({ 0, addR });
        if (addIdx == hoveredRowIdx_) {
            retro::FillSolid(rt, addR, ColorFromRgb(0xEEF4FF));
        }
        if (addB) {
            rt->DrawTextW(L"Add Name...", 11, D2DContext::Instance().FontUi(),
                          D2D1::RectF(addR.left + 5.0f, addR.top, addR.right - 4.0f, addR.bottom),
                          addB.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }

    rt->PopAxisAlignedClip();
}

void AddressesView::OnMouseMove(float xDip, float yDip, WPARAM keys) {
    (void)keys;
    int hr = -1;
    if (PtInRectF(listArea_, xDip, yDip)) {
        for (int i = 0; i < static_cast<int>(rowHits_.size()); ++i) {
            if (PtInRectF(rowHits_[static_cast<size_t>(i)].rect, xDip, yDip)) {
                hr = i;
                break;
            }
        }
    }
    if (hr != hoveredRowIdx_) {
        hoveredRowIdx_ = hr;
        drawer_.Invalidate();
    }
}

void AddressesView::OnMouseLeave() {
    if (hoveredRowIdx_ != -1) {
        hoveredRowIdx_ = -1;
        drawer_.Invalidate();
    }
}

void AddressesView::OnLButtonDown(float xDip, float yDip, WPARAM keys) {
    (void)keys;
    // Check A–Z vertical Rolodex tabs
    for (const auto& t : letterTabs_) {
        if (PtInRectF(t.rect, xDip, yDip)) {
            activeLetter_ = (activeLetter_ == t.letter) ? 0 : t.letter;
            selectedContactIdx_ = -1;
            scrollY_ = 0.0f;
            CloseContactCard();
            RebuildFilteredList();
            drawer_.Invalidate();
            return;
        }
    }

    // Check contact rows & "Add Name..." (clipped strictly to listArea_ so scrolled rows never hijack search bar!)
    if (PtInRectF(listArea_, xDip, yDip)) {
        for (int i = 0; i < static_cast<int>(rowHits_.size()); ++i) {
            if (PtInRectF(rowHits_[static_cast<size_t>(i)].rect, xDip, yDip)) {
                if (rowHits_[static_cast<size_t>(i)].contactId == 0) {
                    OpenAddContactDialog();
                    return;
                }
                selectedContactIdx_ = i;
                drawer_.Invalidate();
                if (i < static_cast<int>(filteredContacts_.size())) {
                    OpenContactCard(filteredContacts_[static_cast<size_t>(i)], rowHits_[static_cast<size_t>(i)].rect.top);
                }
                return;
            }
        }
    }
}

void AddressesView::OnLButtonUp(float xDip, float yDip, WPARAM keys) {
    (void)xDip; (void)yDip; (void)keys;
}

void AddressesView::OnLButtonDblClk(float xDip, float yDip) {
    if (!PtInRectF(listArea_, xDip, yDip)) return;
    for (int i = 0; i < static_cast<int>(rowHits_.size()); ++i) {
        if (PtInRectF(rowHits_[static_cast<size_t>(i)].rect, xDip, yDip) &&
            rowHits_[static_cast<size_t>(i)].contactId > 0 &&
            i < static_cast<int>(filteredContacts_.size())) {
            OpenEditContactDialog(filteredContacts_[static_cast<size_t>(i)]);
            return;
        }
    }
}

void AddressesView::OnRButtonUp(float xDip, float yDip, POINT screenPt) {
    std::optional<ContactItem> hitC;
    if (PtInRectF(listArea_, xDip, yDip)) {
        for (int i = 0; i < static_cast<int>(rowHits_.size()); ++i) {
            if (PtInRectF(rowHits_[static_cast<size_t>(i)].rect, xDip, yDip) &&
                rowHits_[static_cast<size_t>(i)].contactId > 0 &&
                i < static_cast<int>(filteredContacts_.size())) {
                selectedContactIdx_ = i;
                hitC = filteredContacts_[static_cast<size_t>(i)];
                drawer_.Invalidate();
                break;
            }
        }
    }

    HMENU menu = CreatePopupMenu();
    if (hitC) {
        AppendMenuW(menu, MF_STRING, 9001, L"View Address Card");
        AppendMenuW(menu, MF_STRING, 9002, L"Edit Contact...");
        AppendMenuW(menu, MF_STRING, 9003, L"Delete Contact");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(menu, MF_STRING, 9004, L"New Contact...");
    if (!searchFilter_.empty() || activeLetter_ != 0) {
        AppendMenuW(menu, MF_STRING, 9005, L"Show All Contacts");
    }

    app_.PushModalBlock();
    SetForegroundWindow(drawer_.Hwnd());
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, drawer_.Hwnd(), nullptr);
    PostMessageW(drawer_.Hwnd(), WM_NULL, 0, 0);
    DestroyMenu(menu);
    app_.PopModalBlock();

    if (cmd == 9001 && hitC) {
        OpenContactCard(*hitC, yDip);
    } else if (cmd == 9002 && hitC) {
        OpenEditContactDialog(*hitC);
    } else if (cmd == 9003 && hitC) {
        CloseContactCard();
        app_.DB().DeleteContact(hitC->id);
        Reload();
    } else if (cmd == 9004) {
        OpenAddContactDialog();
    } else if (cmd == 9005) {
        searchFilter_.clear();
        activeLetter_ = 0;
        RebuildFilteredList();
        drawer_.Invalidate();
    }
}

void AddressesView::OnMouseWheel(int delta, float xDip, float yDip) {
    (void)xDip; (void)yDip;
    scrollY_ -= (static_cast<float>(delta) / 120.0f) * 44.0f;
    ClampScroll();
    drawer_.Invalidate();
}

bool AddressesView::OnChar(wchar_t ch) {
    if (ch == L'\b') {
        if (!searchFilter_.empty()) {
            searchFilter_.pop_back();
            RebuildFilteredList();
            drawer_.Invalidate();
            return true;
        }
        return false;
    }
    if (ch >= 32 && ch != 127) {
        searchFilter_.push_back(ch);
        RebuildFilteredList();
        drawer_.Invalidate();
        return true;
    }
    return false;
}

bool AddressesView::OnKeyDown(WPARAM vk) {
    if (vk == VK_ESCAPE && !searchFilter_.empty()) {
        searchFilter_.clear();
        RebuildFilteredList();
        drawer_.Invalidate();
        return true;
    }
    return false;
}

void AddressesView::OnDeactivate() {
    CloseContactCard();
}

void AddressesView::OpenAddContactDialog() {
    ContactItem c;
    c.folderId = folder_.id;
    bool del = false;
    if (ShowContactDialog(drawer_.Hwnd(), c, true, del)) {
        app_.DB().CreateContact(c);
        Reload();
    }
}

void AddressesView::OpenEditContactDialog(const ContactItem& c) {
    ContactItem copy = c;
    bool del = false;
    if (ShowContactDialog(drawer_.Hwnd(), copy, false, del)) {
        CloseContactCard();
        if (del) {
            app_.DB().DeleteContact(copy.id);
        } else {
            app_.DB().UpdateContact(copy);
        }
        Reload();
    }
}

void AddressesView::OpenContactCard(const ContactItem& c, float rowTopDip) {
    CloseContactCard();
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!EnsureCardPopupClass(hInst)) return;

    cardContact_ = c;
    // Prefer whichever tab has info (default Business, fall back to Home if Business is blank)
    bool hasBus = !c.company.empty() || !c.busAddress.empty() || !c.busPhone.empty() || !c.busEmail.empty();
    bool hasHome = !c.homeAddress.empty() || !c.homePhone.empty() || !c.homeEmail.empty() || !c.mobilePhone.empty();
    cardHomeTab_ = (!hasBus && hasHome);
    cardFeedback_.clear();

    RECT drawerWin{};
    GetWindowRect(drawer_.Hwnd(), &drawerWin);
    int cardW = DipToPx(256, lastDpi_);
    int cardH = DipToPx(172, lastDpi_);

    // Classic SmartCenter pops the card to the LEFT of the Addresses drawer (explore.pdf p. 6-8!),
    // flipping right if too close to the left screen edge of the drawer's active monitor.
    RECT monBounds{};
    HMONITOR hmon = MonitorFromWindow(drawer_.Hwnd(), MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    if (hmon && GetMonitorInfoW(hmon, &mi)) {
        monBounds = mi.rcMonitor;
    } else {
        monBounds = FindMonitorByDevice(app_.Settings().monitorDevice).bounds;
    }
    int xPx = drawerWin.left - cardW - 2;
    if (xPx < monBounds.left + 4) {
        xPx = drawerWin.right + 2;
    }
    int maxX = std::max<int>(monBounds.left + 4, monBounds.right - cardW - 4);
    int maxY = std::max<int>(monBounds.top + 4, monBounds.bottom - cardH - 4);
    xPx = std::clamp<int>(xPx, monBounds.left + 4, maxX);
    int yPx = drawerWin.top + DipToPx(static_cast<int>(rowTopDip), lastDpi_);
    yPx = std::clamp<int>(yPx, monBounds.top + 4, maxY);

    cardPopupHwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kCardPopupClass, c.DisplayName().c_str(),
        WS_POPUP | WS_VISIBLE,
        xPx, yPx, cardW, cardH,
        drawer_.Hwnd(), nullptr, hInst, this);
    if (cardPopupHwnd_) {
        cardPopupDpi_ = GetWindowDpiSafe(cardPopupHwnd_);
        SetForegroundWindow(cardPopupHwnd_);
    }
}

void AddressesView::CloseContactCard() {
    cardRt_.reset();
    if (cardPopupHwnd_ && IsWindow(cardPopupHwnd_)) {
        SetWindowLongPtrW(cardPopupHwnd_, GWLP_USERDATA, 0);
        DestroyWindow(cardPopupHwnd_);
    }
    cardPopupHwnd_ = nullptr;
}

LRESULT CALLBACK AddressesView::CardPopupWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    AddressesView* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<AddressesView*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->cardPopupHwnd_ = hwnd;
    } else {
        self = reinterpret_cast<AddressesView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleCardPopupMsg(hwnd, msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT AddressesView::HandleCardPopupMsg(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        PaintCardPopup();
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN: {
        float xDip = PxToDipF(GET_X_LPARAM(lp), cardPopupDpi_);
        float yDip = PxToDipF(GET_Y_LPARAM(lp), cardPopupDpi_);
        if (PtInRectF(cardCloseBtn_, xDip, yDip)) {
            CloseContactCard();
            return 0;
        }
        if (PtInRectF(cardEditBtn_, xDip, yDip)) {
            ContactItem c = cardContact_;
            CloseContactCard(); // Destroy card BEFORE opening modal dialog (no re-entrant WM_ACTIVATE destroy!)
            OpenEditContactDialog(c);
            return 0;
        }
        if (PtInRectF(cardBusTab_, xDip, yDip)) {
            cardHomeTab_ = false;
            cardFeedback_.clear();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (PtInRectF(cardHomeTabRect_, xDip, yDip)) {
            cardHomeTab_ = true;
            cardFeedback_.clear();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (PtInRectF(cardAddrBtn_, xDip, yDip)) {
            std::wstring full = cardContact_.DisplayName();
            if (!cardHomeTab_ && !cardContact_.company.empty()) full += L"\r\n" + cardContact_.company;
            const auto& addr = cardHomeTab_ ? cardContact_.homeAddress : cardContact_.busAddress;
            if (!addr.empty()) full += L"\r\n" + addr;
            CopyTextToClipboard(hwnd, full);
            cardFeedback_ = L"Address copied to clipboard";
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (PtInRectF(cardPhoneBtn_, xDip, yDip)) {
            const auto& ph = cardHomeTab_
                ? (!cardContact_.homePhone.empty() ? cardContact_.homePhone : cardContact_.mobilePhone)
                : (!cardContact_.busPhone.empty() ? cardContact_.busPhone : cardContact_.mobilePhone);
            if (!ph.empty()) {
                CopyTextToClipboard(hwnd, ph);
                cardFeedback_ = L"Phone number copied";
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (PtInRectF(cardEmailBtn_, xDip, yDip)) {
            const auto& em = cardHomeTab_ ? cardContact_.homeEmail : cardContact_.busEmail;
            if (!em.empty()) {
                LaunchTarget(hwnd, L"mailto:" + em);
            }
            return 0;
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            CloseContactCard();
            return 0;
        }
        break;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) {
            CloseContactCard();
            return 0;
        }
        break;
    case WM_DPICHANGED: {
        cardPopupDpi_ = HIWORD(wp);
        if (cardRt_) cardRt_->SetDpi(static_cast<float>(cardPopupDpi_), static_cast<float>(cardPopupDpi_));
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_DESTROY:
        cardRt_.reset();
        cardPopupHwnd_ = nullptr;
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void AddressesView::PaintCardPopup() {
    if (!cardPopupHwnd_) return;
    RECT rc{};
    GetClientRect(cardPopupHwnd_, &rc);
    if (!cardRt_) {
        cardRt_ = D2DContext::Instance().CreateHwndRenderTarget(
            cardPopupHwnd_,
            static_cast<UINT>(std::max<LONG>(1, rc.right - rc.left)),
            static_cast<UINT>(std::max<LONG>(1, rc.bottom - rc.top)),
            cardPopupDpi_);
    }
    if (!cardRt_) return;

    float wDip = PxToDipF(rc.right - rc.left, cardPopupDpi_);
    float hDip = PxToDipF(rc.bottom - rc.top, cardPopupDpi_);
    const auto& theme = GetThemePalette(app_.Settings().theme);

    cardRt_->BeginDraw();
    cardRt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    // Classic Rolodex index card body with 2px drop shadow & crisp frame (explore.pdf p. 6-8!)
    cardRt_->Clear(ColorFromRgb(0x383C44));
    D2D1_RECT_F body = D2D1::RectF(0.0f, 0.0f, wDip - 2.0f, hDip - 2.0f);
    retro::FillSolid(cardRt_.get(), body, ColorFromRgb(0xFFFDF8));

    wil::com_ptr<ID2D1SolidColorBrush> borderB, inkB, mutedB, feedbackB;
    cardRt_->CreateSolidColorBrush(ColorFromRgb(0x1C1E22), borderB.put());
    cardRt_->CreateSolidColorBrush(ColorFromRgb(0x14161A), inkB.put());
    cardRt_->CreateSolidColorBrush(ColorFromRgb(0x666A72), mutedB.put());
    cardRt_->CreateSolidColorBrush(ColorFromRgb(0x186B3A), feedbackB.put());

    if (borderB) {
        cardRt_->DrawRectangle(D2D1::RectF(0.5f, 0.5f, body.right - 0.5f, body.bottom - 0.5f), borderB.get(), 1.0f);
    }

    // Header: Bold Contact Name + Edit & Close buttons (explore.pdf p. 6-8!)
    cardCloseBtn_ = D2D1::RectF(body.right - 20.0f, 4.0f, body.right - 4.0f, 20.0f);
    cardEditBtn_  = D2D1::RectF(cardCloseBtn_.left - 36.0f, 4.0f, cardCloseBtn_.left - 3.0f, 20.0f);
    retro::DrawClassicButton(cardRt_.get(), cardEditBtn_, theme, false, false);
    retro::DrawClassicButton(cardRt_.get(), cardCloseBtn_, theme, false, false);
    if (inkB) {
        std::wstring title = cardContact_.DisplayName();
        cardRt_->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()),
                           D2DContext::Instance().FontUiBold(),
                           D2D1::RectF(8.0f, 3.0f, cardEditBtn_.left - 4.0f, 22.0f), inkB.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        cardRt_->DrawTextW(L"Edit", 4, D2DContext::Instance().FontSmallBold(), cardEditBtn_, inkB.get());
        cardRt_->DrawTextW(L"X", 1, D2DContext::Instance().FontSmallBold(), cardCloseBtn_, inkB.get());
    }
    retro::FillSolid(cardRt_.get(), D2D1::RectF(4.0f, 23.0f, body.right - 4.0f, 24.0f), ColorFromRgb(0xC8C4B8));

    // Three classic square tactile icon buttons down the left side (Address, Phone, Email)
    cardAddrBtn_  = D2D1::RectF(8.0f, 30.0f, 30.0f, 52.0f);
    cardPhoneBtn_ = D2D1::RectF(8.0f, 76.0f, 30.0f, 98.0f);
    cardEmailBtn_ = D2D1::RectF(8.0f, 106.0f, 30.0f, 128.0f);
    retro::DrawClassicButton(cardRt_.get(), cardAddrBtn_, theme, false, false);
    retro::DrawClassicButton(cardRt_.get(), cardPhoneBtn_, theme, false, false);
    retro::DrawClassicButton(cardRt_.get(), cardEmailBtn_, theme, false, false);

    // Draw crisp icons inside buttons
    retro::DrawRetroIcon(cardRt_.get(), D2D1::RectF(11.0f, 33.0f, 27.0f, 49.0f), L"docs");
    if (inkB) {
        cardRt_->DrawTextW(L"Tel", 3, D2DContext::Instance().FontSmallBold(), cardPhoneBtn_, inkB.get());
        cardRt_->DrawTextW(L"@", 1, D2DContext::Instance().FontSmallBold(), cardEmailBtn_, inkB.get());
    }

    // Details for Business vs Home tab
    std::wstring addrBlock;
    if (!cardHomeTab_) {
        if (!cardContact_.company.empty()) addrBlock += cardContact_.company + L"\n";
        addrBlock += cardContact_.busAddress;
    } else {
        addrBlock = cardContact_.homeAddress;
    }
    if (addrBlock.empty()) addrBlock = L"(No address)";

    std::wstring phoneStr = cardHomeTab_ ? cardContact_.homePhone : cardContact_.busPhone;
    if (!cardContact_.mobilePhone.empty()) {
        if (!phoneStr.empty()) phoneStr += L"  |  Mob: " + cardContact_.mobilePhone;
        else phoneStr = L"Mob: " + cardContact_.mobilePhone;
    }
    if (phoneStr.empty()) phoneStr = L"(No phone)";

    std::wstring emailStr = cardHomeTab_ ? cardContact_.homeEmail : cardContact_.busEmail;
    if (emailStr.empty()) emailStr = L"(No e-mail)";

    if (inkB && mutedB) {
        cardRt_->DrawTextW(addrBlock.c_str(), static_cast<UINT32>(addrBlock.size()),
                           D2DContext::Instance().FontNote(),
                           D2D1::RectF(36.0f, 30.0f, body.right - 8.0f, 74.0f),
                           addrBlock == L"(No address)" ? mutedB.get() : inkB.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        cardRt_->DrawTextW(phoneStr.c_str(), static_cast<UINT32>(phoneStr.size()),
                           D2DContext::Instance().FontUi(),
                           D2D1::RectF(36.0f, 76.0f, body.right - 8.0f, 98.0f),
                           phoneStr == L"(No phone)" ? mutedB.get() : inkB.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        cardRt_->DrawTextW(emailStr.c_str(), static_cast<UINT32>(emailStr.size()),
                           D2DContext::Instance().FontUi(),
                           D2D1::RectF(36.0f, 106.0f, body.right - 8.0f, 128.0f),
                           emailStr == L"(No e-mail)" ? mutedB.get() : inkB.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    if (!cardFeedback_.empty() && feedbackB) {
        cardRt_->DrawTextW(cardFeedback_.c_str(), static_cast<UINT32>(cardFeedback_.size()),
                           D2DContext::Instance().FontSmall(),
                           D2D1::RectF(8.0f, 130.0f, body.right - 8.0f, 145.0f), feedbackB.get());
    }

    // Bottom Business | Home classic folder tabs (faithful to explore.pdf p. 6-8!)
    float tabTop = body.bottom - 22.0f;
    float midX = body.right * 0.5f;
    cardBusTab_      = D2D1::RectF(2.0f, tabTop, midX, body.bottom - 1.0f);
    cardHomeTabRect_ = D2D1::RectF(midX, tabTop, body.right - 2.0f, body.bottom - 1.0f);

    retro::FillSolid(cardRt_.get(), cardBusTab_, ColorFromRgb(!cardHomeTab_ ? 0xFFFDF8 : 0xD2D0C8));
    retro::FillSolid(cardRt_.get(), cardHomeTabRect_, ColorFromRgb(cardHomeTab_ ? 0xFFFDF8 : 0xD2D0C8));
    retro::DrawThinBevel(cardRt_.get(), cardBusTab_, ColorFromRgb(0xFFFFFF), ColorFromRgb(0x666666));
    retro::DrawThinBevel(cardRt_.get(), cardHomeTabRect_, ColorFromRgb(0xFFFFFF), ColorFromRgb(0x666666));
    if (inkB) {
        cardRt_->DrawTextW(L"Business", 8, !cardHomeTab_ ? D2DContext::Instance().FontSmallBold() : D2DContext::Instance().FontSmallCenter(),
                           cardBusTab_, inkB.get());
        cardRt_->DrawTextW(L"Home", 4, cardHomeTab_ ? D2DContext::Instance().FontSmallBold() : D2DContext::Instance().FontSmallCenter(),
                           cardHomeTabRect_, inkB.get());
    }

    if (cardRt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        cardRt_.reset();
    }
}

} // namespace sc
