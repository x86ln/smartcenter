#include "ui/CalendarView.h"
#include "ui/DrawerWindow.h"
#include "app/App.h"
#include "ui/D2DContext.h"
#include "ui/RetroDraw.h"
#include "ui/Dialogs.h"
#include "core/WinUtil.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>

namespace sc {

namespace {
constexpr const wchar_t* kMonthPopupClass = L"SmartCenterMonthPopupClass";

bool EnsureMonthPopupClass(HINSTANCE hInst) {
    static bool reg = false;
    if (reg) return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = CalendarView::MonthPopupWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kMonthPopupClass;
    reg = (RegisterClassExW(&wc) != 0);
    return reg;
}

bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}
} // namespace

CalendarView::CalendarView(App& app, DrawerWindow& drawer)
    : app_(app), drawer_(drawer), startDateIso_(TodayIsoDate()) {}

CalendarView::~CalendarView() {
    CloseMonthPopup();
}

void CalendarView::SetFolder(const FolderModel& folder) {
    CloseMonthPopup();
    folder_ = folder;
    if (startDateIso_.empty()) startDateIso_ = TodayIsoDate();
    Reload();
}

void CalendarView::Reload() {
    int days = std::clamp(folder_.calendarDays, 1, 7);
    std::wstring endIso = OffsetIsoDate(startDateIso_, days - 1);
    appointments_ = app_.DB().LoadAppointmentsInRange(folder_.id, startDateIso_, endIso);
    drawer_.Invalidate();
}

int CalendarView::PreferredWidthDip() const {
    int days = std::clamp(folder_.calendarDays, 1, 7);
    if (days <= 1) return 0; // Respect user's drawer width in 1-day view
    return 62 + days * 138;
}

void CalendarView::SetDaysVisible(int days) {
    days = std::clamp(days, 1, 7);
    if (folder_.calendarDays != days) {
        folder_.calendarDays = days;
        app_.DB().UpdateFolder(folder_);
        drawer_.UpdateFolderModel(folder_);
        Reload();
        drawer_.SyncPreferredWidth();
    }
}

void CalendarView::Paint(ID2D1RenderTarget* rt, const D2D1_RECT_F& boundsDip, UINT dpi, const ThemePalette& theme) {
    (void)theme;
    lastBounds_ = boundsDip;
    lastDpi_ = dpi;
    apptHits_.clear();
    slotHits_.clear();
    dateCardRects_.clear();

    const uint32_t tealBg = folder_.tabColor ? folder_.tabColor : 0x007B7B;
    D2D1_COLOR_F tealColor = ColorFromRgb(tealBg);

    retro::FillSolid(rt, boundsDip, tealColor);
    retro::DrawThinBevel(rt, boundsDip, AdjustBrightness(tealColor, -0.22f), AdjustBrightness(tealColor, 0.22f));

    int days = std::clamp(folder_.calendarDays, 1, 7);
    float leftPad = 4.0f;
    float rightPad = 4.0f;
    float headerH = 56.0f;
    float footerH = 28.0f;
    float gutterW = 46.0f;

    float contentLeft = boundsDip.left + leftPad;
    float contentRight = boundsDip.right - rightPad;
    float gridTop = boundsDip.top + headerH;
    float gridBottom = std::max(gridTop + 80.0f, boundsDip.bottom - footerH);

    // 1. TOP HEADER: Sunrise button on left + tear-off white calendar date card(s) per visible day!
    sunBtnRect_ = D2D1::RectF(contentLeft + 6.0f, gridTop - 25.0f, contentLeft + 34.0f, gridTop - 5.0f);
    retro::DrawSunButton(rt, sunBtnRect_, hoverZone_ == 1, false);

    // Tiny day-navigation arrows above sunrise button so Mum can step days effortlessly
    prevDayBtnRect_ = D2D1::RectF(contentLeft + 4.0f, boundsDip.top + 6.0f, contentLeft + 21.0f, boundsDip.top + 22.0f);
    nextDayBtnRect_ = D2D1::RectF(contentLeft + 23.0f, boundsDip.top + 6.0f, contentLeft + 40.0f, boundsDip.top + 22.0f);
    retro::DrawClassicButton(rt, prevDayBtnRect_, theme, false, hoverZone_ == 4);
    retro::DrawClassicButton(rt, nextDayBtnRect_, theme, false, hoverZone_ == 5);
    wil::com_ptr<ID2D1SolidColorBrush> darkInk;
    rt->CreateSolidColorBrush(ColorFromRgb(0x1C1E22), darkInk.put());
    if (darkInk) {
        rt->DrawTextW(L"<", 1, D2DContext::Instance().FontSmallBold(), prevDayBtnRect_, darkInk.get());
        rt->DrawTextW(L">", 1, D2DContext::Instance().FontSmallBold(), nextDayBtnRect_, darkInk.get());
    }

    float daysAreaLeft = contentLeft + gutterW;
    float dayColW = std::max(60.0f, (contentRight - daysAreaLeft) / static_cast<float>(days));

    for (int d = 0; d < days; ++d) {
        std::wstring iso = OffsetIsoDate(startDateIso_, d);
        int y = 0, m = 0, day = 0;
        ParseIsoDate(iso, y, m, day);
        int dow = DayOfWeekForDate(y, m, day);

        float colCenter = daysAreaLeft + (d + 0.5f) * dayColW;
        float cardW = std::min(54.0f, dayColW - 8.0f);
        D2D1_RECT_F cardR = D2D1::RectF(std::floor(colCenter - cardW * 0.5f), boundsDip.top + 4.0f,
                                        std::floor(colCenter + cardW * 0.5f), gridTop - 5.0f);
        dateCardRects_.push_back(cardR);
        retro::DrawTearOffDateCard(rt, cardR, ShortWeekdayName(dow), day, ShortMonthName(m),
                                   hoverZone_ == (100 + d), false);
    }

    // 2. MAIN CREAM LEGAL-PAD APPOINTMENT SHEET (explore.pdf p. 6-7 & Wikimedia PNG!)
    D2D1_RECT_F gridRect = D2D1::RectF(contentLeft, gridTop, contentRight, gridBottom);
    retro::FillSolid(rt, gridRect, ColorFromRgb(0xFFFDF0)); // Warm cream paper
    retro::FillSolid(rt, D2D1::RectF(gridRect.left, gridRect.top, daysAreaLeft, gridRect.bottom),
                     ColorFromRgb(0xFAF4D8)); // Slightly deeper warm cream for time gutter

    float gridH = gridRect.bottom - gridRect.top;
    visibleHours_ = std::clamp(static_cast<int>(std::floor(gridH / 28.0f)), 5, 14);
    if (startHour_ + visibleHours_ > 24) {
        startHour_ = std::max(0, 24 - visibleHours_);
    }
    float hourH = gridH / static_cast<float>(visibleHours_);

    wil::com_ptr<ID2D1SolidColorBrush> lineSolid, lineDot, gutterInk, ampmInk, redDotBrush;
    rt->CreateSolidColorBrush(ColorFromRgb(0xB8B49E), lineSolid.put());
    rt->CreateSolidColorBrush(ColorFromRgb(0xDDD8C0), lineDot.put());
    rt->CreateSolidColorBrush(ColorFromRgb(0x28241C), gutterInk.put());
    rt->CreateSolidColorBrush(ColorFromRgb(0x645E4C), ampmInk.put());
    rt->CreateSolidColorBrush(ColorFromRgb(0xD82020), redDotBrush.put());

    // Hour & half-hour horizontal lines + hour numerals
    for (int i = 0; i < visibleHours_; ++i) {
        int hr = startHour_ + i;
        float y0 = std::floor(gridRect.top + i * hourH);
        float yHalf = std::floor(y0 + hourH * 0.5f);

        if (i > 0 && lineSolid) {
            rt->FillRectangle(D2D1::RectF(gridRect.left, y0, gridRect.right, y0 + 1.0f), lineSolid.get());
        }
        if (lineDot) {
            // Dotted half-hour line across appointment columns
            for (float dx = daysAreaLeft + 2.0f; dx < gridRect.right - 2.0f; dx += 4.0f) {
                rt->FillRectangle(D2D1::RectF(dx, yHalf, dx + 2.0f, yHalf + 1.0f), lineDot.get());
            }
        }

        // Hour text ("8 00", "12 00", "1 00" + "AM"/"PM" on top slot & noon transition, faithful to explore.pdf p. 6-7!)
        int dispHr = hr % 12;
        if (dispHr == 0) dispHr = 12;
        wchar_t hrBuf[16]{};
        swprintf_s(hrBuf, L"%d", dispHr);
        if (gutterInk) {
            D2D1_RECT_F hrR = D2D1::RectF(gridRect.left + 2.0f, y0 + 2.0f, daysAreaLeft - 17.0f, y0 + 18.0f);
            rt->DrawTextW(hrBuf, static_cast<UINT32>(wcslen(hrBuf)),
                          D2DContext::Instance().FontCalHour(), hrR, gutterInk.get());
        }
        if (ampmInk) {
            D2D1_RECT_F minR = D2D1::RectF(daysAreaLeft - 16.0f, y0 + 2.0f, daysAreaLeft - 2.0f, y0 + 14.0f);
            rt->DrawTextW(L"00", 2, D2DContext::Instance().FontSmall(), minR, ampmInk.get());
            if (i == 0 || hr == 12) {
                const wchar_t* suffix = (hr < 12) ? L"AM" : L"PM";
                D2D1_RECT_F apR = D2D1::RectF(daysAreaLeft - 20.0f, y0 + 13.0f, daysAreaLeft - 2.0f, y0 + 25.0f);
                rt->DrawTextW(suffix, 2, D2DContext::Instance().FontSmall(), apR, ampmInk.get());
            }
        }

        // Record clickable slot hit rects per day
        for (int d = 0; d < days; ++d) {
            float colL = daysAreaLeft + d * dayColW;
            float colR = colL + dayColW;
            slotHits_.push_back({ OffsetIsoDate(startDateIso_, d), hr * 60, D2D1::RectF(colL, y0, colR, y0 + hourH) });
        }
    }

    // Vertical column dividers
    if (lineSolid) {
        for (int d = 0; d < days; ++d) {
            float xDiv = std::floor(daysAreaLeft + d * dayColW);
            rt->FillRectangle(D2D1::RectF(xDiv, gridRect.top, xDiv + 1.0f, gridRect.bottom), lineSolid.get());
        }
    }

    // Draw appointment blocks!
    int viewStartMin = startHour_ * 60;
    int viewEndMin = (startHour_ + visibleHours_) * 60;

    rt->PushAxisAlignedClip(D2D1::RectF(daysAreaLeft + 1.0f, gridRect.top + 1.0f, gridRect.right - 1.0f, gridRect.bottom - 1.0f),
                            D2D1_ANTIALIAS_MODE_ALIASED);

    for (int d = 0; d < days; ++d) {
        std::wstring iso = OffsetIsoDate(startDateIso_, d);
        float colL = daysAreaLeft + d * dayColW + 2.0f;
        float colR = daysAreaLeft + (d + 1) * dayColW - 2.0f;

        for (const auto& ap : appointments_) {
            if (ap.EffectiveDateIso() != iso) continue;
            int apEnd = ap.startMinutes + std::max(30, ap.durationMinutes);
            if (apEnd <= viewStartMin || ap.startMinutes >= viewEndMin) continue;

            float yTop = gridRect.top + (static_cast<float>(ap.startMinutes - viewStartMin) / 60.0f) * hourH;
            float yBot = gridRect.top + (static_cast<float>(apEnd - viewStartMin) / 60.0f) * hourH;
            yTop = std::max(gridRect.top + 1.0f, std::floor(yTop));
            yBot = std::min(gridRect.bottom - 1.0f, std::max(yTop + 18.0f, std::floor(yBot)));

            D2D1_RECT_F apR = D2D1::RectF(colL, yTop, colR, yBot);
            int hitIdx = static_cast<int>(apptHits_.size());
            apptHits_.push_back({ ap, apR });

            bool hov = (hitIdx == hoveredApptIdx_);
            D2D1_COLOR_F apBg = ColorFromRgb(ap.color ? ap.color : 0xD8ECFA);
            if (hov) apBg = AdjustBrightness(apBg, -0.06f);
            retro::FillSolid(rt, apR, apBg);

            wil::com_ptr<ID2D1SolidColorBrush> apBorder, apTxt;
            rt->CreateSolidColorBrush(ColorFromRgb(0x3B5B80), apBorder.put());
            rt->CreateSolidColorBrush(ColorFromRgb(0x14181E), apTxt.put());
            if (apBorder) {
                rt->DrawRectangle(D2D1::RectF(apR.left + 0.5f, apR.top + 0.5f, apR.right - 0.5f, apR.bottom - 0.5f),
                                  apBorder.get(), 1.0f);
                // Crisp left accent bar
                rt->FillRectangle(D2D1::RectF(apR.left, apR.top, apR.left + 3.0f, apR.bottom), apBorder.get());

                // Crisp classic repeat-loop emblem in top-right corner for recurring events
                if (ap.IsRecurring() && (apR.right - apR.left) > 36.0f) {
                    float rx = apR.right - 13.0f;
                    float ry = apR.top + 4.0f;
                    // Top horizontal arrow ->
                    rt->FillRectangle(D2D1::RectF(rx, ry, rx + 8.0f, ry + 1.0f), apBorder.get());
                    rt->FillRectangle(D2D1::RectF(rx + 6.0f, ry - 1.0f, rx + 7.0f, ry + 2.0f), apBorder.get());
                    rt->FillRectangle(D2D1::RectF(rx, ry, rx + 1.0f, ry + 3.0f), apBorder.get());
                    // Bottom horizontal arrow <-
                    rt->FillRectangle(D2D1::RectF(rx + 1.0f, ry + 5.0f, rx + 9.0f, ry + 6.0f), apBorder.get());
                    rt->FillRectangle(D2D1::RectF(rx + 2.0f, ry + 4.0f, rx + 3.0f, ry + 7.0f), apBorder.get());
                    rt->FillRectangle(D2D1::RectF(rx + 8.0f, ry + 3.0f, rx + 9.0f, ry + 6.0f), apBorder.get());
                }
            }
            if (apTxt) {
                float rightPadTxt = ap.IsRecurring() ? 16.0f : 3.0f;
                D2D1_RECT_F tr = D2D1::RectF(apR.left + 6.0f, apR.top + 2.0f, apR.right - rightPadTxt, apR.bottom - 2.0f);
                rt->DrawTextW(ap.title.c_str(), static_cast<UINT32>(ap.title.size()),
                              D2DContext::Instance().FontNote(), tr, apTxt.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
    }
    rt->PopAxisAlignedClip();

    // Red current-time dot right on the vertical divider rule (iconic detail from explore.pdf p. 6-7 & Wikimedia PNG!)
    int nowMin = CurrentMinutesOfDay();
    std::wstring todayIso = TodayIsoDate();
    for (int d = 0; d < days; ++d) {
        if (OffsetIsoDate(startDateIso_, d) == todayIso && nowMin >= viewStartMin && nowMin <= viewEndMin && redDotBrush) {
            float nowY = gridRect.top + (static_cast<float>(nowMin - viewStartMin) / 60.0f) * hourH;
            float dotX = daysAreaLeft + d * dayColW;
            auto prevAA = rt->GetAntialiasMode();
            rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dotX + 0.5f, nowY), 3.0f, 3.0f), redDotBrush.get());
            rt->SetAntialiasMode(prevAA);
        }
    }

    // Sunken frame border around the cream schedule grid
    retro::DrawThinBevel(rt, gridRect, ColorFromRgb(0x404448), ColorFromRgb(0xFFFFFF));

    // 3. BOTTOM FOOTER: Crescent Moon (later hours) button + Ridged Vertical Bars [||||||] (multi-day toggle!)
    moonBtnRect_ = D2D1::RectF(contentLeft + 6.0f, gridBottom + 4.0f, contentLeft + 34.0f, boundsDip.bottom - 4.0f);
    retro::DrawMoonButton(rt, moonBtnRect_, hoverZone_ == 2, false);

    barsGripRect_ = D2D1::RectF(contentRight - 42.0f, gridBottom + 4.0f, contentRight - 2.0f, boundsDip.bottom - 4.0f);
    retro::DrawRidgedBarsGrip(rt, barsGripRect_, hoverZone_ == 3, false);

    // Subtle day-count cue beside the ridged grip bars when showing >1 day
    if (days > 1) {
        wchar_t lbl[24]{};
        swprintf_s(lbl, L"%d days", days);
        wil::com_ptr<ID2D1SolidColorBrush> lblB;
        rt->CreateSolidColorBrush(ColorFromRgb(0xE8F6F6), lblB.put());
        if (lblB) {
            D2D1_RECT_F lr = D2D1::RectF(moonBtnRect_.right + 8.0f, gridBottom + 2.0f, barsGripRect_.left - 6.0f, boundsDip.bottom - 2.0f);
            rt->DrawTextW(lbl, static_cast<UINT32>(wcslen(lbl)), D2DContext::Instance().FontSmall(), lr, lblB.get());
        }
    }
}

void CalendarView::OnMouseMove(float xDip, float yDip, WPARAM keys) {
    (void)keys;
    int hz = 0;
    if (PtInRectF(sunBtnRect_, xDip, yDip)) hz = 1;
    else if (PtInRectF(moonBtnRect_, xDip, yDip)) hz = 2;
    else if (PtInRectF(barsGripRect_, xDip, yDip)) hz = 3;
    else if (PtInRectF(prevDayBtnRect_, xDip, yDip)) hz = 4;
    else if (PtInRectF(nextDayBtnRect_, xDip, yDip)) hz = 5;
    else {
        for (int i = 0; i < static_cast<int>(dateCardRects_.size()); ++i) {
            if (PtInRectF(dateCardRects_[static_cast<size_t>(i)], xDip, yDip)) {
                hz = 100 + i;
                break;
            }
        }
    }

    int ha = -1;
    for (int i = static_cast<int>(apptHits_.size()) - 1; i >= 0; --i) {
        if (PtInRectF(apptHits_[static_cast<size_t>(i)].rect, xDip, yDip)) {
            ha = i;
            break;
        }
    }

    if (hz != hoverZone_ || ha != hoveredApptIdx_) {
        hoverZone_ = hz;
        hoveredApptIdx_ = ha;
        drawer_.Invalidate();
    }
}

void CalendarView::OnMouseLeave() {
    if (hoverZone_ != 0 || hoveredApptIdx_ != -1) {
        hoverZone_ = 0;
        hoveredApptIdx_ = -1;
        drawer_.Invalidate();
    }
}

void CalendarView::OnLButtonDown(float xDip, float yDip, WPARAM keys) {
    (void)keys;
    if (PtInRectF(sunBtnRect_, xDip, yDip)) {
        startHour_ = std::max(0, startHour_ - 2);
        drawer_.Invalidate();
        return;
    }
    if (PtInRectF(moonBtnRect_, xDip, yDip)) {
        startHour_ = std::min(24 - visibleHours_, startHour_ + 2);
        drawer_.Invalidate();
        return;
    }
    if (PtInRectF(prevDayBtnRect_, xDip, yDip)) {
        startDateIso_ = OffsetIsoDate(startDateIso_, -1);
        Reload();
        return;
    }
    if (PtInRectF(nextDayBtnRect_, xDip, yDip)) {
        startDateIso_ = OffsetIsoDate(startDateIso_, 1);
        Reload();
        return;
    }
    if (PtInRectF(barsGripRect_, xDip, yDip)) {
        // Cycle 1 -> 2 -> 3 -> 5 -> 7 -> 1 days (faithful to "Click bars to see multiple days", p. 6-7!)
        int cur = folder_.calendarDays;
        int next = (cur == 1) ? 2 : (cur == 2 ? 3 : (cur == 3 ? 5 : (cur == 5 ? 7 : 1)));
        SetDaysVisible(next);
        return;
    }
    for (size_t i = 0; i < dateCardRects_.size(); ++i) {
        if (PtInRectF(dateCardRects_[i], xDip, yDip)) {
            if (GetTickCount() - lastMonthPopupCloseTick_ < 200) {
                return; // Toggle closed cleanly instead of immediately reopening
            }
            OpenMonthPopup(dateCardRects_[i]);
            return;
        }
    }
    for (auto it = apptHits_.rbegin(); it != apptHits_.rend(); ++it) {
        if (PtInRectF(it->rect, xDip, yDip)) {
            AppointmentItem copy = it->item;
            OpenEditAppointment(copy);
            return;
        }
    }
    for (const auto& sh : slotHits_) {
        if (PtInRectF(sh.rect, xDip, yDip)) {
            OpenNewAppointmentAt(sh.dateIso, sh.startMinutes);
            return;
        }
    }
}

void CalendarView::OnLButtonUp(float xDip, float yDip, WPARAM keys) {
    (void)xDip; (void)yDip; (void)keys;
}

void CalendarView::OnLButtonDblClk(float xDip, float yDip) {
    (void)xDip; (void)yDip;
}

void CalendarView::OnRButtonUp(float xDip, float yDip, POINT screenPt) {
    // Snapshot by value before TrackPopupMenu so nested WM_PAINT cannot invalidate pointers!
    std::optional<AppointmentItem> hitAp;
    for (auto it = apptHits_.rbegin(); it != apptHits_.rend(); ++it) {
        if (PtInRectF(it->rect, xDip, yDip)) { hitAp = it->item; break; }
    }
    std::wstring slotDate = startDateIso_;
    int slotStartMin = 9 * 60;
    for (const auto& sh : slotHits_) {
        if (PtInRectF(sh.rect, xDip, yDip)) {
            slotDate = sh.dateIso;
            slotStartMin = sh.startMinutes;
            break;
        }
    }

    HMENU menu = CreatePopupMenu();
    if (hitAp) {
        AppendMenuW(menu, MF_STRING, 8001, L"Edit Appointment...");
        AppendMenuW(menu, MF_STRING, 8002, L"Delete Appointment");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(menu, MF_STRING, 8003, L"New Appointment...");
    AppendMenuW(menu, MF_STRING, 8004, L"Go to Today");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    HMENU daysSub = CreatePopupMenu();
    const int opts[] = {1, 2, 3, 5, 7};
    const wchar_t* labels[] = {L"1 Day", L"2 Days", L"3 Days", L"5 Days (Work Week)", L"7 Days (Full Week)"};
    for (int i = 0; i < 5; ++i) {
        AppendMenuW(daysSub, MF_STRING | (folder_.calendarDays == opts[i] ? MF_CHECKED : 0), 8100 + opts[i], labels[i]);
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(daysSub), L"Days Displayed");

    app_.PushModalBlock();
    SetForegroundWindow(drawer_.Hwnd());
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, drawer_.Hwnd(), nullptr);
    PostMessageW(drawer_.Hwnd(), WM_NULL, 0, 0);
    DestroyMenu(menu);
    app_.PopModalBlock();

    if (cmd == 8001 && hitAp) {
        OpenEditAppointment(*hitAp);
    } else if (cmd == 8002 && hitAp) {
        ConfirmAndDeleteAppointment(*hitAp);
    } else if (cmd == 8003) {
        OpenNewAppointmentAt(slotDate, slotStartMin);
    } else if (cmd == 8004) {
        startDateIso_ = TodayIsoDate();
        Reload();
    } else if (cmd >= 8101 && cmd <= 8107) {
        SetDaysVisible(static_cast<int>(cmd - 8100));
    }
}

void CalendarView::OnMinuteTick() {
    drawer_.Invalidate(); // Keep the red current-time indicator dot fresh every minute
}

void CalendarView::OnMouseWheel(int delta, float xDip, float yDip) {
    (void)xDip; (void)yDip;
    if (delta > 0) startHour_ = std::max(0, startHour_ - 1);
    else startHour_ = std::min(24 - visibleHours_, startHour_ + 1);
    drawer_.Invalidate();
}

void CalendarView::OnDeactivate() {
    CloseMonthPopup();
}

void CalendarView::OpenNewAppointmentAt(const std::wstring& dateIso, int startMinutes) {
    AppointmentItem ap;
    ap.folderId = folder_.id;
    ap.dateIso = dateIso;
    ap.startMinutes = startMinutes;
    ap.durationMinutes = 60;
    ap.color = 0xD8ECFA;
    bool del = false;
    if (ShowAppointmentDialog(drawer_.Hwnd(), ap, true, del)) {
        app_.DB().CreateAppointment(ap);
        Reload();
    }
}

void CalendarView::OpenEditAppointment(const AppointmentItem& ap) {
    AppointmentItem copy = ap;
    if (auto master = app_.DB().GetAppointment(ap.id)) {
        copy = *master;
    }
    bool del = false;
    if (ShowAppointmentDialog(drawer_.Hwnd(), copy, false, del)) {
        if (del) {
            ConfirmAndDeleteAppointment(ap);
        } else {
            app_.DB().UpdateAppointment(copy);
            Reload();
        }
    }
}

void CalendarView::ConfirmAndDeleteAppointment(const AppointmentItem& ap) {
    if (!ap.IsRecurring()) {
        app_.DB().DeleteAppointment(ap.id);
        Reload();
        return;
    }
    std::wstring occDate = ap.EffectiveDateIso();
    std::wstring msg =
        L"This is a recurring appointment (" + FormatRecurrenceSummary(ap) + L").\n\n"
        L"Click YES to remove ONLY this occurrence (" + occDate + L").\n"
        L"Click NO to delete the ENTIRE recurring series.\n"
        L"Click Cancel to keep it.";
    int res = MessageBoxW(drawer_.Hwnd(), msg.c_str(), L"Delete Recurring Appointment",
                          MB_ICONQUESTION | MB_YESNOCANCEL);
    if (res == IDYES) {
        app_.DB().AddAppointmentException(ap.id, occDate);
        Reload();
    } else if (res == IDNO) {
        app_.DB().DeleteAppointment(ap.id);
        Reload();
    }
}

void CalendarView::OpenMonthPopup(const D2D1_RECT_F& anchorCardDip) {
    if (monthPopupHwnd_) {
        CloseMonthPopup();
        return;
    }
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!EnsureMonthPopupClass(hInst)) return;

    int y = 0, m = 0, d = 0;
    ParseIsoDate(startDateIso_, y, m, d);
    popupYear_ = y;
    popupMonth_ = m;
    auto marked = app_.DB().LoadDatesWithAppointmentsInMonth(folder_.id, popupYear_, popupMonth_);
    popupMarkedDates_.clear();
    popupMarkedDates_.insert(marked.begin(), marked.end());

    RECT drawerWin{};
    GetWindowRect(drawer_.Hwnd(), &drawerWin);

    int popW = DipToPx(220, lastDpi_);
    int popH = DipToPx(188, lastDpi_);

    int xPx = drawerWin.right + 2;
    int yPx = drawerWin.top + DipToPx(static_cast<int>(anchorCardDip.top), lastDpi_);

    // Flip to left side of drawer if near right edge, and always clamp cleanly inside drawer's monitor bounds
    RECT monBounds{};
    HMONITOR hmon = MonitorFromWindow(drawer_.Hwnd(), MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    if (hmon && GetMonitorInfoW(hmon, &mi)) {
        monBounds = mi.rcMonitor;
    } else {
        monBounds = FindMonitorByDevice(app_.Settings().monitorDevice).bounds;
    }
    if (xPx + popW > monBounds.right - 4) {
        xPx = drawerWin.left - popW - 2;
    }
    int maxX = std::max<int>(monBounds.left + 4, monBounds.right - popW - 4);
    int maxY = std::max<int>(monBounds.top + 4, monBounds.bottom - popH - 4);
    xPx = std::clamp<int>(xPx, monBounds.left + 4, maxX);
    yPx = std::clamp<int>(yPx, monBounds.top + 4, maxY);

    monthPopupHwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kMonthPopupClass, L"Select Date",
        WS_POPUP | WS_VISIBLE,
        xPx, yPx, popW, popH,
        drawer_.Hwnd(), nullptr, hInst, this);
    if (monthPopupHwnd_) {
        monthPopupDpi_ = GetWindowDpiSafe(monthPopupHwnd_);
        SetForegroundWindow(monthPopupHwnd_);
        SetFocus(monthPopupHwnd_);
    }
}

void CalendarView::CloseMonthPopup() {
    monthRt_.reset();
    if (monthPopupHwnd_ && IsWindow(monthPopupHwnd_)) {
        lastMonthPopupCloseTick_ = GetTickCount();
        SetWindowLongPtrW(monthPopupHwnd_, GWLP_USERDATA, 0);
        DestroyWindow(monthPopupHwnd_);
    }
    monthPopupHwnd_ = nullptr;
}

LRESULT CALLBACK CalendarView::MonthPopupWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    CalendarView* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<CalendarView*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->monthPopupHwnd_ = hwnd;
    } else {
        self = reinterpret_cast<CalendarView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMonthPopupMsg(hwnd, msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CalendarView::HandleMonthPopupMsg(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        PaintMonthPopup();
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN: {
        float xDip = PxToDipF(GET_X_LPARAM(lp), monthPopupDpi_);
        float yDip = PxToDipF(GET_Y_LPARAM(lp), monthPopupDpi_);
        if (PtInRectF(popupPrevRect_, xDip, yDip)) {
            if (--popupMonth_ < 1) { popupMonth_ = 12; --popupYear_; }
            auto marked = app_.DB().LoadDatesWithAppointmentsInMonth(folder_.id, popupYear_, popupMonth_);
            popupMarkedDates_.clear();
            popupMarkedDates_.insert(marked.begin(), marked.end());
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (PtInRectF(popupNextRect_, xDip, yDip)) {
            if (++popupMonth_ > 12) { popupMonth_ = 1; ++popupYear_; }
            auto marked = app_.DB().LoadDatesWithAppointmentsInMonth(folder_.id, popupYear_, popupMonth_);
            popupMarkedDates_.clear();
            popupMarkedDates_.insert(marked.begin(), marked.end());
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (PtInRectF(popupTodayRect_, xDip, yDip)) {
            startDateIso_ = TodayIsoDate();
            Reload();
            CloseMonthPopup();
            return 0;
        }
        for (const auto& cell : popupCells_) {
            if (PtInRectF(cell.rect, xDip, yDip)) {
                startDateIso_ = cell.iso;
                Reload();
                CloseMonthPopup();
                return 0;
            }
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            CloseMonthPopup();
            return 0;
        }
        break;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) {
            CloseMonthPopup();
            return 0;
        }
        break;
    case WM_DPICHANGED: {
        monthPopupDpi_ = HIWORD(wp);
        if (monthRt_) monthRt_->SetDpi(static_cast<float>(monthPopupDpi_), static_cast<float>(monthPopupDpi_));
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_DESTROY:
        monthRt_.reset();
        monthPopupHwnd_ = nullptr;
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void CalendarView::PaintMonthPopup() {
    if (!monthPopupHwnd_) return;
    RECT rc{};
    GetClientRect(monthPopupHwnd_, &rc);
    if (!monthRt_) {
        monthRt_ = D2DContext::Instance().CreateHwndRenderTarget(
            monthPopupHwnd_,
            static_cast<UINT>(std::max<LONG>(1, rc.right - rc.left)),
            static_cast<UINT>(std::max<LONG>(1, rc.bottom - rc.top)),
            monthPopupDpi_);
    }
    if (!monthRt_) return;

    float wDip = PxToDipF(rc.right - rc.left, monthPopupDpi_);
    float hDip = PxToDipF(rc.bottom - rc.top, monthPopupDpi_);
    const auto& theme = GetThemePalette(app_.Settings().theme);

    popupCells_.clear();

    monthRt_->BeginDraw();
    monthRt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    monthRt_->Clear(ColorFromRgb(0xFFFFFF));

    // Classic raised Win95 popup border (faithful to explore.pdf p. 6-7!)
    retro::DrawBevel(monthRt_.get(), D2D1::RectF(0, 0, wDip, hDip),
        ColorFromRgb(0xFFFFFF), ColorFromRgb(0x202020),
        ColorFromRgb(0xDFDFDF), ColorFromRgb(0x808080), false);

    // Month header strip
    D2D1_RECT_F hdr = D2D1::RectF(2.0f, 2.0f, wDip - 2.0f, 24.0f);
    retro::FillSolid(monthRt_.get(), hdr, ColorFromRgb(theme.winFace));
    retro::DrawThinBevel(monthRt_.get(), hdr, ColorFromRgb(0xFFFFFF), ColorFromRgb(0x808080));

    popupPrevRect_ = D2D1::RectF(4.0f, 4.0f, 22.0f, 22.0f);
    popupNextRect_ = D2D1::RectF(wDip - 22.0f, 4.0f, wDip - 4.0f, 22.0f);
    retro::DrawClassicButton(monthRt_.get(), popupPrevRect_, theme, false, false);
    retro::DrawClassicButton(monthRt_.get(), popupNextRect_, theme, false, false);

    wil::com_ptr<ID2D1SolidColorBrush> inkB, mutedB, whiteB, tealB, todayBorder;
    monthRt_->CreateSolidColorBrush(ColorFromRgb(0x161616), inkB.put());
    monthRt_->CreateSolidColorBrush(ColorFromRgb(0xA4A4A4), mutedB.put());
    monthRt_->CreateSolidColorBrush(ColorFromRgb(0xFFFFFF), whiteB.put());
    monthRt_->CreateSolidColorBrush(ColorFromRgb(0x006666), tealB.put());
    monthRt_->CreateSolidColorBrush(ColorFromRgb(0xC82020), todayBorder.put());

    if (inkB) {
        monthRt_->DrawTextW(L"<", 1, D2DContext::Instance().FontSmallBold(), popupPrevRect_, inkB.get());
        monthRt_->DrawTextW(L">", 1, D2DContext::Instance().FontSmallBold(), popupNextRect_, inkB.get());
        std::wstring title = FullMonthName(popupMonth_) + L" " + std::to_wstring(popupYear_);
        monthRt_->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()),
                            D2DContext::Instance().FontSmallBold(),
                            D2D1::RectF(24.0f, 2.0f, wDip - 24.0f, 24.0f), inkB.get());
    }

    // Weekday headers (Sun Mon Tue Wed Thu Fri Sat)
    float gridL = 6.0f;
    float colW = (wDip - 12.0f) / 7.0f;
    static const wchar_t* kDow[7] = { L"Sun", L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat" };
    for (int c = 0; c < 7; ++c) {
        D2D1_RECT_F wr = D2D1::RectF(gridL + c * colW, 26.0f, gridL + (c + 1) * colW, 42.0f);
        if (inkB) monthRt_->DrawTextW(kDow[c], 3, D2DContext::Instance().FontSmallBold(), wr, inkB.get());
    }
    retro::FillSolid(monthRt_.get(), D2D1::RectF(gridL, 42.0f, wDip - 6.0f, 43.0f), ColorFromRgb(0xA0A0A0));

    // 6-row calendar grid
    int firstDow = DayOfWeekForDate(popupYear_, popupMonth_, 1);
    int dim = DaysInMonth(popupYear_, popupMonth_);
    int prevM = (popupMonth_ == 1) ? 12 : (popupMonth_ - 1);
    int prevY = (popupMonth_ == 1) ? (popupYear_ - 1) : popupYear_;
    int prevDim = DaysInMonth(prevY, prevM);
    int nextM = (popupMonth_ == 12) ? 1 : (popupMonth_ + 1);
    int nextY = (popupMonth_ == 12) ? (popupYear_ + 1) : popupYear_;

    std::wstring todayIso = TodayIsoDate();
    float rowH = 19.0f;
    for (int idx = 0; idx < 42; ++idx) {
        int r = idx / 7;
        int c = idx % 7;
        D2D1_RECT_F cellR = D2D1::RectF(gridL + c * colW, 45.0f + r * rowH,
                                        gridL + (c + 1) * colW, 45.0f + (r + 1) * rowH);
        int cy = popupYear_, cm = popupMonth_, cd = 1;
        bool inMonth = true;
        if (idx < firstDow) {
            inMonth = false;
            cy = prevY; cm = prevM; cd = prevDim - (firstDow - 1 - idx);
        } else if (idx >= firstDow + dim) {
            inMonth = false;
            cy = nextY; cm = nextM; cd = (idx - (firstDow + dim)) + 1;
        } else {
            cd = idx - firstDow + 1;
        }
        std::wstring iso = FormatIsoDate(cy, cm, cd);
        popupCells_.push_back({ iso, cellR });

        bool isSel = (iso == startDateIso_);
        bool isToday = (iso == todayIso);
        bool hasAppt = popupMarkedDates_.count(iso) > 0;

        if (isSel) {
            retro::FillSolid(monthRt_.get(), D2D1::RectF(cellR.left + 1.0f, cellR.top + 1.0f, cellR.right - 1.0f, cellR.bottom - 1.0f),
                             ColorFromRgb(0x006666));
        }
        if (isToday && todayBorder) {
            monthRt_->DrawRectangle(D2D1::RectF(cellR.left + 1.5f, cellR.top + 1.5f, cellR.right - 1.5f, cellR.bottom - 1.5f),
                                    todayBorder.get(), 1.0f);
        }
        std::wstring ds = std::to_wstring(cd);
        ID2D1SolidColorBrush* br = isSel ? whiteB.get() : (inMonth ? (hasAppt ? tealB.get() : inkB.get()) : mutedB.get());
        if (br) {
            monthRt_->DrawTextW(ds.c_str(), static_cast<UINT32>(ds.size()),
                                (isSel || hasAppt) ? D2DContext::Instance().FontSmallBold() : D2DContext::Instance().FontSmallCenter(),
                                cellR, br);
        }
    }

    // Bottom "Today" classic button
    popupTodayRect_ = D2D1::RectF(wDip * 0.5f - 36.0f, hDip - 24.0f, wDip * 0.5f + 36.0f, hDip - 5.0f);
    retro::DrawClassicButton(monthRt_.get(), popupTodayRect_, theme, false, false);
    if (inkB) {
        monthRt_->DrawTextW(L"Today", 5, D2DContext::Instance().FontSmallBold(), popupTodayRect_, inkB.get());
    }

    if (monthRt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        monthRt_.reset();
    }
}

} // namespace sc
