#include "ui/Dialogs.h"
#include "ui/Theme.h"
#include "core/WinUtil.h"
#include <commctrl.h>
#include <shobjidl.h>
#include <wil/com.h>
#include <algorithm>
#include <cstdio>
#include <functional>

namespace sc {

namespace {

constexpr const wchar_t* kModalDialogClass = L"SmartCenterModalDialogClass";

struct ModalHost {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    HFONT font = nullptr;
    HFONT fontBold = nullptr;
    UINT dpi = 96;
    bool done = false;
    bool accepted = false;
    std::function<bool(UINT cmdId)> onCommand;

    int S(int dip) const { return DipToPx(dip, dpi); }

    HWND AddLabel(int x, int y, int w, int h, const wchar_t* text, bool bold = false) {
        HWND c = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT,
                                 S(x), S(y), S(w), S(h), hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(bold ? fontBold : font), TRUE);
        return c;
    }

    HWND AddEdit(int id, int x, int y, int w, int h, const std::wstring& text, bool multi = false) {
        DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL;
        if (multi) style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN;
        HWND c = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text.c_str(), style,
                                 S(x), S(y), S(w), S(h), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                 GetModuleHandleW(nullptr), nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return c;
    }

    HWND AddCombo(int id, int x, int y, int w, int dropH) {
        HWND c = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                                 S(x), S(y), S(w), S(dropH), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                 GetModuleHandleW(nullptr), nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return c;
    }

    HWND AddCheck(int id, int x, int y, int w, int h, const wchar_t* text, bool checked) {
        HWND c = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                 S(x), S(y), S(w), S(h), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                 GetModuleHandleW(nullptr), nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        SendMessageW(c, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
        return c;
    }

    HWND AddButton(int id, int x, int y, int w, int h, const wchar_t* text, bool def = false) {
        DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | (def ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
        HWND c = CreateWindowExW(0, L"BUTTON", text, style,
                                 S(x), S(y), S(w), S(h), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                 GetModuleHandleW(nullptr), nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return c;
    }

    HWND AddListBox(int id, int x, int y, int w, int h) {
        HWND c = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                                 S(x), S(y), S(w), S(h), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                 GetModuleHandleW(nullptr), nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return c;
    }

    static std::wstring GetText(HWND ctrl) {
        int len = GetWindowTextLengthW(ctrl);
        if (len <= 0) return {};
        std::wstring out(static_cast<size_t>(len + 1), L'\0');
        GetWindowTextW(ctrl, out.data(), len + 1);
        out.resize(static_cast<size_t>(len));
        return out;
    }

    static bool IsChecked(HWND ctrl) {
        return SendMessageW(ctrl, BM_GETCHECK, 0, 0) == BST_CHECKED;
    }

    static int ComboSel(HWND ctrl) {
        return static_cast<int>(SendMessageW(ctrl, CB_GETCURSEL, 0, 0));
    }
};

LRESULT CALLBACK ModalHostWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ModalHost* host = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        host = reinterpret_cast<ModalHost*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(host));
        host->hwnd = hwnd;
    } else {
        host = reinterpret_cast<ModalHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!host) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
    case WM_COMMAND: {
        UINT id = LOWORD(wp);
        if (host->onCommand && host->onCommand(id)) {
            return 0;
        }
        if (id == IDOK) {
            host->accepted = true;
            host->done = true;
            return 0;
        }
        if (id == IDCANCEL) {
            host->accepted = false;
            host->done = true;
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        host->accepted = false;
        host->done = true;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool EnsureModalClassRegistered() {
    static bool reg = false;
    if (reg) return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ModalHostWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kModalDialogClass;
    reg = (RegisterClassExW(&wc) != 0);
    return reg;
}

bool RunModalDialog(HWND owner, const wchar_t* title, int clientWDip, int clientHDip,
                    const std::function<void(ModalHost&)>& buildUi) {
    if (!EnsureModalClassRegistered()) return false;

    ModalHost host;
    host.owner = owner;
    host.dpi = GetWindowDpiSafe(owner);
    host.font = CreateFontW(-DipToPx(12, host.dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_SWISS, L"Tahoma");
    host.fontBold = CreateFontW(-DipToPx(12, host.dpi), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                DEFAULT_PITCH | FF_SWISS, L"Tahoma");

    RECT adj{ 0, 0, DipToPx(clientWDip, host.dpi), DipToPx(clientHDip, host.dpi) };
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_TOPMOST;
    AdjustWindowRectExForDpi(&adj, style, FALSE, exStyle, host.dpi);
    int winW = adj.right - adj.left;
    int winH = adj.bottom - adj.top;

    // Center cleanly on the monitor hosting the owner window (respecting multi-monitor DPI!)
    RECT workArea{};
    HMONITOR hmon = owner ? MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST) : nullptr;
    MONITORINFO mi{ sizeof(mi) };
    if (hmon && GetMonitorInfoW(hmon, &mi)) {
        workArea = mi.rcWork;
    } else {
        workArea = FindMonitorByDevice(L"").workArea;
    }
    int x = workArea.left + ((workArea.right - workArea.left) - winW) / 2;
    int y = workArea.top + ((workArea.bottom - workArea.top) - winH) / 2;

    HWND dlg = CreateWindowExW(exStyle, kModalDialogClass, title, style,
                               x, y, winW, winH, owner, nullptr, GetModuleHandleW(nullptr), &host);
    if (!dlg) {
        DeleteObject(host.font);
        DeleteObject(host.fontBold);
        return false;
    }

    buildUi(host);

    // Disable ALL enabled top-level windows of this UI thread (including CabinetWindow & Drawers)
    // so no drawer/cabinet can be closed or deleted while a modal dialog is suspended on the stack!
    std::vector<HWND> disabledWindows;
    struct EnumCtx { HWND dlg; std::vector<HWND>* list; } ectx{ dlg, &disabledWindows };
    EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM lp) -> BOOL {
        auto* ctx = reinterpret_cast<EnumCtx*>(lp);
        if (w != ctx->dlg && IsWindowVisible(w) && IsWindowEnabled(w)) {
            EnableWindow(w, FALSE);
            ctx->list->push_back(w);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ectx));

    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);

    MSG msg{};
    while (!host.done) {
        BOOL gm = GetMessageW(&msg, nullptr, 0, 0);
        if (gm == 0) {
            // Re-post WM_QUIT so the outer App::Run() loop exits cleanly!
            PostQuitMessage(static_cast<int>(msg.wParam));
            host.accepted = false;
            host.done = true;
            break;
        }
        if (gm < 0) break;
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    for (HWND w : disabledWindows) {
        if (IsWindow(w)) EnableWindow(w, TRUE);
    }
    if (owner && IsWindow(owner)) {
        SetForegroundWindow(owner);
    }
    DestroyWindow(dlg);
    DeleteObject(host.font);
    DeleteObject(host.fontBold);
    return host.accepted;
}

std::wstring BrowseForPath(HWND owner, bool pickFolder) {
    wil::com_ptr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dlg.put())))) {
        return {};
    }
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    opts |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
    if (pickFolder) opts |= FOS_PICKFOLDERS;
    else opts |= FOS_FILEMUSTEXIST;
    dlg->SetOptions(opts);
    if (FAILED(dlg->Show(owner))) return {};
    wil::com_ptr<IShellItem> item;
    if (FAILED(dlg->GetResult(item.put()))) return {};
    wil::unique_cotaskmem_string path;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, path.put())) || !path) return {};
    return std::wstring(path.get());
}

} // namespace

bool ShowCabinetPropertiesDialog(HWND owner, CabinetSettings& settings, bool devMode) {
    auto monitors = EnumerateMonitors();
    auto themes = GetAllThemes();

    HWND cbEdge = nullptr, cbMonitor = nullptr, cbTheme = nullptr, cbHandle = nullptr;
    HWND edLabel = nullptr, edWidth = nullptr;
    HWND chkAutoHide = nullptr, chkAnim = nullptr, chkSingle = nullptr, chkBackup = nullptr, chkStartup = nullptr;

    return RunModalDialog(owner, L"Cabinet Properties", 390, 352, [&](ModalHost& h) {
        int y = 14;
        h.AddLabel(14, y, 360, 18, L"Appearance & Docking", true); y += 22;

        h.AddLabel(14, y + 3, 125, 18, L"Anchor Position:");
        cbEdge = h.AddCombo(101, 145, y, 225, 100);
        SendMessageW(cbEdge, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Top of Screen (Classic)"));
        SendMessageW(cbEdge, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Bottom of Screen"));
        SendMessageW(cbEdge, CB_SETCURSEL, settings.dockEdge == DockEdge::Bottom ? 1 : 0, 0);
        y += 28;

        h.AddLabel(14, y + 3, 125, 18, L"Display Monitor:");
        cbMonitor = h.AddCombo(102, 145, y, 225, 120);
        SendMessageW(cbMonitor, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Primary Monitor"));
        int monSel = 0;
        for (size_t i = 0; i < monitors.size(); ++i) {
            std::wstring label = L"Monitor " + std::to_wstring(i + 1) + L" (" + monitors[i].deviceName + L")";
            if (monitors[i].isPrimary) label += L" [Primary]";
            SendMessageW(cbMonitor, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
            if (_wcsicmp(monitors[i].deviceName.c_str(), settings.monitorDevice.c_str()) == 0) {
                monSel = static_cast<int>(i) + 1;
            }
        }
        SendMessageW(cbMonitor, CB_SETCURSEL, monSel, 0);
        y += 28;

        h.AddLabel(14, y + 3, 125, 18, L"Cabinet Finish:");
        cbTheme = h.AddCombo(103, 145, y, 225, 140);
        for (const auto& t : themes) {
            SendMessageW(cbTheme, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(t.displayName.c_str()));
        }
        SendMessageW(cbTheme, CB_SETCURSEL, static_cast<int>(settings.theme), 0);
        y += 28;

        h.AddLabel(14, y + 3, 125, 18, L"Drawer Handles:");
        cbHandle = h.AddCombo(104, 145, y, 225, 110);
        SendMessageW(cbHandle, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Sculpted Bar (1997 Classic)"));
        SendMessageW(cbHandle, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Chrome Filing Pull"));
        SendMessageW(cbHandle, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Classic Flat Bevel"));
        SendMessageW(cbHandle, CB_SETCURSEL, static_cast<int>(settings.handleStyle), 0);
        y += 28;

        h.AddLabel(14, y + 3, 125, 18, L"Button Label:");
        edLabel = h.AddEdit(105, 145, y, 130, 22, settings.cabinetLabel);
        h.AddLabel(282, y + 3, 45, 18, L"Width:");
        edWidth = h.AddEdit(106, 326, y, 44, 22, std::to_wstring(settings.drawerWidthDip));
        y += 32;

        chkAutoHide = h.AddCheck(107, 14, y, 355, 20, L"Automatically hide SmartCenter when not in use", settings.autoHide); y += 22;
        chkAnim     = h.AddCheck(108, 14, y, 355, 20, L"Smoothly slide drawers open and closed", settings.animateDrawers); y += 22;
        chkSingle   = h.AddCheck(109, 14, y, 355, 20, L"Open shortcuts and files with a single click", settings.singleClickLaunch); y += 22;
        chkBackup   = h.AddCheck(110, 14, y, 355, 20, L"Keep automatic daily local data backups (last 14 days)", settings.autoBackup); y += 22;

        std::wstring startLabel = devMode
            ? L"Start automatically with Windows (disabled in dev mode)"
            : L"Start SmartCenter automatically when Windows starts";
        chkStartup = h.AddCheck(111, 14, y, 355, 20, startLabel.c_str(),
                                devMode ? false : IsStartupWithWindowsEnabled());
        if (devMode) EnableWindow(chkStartup, FALSE);
        y += 32;

        h.AddButton(IDOK, 204, y, 80, 26, L"OK", true);
        h.AddButton(IDCANCEL, 290, y, 80, 26, L"Cancel", false);

        h.onCommand = [&](UINT id) -> bool {
            if (id == IDOK) {
                settings.dockEdge = (ModalHost::ComboSel(cbEdge) == 1) ? DockEdge::Bottom : DockEdge::Top;
                int mIdx = ModalHost::ComboSel(cbMonitor);
                settings.monitorDevice = (mIdx > 0 && mIdx <= static_cast<int>(monitors.size()))
                    ? monitors[static_cast<size_t>(mIdx - 1)].deviceName : L"";
                int tIdx = std::max(0, ModalHost::ComboSel(cbTheme));
                settings.theme = static_cast<ThemeId>(tIdx);
                int hIdx = std::max(0, ModalHost::ComboSel(cbHandle));
                settings.handleStyle = static_cast<HandleStyle>(hIdx);
                std::wstring lbl = ModalHost::GetText(edLabel);
                if (!lbl.empty()) settings.cabinetLabel = lbl;
                try {
                    settings.drawerWidthDip = std::clamp(std::stoi(ModalHost::GetText(edWidth)), 120, 260);
                } catch (...) {}
                settings.autoHide = ModalHost::IsChecked(chkAutoHide);
                settings.animateDrawers = ModalHost::IsChecked(chkAnim);
                settings.singleClickLaunch = ModalHost::IsChecked(chkSingle);
                settings.autoBackup = ModalHost::IsChecked(chkBackup);
                if (!devMode) {
                    settings.startWithWindows = ModalHost::IsChecked(chkStartup);
                }
                h.accepted = true;
                h.done = true;
                return true;
            }
            return false;
        };
    });
}

bool ShowDrawerDialog(HWND owner, DrawerModel& drawer, bool isNew) {
    const auto& icons = GetAvailableIcons();
    const auto& colors = GetFolderTabColors();
    HWND edName = nullptr, cbIcon = nullptr, cbColor = nullptr;

    return RunModalDialog(owner, isNew ? L"New Drawer" : L"Drawer Properties", 340, 178, [&](ModalHost& h) {
        int y = 16;
        h.AddLabel(14, y + 3, 95, 18, L"Drawer Name:");
        edName = h.AddEdit(201, 114, y, 210, 22, drawer.name);
        y += 30;

        h.AddLabel(14, y + 3, 95, 18, L"Drawer Icon:");
        cbIcon = h.AddCombo(202, 114, y, 210, 150);
        int iconSel = 0;
        for (size_t i = 0; i < icons.size(); ++i) {
            SendMessageW(cbIcon, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(icons[i].c_str()));
            if (icons[i] == drawer.iconId) iconSel = static_cast<int>(i);
        }
        SendMessageW(cbIcon, CB_SETCURSEL, iconSel, 0);
        y += 30;

        h.AddLabel(14, y + 3, 95, 18, L"Drawer Color:");
        cbColor = h.AddCombo(203, 114, y, 210, 180);
        SendMessageW(cbColor, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"(Use Cabinet Theme Default)"));
        int colSel = 0;
        for (size_t i = 0; i < colors.size(); ++i) {
            SendMessageW(cbColor, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(colors[i].name.c_str()));
            if (drawer.colorOverride != 0 && drawer.colorOverride == colors[i].rgb) {
                colSel = static_cast<int>(i) + 1;
            }
        }
        SendMessageW(cbColor, CB_SETCURSEL, colSel, 0);
        y += 40;

        h.AddButton(IDOK, 156, y, 80, 26, L"OK", true);
        h.AddButton(IDCANCEL, 244, y, 80, 26, L"Cancel", false);

        h.onCommand = [&](UINT id) -> bool {
            if (id == IDOK) {
                std::wstring nm = ModalHost::GetText(edName);
                if (nm.empty()) {
                    MessageBoxW(h.hwnd, L"Please enter a name for the drawer.", L"SmartCenter", MB_ICONINFORMATION);
                    return true;
                }
                drawer.name = nm;
                int ii = std::max(0, ModalHost::ComboSel(cbIcon));
                drawer.iconId = icons[static_cast<size_t>(std::min<int>(ii, static_cast<int>(icons.size()) - 1))];
                int ci = ModalHost::ComboSel(cbColor);
                drawer.colorOverride = (ci > 0 && ci <= static_cast<int>(colors.size())) ? colors[static_cast<size_t>(ci - 1)].rgb : 0;
                h.accepted = true;
                h.done = true;
                return true;
            }
            return false;
        };
    });
}

bool ShowFolderDialog(HWND owner, FolderModel& folder, bool isNew, bool forceFileFolder) {
    const auto& colors = GetFolderTabColors();
    const auto& icons = GetAvailableIcons();
    if (forceFileFolder) {
        folder.type = FolderType::FileFolder;
        if (folder.iconId.empty()) folder.iconId = L"folder";
    }

    HWND edName = nullptr, cbType = nullptr, cbColor = nullptr, cbView = nullptr, edDir = nullptr, edFilter = nullptr, btnBrowse = nullptr;

    return RunModalDialog(owner, isNew ? (forceFileFolder ? L"Add File Folder" : L"New Folder") : L"Folder Properties",
                          400, 268, [&](ModalHost& h) {
        int y = 14;
        h.AddLabel(14, y + 3, 100, 18, L"Folder Name:");
        edName = h.AddEdit(301, 118, y, 266, 22, folder.name);
        y += 28;

        h.AddLabel(14, y + 3, 100, 18, L"Folder Type:");
        cbType = h.AddCombo(302, 118, y, 266, 140);
        SendMessageW(cbType, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Shortcuts (Drag & Drop Programs/Files)"));
        SendMessageW(cbType, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"File Folder (Auto-Populate Directory)"));
        SendMessageW(cbType, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Reminders (Checklist & Floating Notes)"));
        SendMessageW(cbType, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Calendar (Appointments & Day Planner)"));
        SendMessageW(cbType, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Addresses (A-Z Rolodex Contact Book)"));
        SendMessageW(cbType, CB_SETCURSEL, static_cast<int>(folder.type), 0);
        if (!isNew || forceFileFolder) EnableWindow(cbType, FALSE);
        y += 28;

        h.AddLabel(14, y + 3, 100, 18, L"Tab Color:");
        cbColor = h.AddCombo(303, 118, y, 266, 180);
        int colSel = 0;
        for (size_t i = 0; i < colors.size(); ++i) {
            SendMessageW(cbColor, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(colors[i].name.c_str()));
            if (colors[i].rgb == folder.tabColor) colSel = static_cast<int>(i);
        }
        SendMessageW(cbColor, CB_SETCURSEL, colSel, 0);
        y += 28;

        h.AddLabel(14, y + 3, 100, 18, L"Display Style:");
        cbView = h.AddCombo(304, 118, y, 266, 100);
        SendMessageW(cbView, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Small Icons / List"));
        SendMessageW(cbView, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Large Icons"));
        SendMessageW(cbView, CB_SETCURSEL, folder.viewMode == IconViewMode::LargeIcons ? 1 : 0, 0);
        y += 30;

        h.AddLabel(14, y + 3, 100, 18, L"Directory Path:");
        edDir = h.AddEdit(305, 118, y, 198, 22, folder.directoryPath);
        btnBrowse = h.AddButton(306, 320, y - 1, 64, 24, L"Browse...", false);
        y += 28;

        h.AddLabel(14, y + 3, 100, 18, L"File Filter:");
        edFilter = h.AddEdit(307, 118, y, 120, 22, folder.fileFilter.empty() ? L"*" : folder.fileFilter);
        h.AddLabel(244, y + 3, 140, 18, L"(e.g. * or *.docx;*.pdf)");
        y += 38;

        h.AddButton(IDOK, 216, y, 80, 26, L"OK", true);
        h.AddButton(IDCANCEL, 304, y, 80, 26, L"Cancel", false);

        auto syncDirControls = [&]() {
            bool isDir = (ModalHost::ComboSel(cbType) == static_cast<int>(FolderType::FileFolder));
            EnableWindow(edDir, isDir);
            EnableWindow(btnBrowse, isDir);
            EnableWindow(edFilter, isDir);
        };
        syncDirControls();

        h.onCommand = [&](UINT id) -> bool {
            if (id == 302) {
                syncDirControls();
                return false;
            }
            if (id == 306) {
                std::wstring chosen = BrowseForPath(h.hwnd, true);
                if (!chosen.empty()) {
                    SetWindowTextW(edDir, chosen.c_str());
                    if (ModalHost::GetText(edName).empty()) {
                        size_t slash = chosen.find_last_of(L"\\/");
                        std::wstring leaf = (slash != std::wstring::npos) ? chosen.substr(slash + 1) : chosen;
                        SetWindowTextW(edName, leaf.c_str());
                    }
                }
                return true;
            }
            if (id == IDOK) {
                std::wstring nm = ModalHost::GetText(edName);
                if (nm.empty()) {
                    MessageBoxW(h.hwnd, L"Please enter a name for the folder.", L"SmartCenter", MB_ICONINFORMATION);
                    return true;
                }
                folder.name = nm;
                folder.type = static_cast<FolderType>(std::max(0, ModalHost::ComboSel(cbType)));
                int ci = std::clamp(ModalHost::ComboSel(cbColor), 0, static_cast<int>(colors.size()) - 1);
                folder.tabColor = colors[static_cast<size_t>(ci)].rgb;
                folder.viewMode = (ModalHost::ComboSel(cbView) == 1) ? IconViewMode::LargeIcons : IconViewMode::List;
                folder.directoryPath = ModalHost::GetText(edDir);
                folder.fileFilter = ModalHost::GetText(edFilter);
                if (folder.fileFilter.empty()) folder.fileFilter = L"*";

                if (folder.type == FolderType::FileFolder && folder.directoryPath.empty()) {
                    MessageBoxW(h.hwnd, L"Please choose a directory path for this File Folder.", L"SmartCenter", MB_ICONINFORMATION);
                    return true;
                }
                if (isNew) {
                    switch (folder.type) {
                    case FolderType::Shortcuts:  folder.iconId = L"apps"; break;
                    case FolderType::FileFolder: folder.iconId = L"folder"; break;
                    case FolderType::Reminders:  folder.iconId = L"reminders"; break;
                    case FolderType::Calendar:   folder.iconId = L"calendar"; break;
                    case FolderType::Addresses:  folder.iconId = L"addresses"; break;
                    }
                    (void)icons;
                }
                h.accepted = true;
                h.done = true;
                return true;
            }
            return false;
        };
    });
}

bool ShowShortcutDialog(HWND owner, ShortcutItem& item, bool isNew) {
    HWND edTitle = nullptr, edTarget = nullptr, edArgs = nullptr;
    return RunModalDialog(owner, isNew ? L"Add Shortcut" : L"Shortcut Properties", 390, 178, [&](ModalHost& h) {
        int y = 16;
        h.AddLabel(14, y + 3, 85, 18, L"Title:");
        edTitle = h.AddEdit(401, 102, y, 272, 22, item.title);
        y += 30;

        h.AddLabel(14, y + 3, 85, 18, L"Target / URL:");
        edTarget = h.AddEdit(402, 102, y, 204, 22, item.targetPath);
        h.AddButton(403, 310, y - 1, 64, 24, L"Browse...", false);
        y += 30;

        h.AddLabel(14, y + 3, 85, 18, L"Arguments:");
        edArgs = h.AddEdit(404, 102, y, 272, 22, item.arguments);
        y += 38;

        h.AddButton(IDOK, 206, y, 80, 26, L"OK", true);
        h.AddButton(IDCANCEL, 294, y, 80, 26, L"Cancel", false);

        h.onCommand = [&](UINT id) -> bool {
            if (id == 403) {
                std::wstring p = BrowseForPath(h.hwnd, false);
                if (!p.empty()) {
                    ResolvedShortcut rs = ResolveDroppedPath(p);
                    SetWindowTextW(edTarget, rs.targetPath.c_str());
                    if (ModalHost::GetText(edTitle).empty()) {
                        SetWindowTextW(edTitle, rs.title.c_str());
                    }
                    if (!rs.arguments.empty()) {
                        SetWindowTextW(edArgs, rs.arguments.c_str());
                    }
                }
                return true;
            }
            if (id == IDOK) {
                std::wstring t = ModalHost::GetText(edTarget);
                std::wstring nm = ModalHost::GetText(edTitle);
                if (t.empty()) {
                    MessageBoxW(h.hwnd, L"Please enter a program path, document, folder, or web address.", L"SmartCenter", MB_ICONINFORMATION);
                    return true;
                }
                if (nm.empty()) nm = t;
                item.title = nm;
                item.targetPath = t;
                item.arguments = ModalHost::GetText(edArgs);
                h.accepted = true;
                h.done = true;
                return true;
            }
            return false;
        };
    });
}

bool ShowAppointmentDialog(HWND owner, AppointmentItem& appt, bool isNew, bool& outDelete) {
    outDelete = false;
    HWND edTitle = nullptr, edDate = nullptr, cbStart = nullptr, cbDur = nullptr, edNotes = nullptr;

    static const int kDurValues[] = { 30, 60, 90, 120, 180, 240 };
    static const wchar_t* kDurLabels[] = { L"30 minutes", L"1 hour", L"1.5 hours", L"2 hours", L"3 hours", L"4 hours" };

    return RunModalDialog(owner, isNew ? L"New Appointment" : L"Edit Appointment", 370, 262, [&](ModalHost& h) {
        int y = 14;
        h.AddLabel(14, y + 3, 85, 18, L"Description:");
        edTitle = h.AddEdit(501, 104, y, 250, 22, appt.title);
        y += 28;

        h.AddLabel(14, y + 3, 85, 18, L"Date:");
        edDate = h.AddEdit(502, 104, y, 120, 22, appt.dateIso);
        h.AddLabel(230, y + 3, 125, 18, L"(YYYY-MM-DD)");
        y += 28;

        h.AddLabel(14, y + 3, 85, 18, L"Start Time:");
        cbStart = h.AddCombo(503, 104, y, 120, 180);
        int startSel = std::clamp(appt.startMinutes / 30, 0, 47);
        for (int s = 0; s < 48; ++s) {
            int mins = s * 30;
            int hr24 = mins / 60;
            int mn = mins % 60;
            int hr12 = hr24 % 12; if (hr12 == 0) hr12 = 12;
            wchar_t buf[32]{};
            swprintf_s(buf, L"%d:%02d %s", hr12, mn, hr24 < 12 ? L"AM" : L"PM");
            SendMessageW(cbStart, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(buf));
        }
        SendMessageW(cbStart, CB_SETCURSEL, startSel, 0);
        y += 28;

        h.AddLabel(14, y + 3, 85, 18, L"Duration:");
        cbDur = h.AddCombo(504, 104, y, 120, 140);
        int durSel = 1;
        for (int i = 0; i < 6; ++i) {
            SendMessageW(cbDur, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kDurLabels[i]));
            if (appt.durationMinutes == kDurValues[i]) durSel = i;
        }
        SendMessageW(cbDur, CB_SETCURSEL, durSel, 0);
        y += 28;

        h.AddLabel(14, y + 3, 85, 18, L"Notes:");
        edNotes = h.AddEdit(505, 104, y, 250, 68, appt.notes, true);
        y += 80;

        if (!isNew) {
            h.AddButton(506, 14, y, 82, 26, L"Delete", false);
        }
        h.AddButton(IDOK, 186, y, 80, 26, L"OK", true);
        h.AddButton(IDCANCEL, 274, y, 80, 26, L"Cancel", false);

        h.onCommand = [&](UINT id) -> bool {
            if (id == 506) {
                outDelete = true;
                h.accepted = true;
                h.done = true;
                return true;
            }
            if (id == IDOK) {
                std::wstring nm = ModalHost::GetText(edTitle);
                if (nm.empty()) {
                    MessageBoxW(h.hwnd, L"Please enter a description for the appointment.", L"SmartCenter", MB_ICONINFORMATION);
                    return true;
                }
                int yy = 0, mm = 0, dd = 0;
                std::wstring ds = ModalHost::GetText(edDate);
                if (!ParseIsoDate(ds, yy, mm, dd)) {
                    MessageBoxW(h.hwnd, L"Please enter a valid date in YYYY-MM-DD format.", L"SmartCenter", MB_ICONINFORMATION);
                    return true;
                }
                appt.title = nm;
                appt.dateIso = FormatIsoDate(yy, mm, dd);
                appt.startMinutes = std::clamp(ModalHost::ComboSel(cbStart), 0, 47) * 30;
                int di = std::clamp(ModalHost::ComboSel(cbDur), 0, 5);
                appt.durationMinutes = kDurValues[di];
                appt.notes = ModalHost::GetText(edNotes);
                h.accepted = true;
                h.done = true;
                return true;
            }
            return false;
        };
    });
}

bool ShowContactDialog(HWND owner, ContactItem& contact, bool isNew, bool& outDelete) {
    outDelete = false;
    HWND edFirst = nullptr, edLast = nullptr, edComp = nullptr, edMob = nullptr;
    HWND edBusAddr = nullptr, edBusPh = nullptr, edBusEm = nullptr;
    HWND edHomeAddr = nullptr, edHomePh = nullptr, edHomeEm = nullptr;

    return RunModalDialog(owner, isNew ? L"New Contact" : L"Edit Contact", 410, 404, [&](ModalHost& h) {
        int y = 12;
        h.AddLabel(14, y + 3, 86, 18, L"First Name:");
        edFirst = h.AddEdit(601, 102, y, 120, 22, contact.firstName);
        h.AddLabel(228, y + 3, 62, 18, L"Last Name:");
        edLast = h.AddEdit(602, 294, y, 102, 22, contact.lastName);
        y += 28;

        h.AddLabel(14, y + 3, 86, 18, L"Company:");
        edComp = h.AddEdit(603, 102, y, 150, 22, contact.company);
        h.AddLabel(258, y + 3, 44, 18, L"Mobile:");
        edMob = h.AddEdit(604, 304, y, 92, 22, contact.mobilePhone);
        y += 30;

        h.AddLabel(14, y, 380, 18, L"Business Details", true); y += 20;
        h.AddLabel(14, y + 3, 86, 18, L"Address:");
        edBusAddr = h.AddEdit(605, 102, y, 294, 44, contact.busAddress, true); y += 50;
        h.AddLabel(14, y + 3, 86, 18, L"Phone:");
        edBusPh = h.AddEdit(606, 102, y, 120, 22, contact.busPhone);
        h.AddLabel(228, y + 3, 42, 18, L"E-mail:");
        edBusEm = h.AddEdit(607, 272, y, 124, 22, contact.busEmail);
        y += 32;

        h.AddLabel(14, y, 380, 18, L"Home Details", true); y += 20;
        h.AddLabel(14, y + 3, 86, 18, L"Address:");
        edHomeAddr = h.AddEdit(608, 102, y, 294, 44, contact.homeAddress, true); y += 50;
        h.AddLabel(14, y + 3, 86, 18, L"Phone:");
        edHomePh = h.AddEdit(609, 102, y, 120, 22, contact.homePhone);
        h.AddLabel(228, y + 3, 42, 18, L"E-mail:");
        edHomeEm = h.AddEdit(610, 272, y, 124, 22, contact.homeEmail);
        y += 38;

        if (!isNew) {
            h.AddButton(611, 14, y, 82, 26, L"Delete", false);
        }
        h.AddButton(IDOK, 226, y, 80, 26, L"OK", true);
        h.AddButton(IDCANCEL, 314, y, 80, 26, L"Cancel", false);

        h.onCommand = [&](UINT id) -> bool {
            if (id == 611) {
                outDelete = true;
                h.accepted = true;
                h.done = true;
                return true;
            }
            if (id == IDOK) {
                std::wstring fn = ModalHost::GetText(edFirst);
                std::wstring ln = ModalHost::GetText(edLast);
                std::wstring co = ModalHost::GetText(edComp);
                if (fn.empty() && ln.empty() && co.empty()) {
                    MessageBoxW(h.hwnd, L"Please enter a name or company.", L"SmartCenter", MB_ICONINFORMATION);
                    return true;
                }
                contact.firstName = fn;
                contact.lastName = ln;
                contact.company = co;
                contact.mobilePhone = ModalHost::GetText(edMob);
                contact.busAddress = ModalHost::GetText(edBusAddr);
                contact.busPhone = ModalHost::GetText(edBusPh);
                contact.busEmail = ModalHost::GetText(edBusEm);
                contact.homeAddress = ModalHost::GetText(edHomeAddr);
                contact.homePhone = ModalHost::GetText(edHomePh);
                contact.homeEmail = ModalHost::GetText(edHomeEm);
                h.accepted = true;
                h.done = true;
                return true;
            }
            return false;
        };
    });
}

bool ShowRestoreBackupDialog(HWND owner, const std::vector<BackupEntry>& backups, std::wstring& outSelectedPath) {
    if (backups.empty()) {
        MessageBoxW(owner, L"No local backups were found yet.", L"Restore from Backup", MB_ICONINFORMATION);
        return false;
    }
    HWND lb = nullptr;
    return RunModalDialog(owner, L"Restore from Local Backup", 390, 250, [&](ModalHost& h) {
        h.AddLabel(14, 12, 362, 34, L"Choose a backup snapshot below to restore your drawers, shortcuts, reminders, calendar, and addresses.\n(A safety backup of your current data will be taken automatically.)");
        lb = h.AddListBox(701, 14, 52, 362, 148);
        for (const auto& b : backups) {
            std::wstring row = b.timestampText + L"  (" + std::to_wstring((b.sizeBytes + 1023) / 1024) + L" KB)";
            SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        SendMessageW(lb, LB_SETCURSEL, 0, 0);

        h.AddButton(IDOK, 204, 210, 82, 26, L"Restore", true);
        h.AddButton(IDCANCEL, 294, 210, 82, 26, L"Cancel", false);

        h.onCommand = [&](UINT id) -> bool {
            if (id == IDOK) {
                int sel = static_cast<int>(SendMessageW(lb, LB_GETCURSEL, 0, 0));
                if (sel >= 0 && sel < static_cast<int>(backups.size())) {
                    outSelectedPath = backups[static_cast<size_t>(sel)].fullPath;
                    h.accepted = true;
                    h.done = true;
                    return true;
                }
            }
            return false;
        };
    });
}

void ShowAboutDialog(HWND owner, const std::wstring& dataDir) {
    std::wstring msg =
        L"SmartCenter 1.0\n"
        L"Classic Filing Cabinet Desktop Organizer for Windows 11\n\n"
        L"An independent tribute inspired by Lotus SmartCenter (1997).\n"
        L"Small, quiet, offline, and entirely yours.\n\n"
        L"Data location:\n" + dataDir;
    MessageBoxW(owner, msg.c_str(), L"About SmartCenter", MB_ICONINFORMATION | MB_OK);
}

} // namespace sc
