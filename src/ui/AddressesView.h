#pragma once
#include "ui/FolderView.h"
#include <wil/com.h>
#include <vector>

namespace sc {

// Authentic Lotus SmartCenter 97 Addresses drawer (explore.pdf pp. 6-2, 6-8):
// - Vertical beveled A–Z + '#' Rolodex index tab strip along the left edge
// - Quick search bar + clean ruled white contact list + italic "Add Name..." row
// - Pop-out floating Contact Card window with Business / Home bottom tabs,
//   Edit pencil, Close [X], Copy Address, Phone, and Email action buttons!
class AddressesView : public IFolderView {
public:
    AddressesView(App& app, DrawerWindow& drawer);
    ~AddressesView() override;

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
    bool OnChar(wchar_t ch) override;
    bool OnKeyDown(WPARAM vk) override;
    void OnDeactivate() override;

    static LRESULT CALLBACK CardPopupWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

private:
    struct TabHit {
        wchar_t letter = 0; // 0 = All
        D2D1_RECT_F rect{};
    };
    struct RowHit {
        int64_t contactId = 0; // 0 = "Add Name..."
        D2D1_RECT_F rect{};
    };

    void RebuildFilteredList();
    void OpenContactCard(const ContactItem& c, float rowTopDip);
    void CloseContactCard();
    void OpenAddContactDialog();
    void OpenEditContactDialog(const ContactItem& c);
    void ClampScroll();

    LRESULT HandleCardPopupMsg(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void PaintCardPopup();

    App& app_;
    DrawerWindow& drawer_;
    FolderModel folder_;

    std::vector<ContactItem> allContacts_;
    std::vector<ContactItem> filteredContacts_;
    std::vector<TabHit> letterTabs_;
    std::vector<RowHit> rowHits_;

    wchar_t activeLetter_ = 0; // 0 = show all
    std::wstring searchFilter_;
    D2D1_RECT_F lastBounds_{};
    D2D1_RECT_F listArea_{};
    UINT lastDpi_ = 96;
    float scrollY_ = 0.0f;
    float contentHeight_ = 0.0f;
    int hoveredRowIdx_ = -1;
    int selectedContactIdx_ = -1;

    // Pop-out Contact Card state (explore.pdf p. 6-8!)
    HWND cardPopupHwnd_ = nullptr;
    UINT cardPopupDpi_ = 96;
    wil::com_ptr<ID2D1HwndRenderTarget> cardRt_;
    ContactItem cardContact_;
    bool cardHomeTab_ = false; // false = Business tab, true = Home tab
    std::wstring cardFeedback_;
    D2D1_RECT_F cardEditBtn_{};
    D2D1_RECT_F cardCloseBtn_{};
    D2D1_RECT_F cardAddrBtn_{};
    D2D1_RECT_F cardPhoneBtn_{};
    D2D1_RECT_F cardEmailBtn_{};
    D2D1_RECT_F cardBusTab_{};
    D2D1_RECT_F cardHomeTabRect_{};
};

} // namespace sc
