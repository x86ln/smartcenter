#pragma once
#include "ui/FolderView.h"
#include <wil/com.h>
#include <vector>
#include <set>

namespace sc {

// Authentic Lotus SmartCenter 97 Calendar drawer (explore.pdf p. 6-7 & Wikimedia PNG):
// - Teal header with Sunrise (earlier hours) button & clickable white tear-off desk calendar card(s)
// - Pop-out floating Month Calendar picker window
// - Cream ruled appointment sheet with hour/half-hour lines & red current-time indicator dot
// - Teal footer with Crescent Moon (later hours) button & ridged bars [||||||] expanding 1..7 days!
class CalendarView : public IFolderView {
public:
    CalendarView(App& app, DrawerWindow& drawer);
    ~CalendarView() override;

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
    void OnMinuteTick() override;
    void OnDeactivate() override;
    int PreferredWidthDip() const override;

    static LRESULT CALLBACK MonthPopupWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

private:
    struct ApptHit {
        AppointmentItem item;
        D2D1_RECT_F rect{};
    };
    struct SlotHit {
        std::wstring dateIso;
        int startMinutes = 0;
        D2D1_RECT_F rect{};
    };

    void OpenMonthPopup(const D2D1_RECT_F& anchorCardDip);
    void CloseMonthPopup();
    void SetDaysVisible(int days);
    void OpenNewAppointmentAt(const std::wstring& dateIso, int startMinutes);
    void OpenEditAppointment(const AppointmentItem& ap);
    void ConfirmAndDeleteAppointment(const AppointmentItem& ap);

    // Pop-out Month Picker window proc
    LRESULT HandleMonthPopupMsg(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void PaintMonthPopup();

    App& app_;
    DrawerWindow& drawer_;
    FolderModel folder_;
    std::wstring startDateIso_;
    int startHour_ = 8; // First visible hour (0..16)
    int visibleHours_ = 9;
    std::vector<AppointmentItem> appointments_;
    std::vector<ApptHit> apptHits_;
    std::vector<SlotHit> slotHits_;
    std::vector<D2D1_RECT_F> dateCardRects_;

    D2D1_RECT_F lastBounds_{};
    UINT lastDpi_ = 96;
    D2D1_RECT_F sunBtnRect_{};
    D2D1_RECT_F moonBtnRect_{};
    D2D1_RECT_F barsGripRect_{};
    D2D1_RECT_F prevDayBtnRect_{};
    D2D1_RECT_F nextDayBtnRect_{};

    int hoverZone_ = 0; // 1=sun, 2=moon, 3=bars, 4=prevDay, 5=nextDay, 100+i=dateCard
    int hoveredApptIdx_ = -1;

    // Month Picker Popup state
    HWND monthPopupHwnd_ = nullptr;
    UINT monthPopupDpi_ = 96;
    DWORD lastMonthPopupCloseTick_ = 0;
    wil::com_ptr<ID2D1HwndRenderTarget> monthRt_;
    int popupYear_ = 2026;
    int popupMonth_ = 12;
    std::set<std::wstring> popupMarkedDates_;
    D2D1_RECT_F popupPrevRect_{};
    D2D1_RECT_F popupNextRect_{};
    D2D1_RECT_F popupTodayRect_{};
    struct PopupDayCell {
        std::wstring iso;
        D2D1_RECT_F rect{};
    };
    std::vector<PopupDayCell> popupCells_;
};

} // namespace sc
