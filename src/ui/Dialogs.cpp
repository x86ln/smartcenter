#include "ui/Dialogs.h"
#include "ui/Theme.h"
#include "core/WinUtil.h"
#include <commctrl.h>
#include <shobjidl.h>
#include <wil/com.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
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
    UINT lastNotify = 0;
    std::function<bool(UINT cmdId)> onCommand;

    int S(int dip) const { return DipToPx(dip, dpi); }

    HWND AddLabel(int x, int y, int w, int h, const wchar_t* text, bool bold = false, DWORD extraStyle = 0) {
        HWND c = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | extraStyle,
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
        host->lastNotify = HIWORD(wp);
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

bool ShowCabinetPropertiesDialog(HWND owner, CabinetSettings& settings, bool devMode, const std::wstring& effectiveBackupDir) {
    auto monitors = EnumerateMonitors();
    auto themes = GetAllThemes();

    HWND cbEdge = nullptr, cbMonitor = nullptr, cbTheme = nullptr, cbHandle = nullptr;
    HWND edLabel = nullptr, edWidth = nullptr, edBackupDir = nullptr;
    HWND chkFullHeight = nullptr, chkAutoHide = nullptr, chkAnim = nullptr, chkSingle = nullptr, chkBackup = nullptr, chkStartup = nullptr;

    return RunModalDialog(owner, L"Cabinet Properties", 422, 444, [&](ModalHost& h) {
        int y = 14;
        h.AddLabel(14, y, 392, 18, L"Appearance & Docking", true); y += 22;

        h.AddLabel(14, y + 3, 128, 18, L"Anchor Position:");
        cbEdge = h.AddCombo(101, 148, y, 258, 100);
        SendMessageW(cbEdge, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Top of Screen (Classic)"));
        SendMessageW(cbEdge, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Bottom of Screen"));
        SendMessageW(cbEdge, CB_SETCURSEL, settings.dockEdge == DockEdge::Bottom ? 1 : 0, 0);
        y += 28;

        h.AddLabel(14, y + 3, 128, 18, L"Display Monitor:");
        cbMonitor = h.AddCombo(102, 148, y, 258, 140);
        SendMessageW(cbMonitor, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Primary Monitor"));
        SendMessageW(cbMonitor, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"All Monitors (Span Across Screens)"));
        int monSel = (settings.monitorDevice == kMonitorSpanAll) ? 1 : 0;
        for (size_t i = 0; i < monitors.size(); ++i) {
            std::wstring label = L"Monitor " + std::to_wstring(i + 1) + L" (" + monitors[i].deviceName + L")";
            if (monitors[i].isPrimary) label += L" [Primary]";
            SendMessageW(cbMonitor, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
            if (monSel == 0 && _wcsicmp(monitors[i].deviceName.c_str(), settings.monitorDevice.c_str()) == 0) {
                monSel = static_cast<int>(i) + 2;
            }
        }
        SendMessageW(cbMonitor, CB_SETCURSEL, monSel, 0);
        y += 28;

        h.AddLabel(14, y + 3, 128, 18, L"Cabinet Finish:");
        cbTheme = h.AddCombo(103, 148, y, 258, 140);
        for (const auto& t : themes) {
            SendMessageW(cbTheme, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(t.displayName.c_str()));
        }
        SendMessageW(cbTheme, CB_SETCURSEL, static_cast<int>(settings.theme), 0);
        y += 28;

        h.AddLabel(14, y + 3, 128, 18, L"Drawer Handles:");
        cbHandle = h.AddCombo(104, 148, y, 258, 110);
        SendMessageW(cbHandle, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Sculpted Bar (1997 Classic)"));
        SendMessageW(cbHandle, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Chrome Filing Pull"));
        SendMessageW(cbHandle, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Classic Flat Bevel"));
        SendMessageW(cbHandle, CB_SETCURSEL, static_cast<int>(settings.handleStyle), 0);
        y += 28;

        h.AddLabel(14, y + 3, 128, 18, L"Button Label:");
        edLabel = h.AddEdit(105, 148, y, 154, 22, settings.cabinetLabel);
        h.AddLabel(308, y + 3, 44, 18, L"Width:");
        edWidth = h.AddEdit(106, 354, y, 52, 22, std::to_wstring(settings.drawerWidthDip));
        y += 32;

        chkFullHeight = h.AddCheck(112, 14, y, 392, 20, L"Open drawers full height (to screen edge) by default", settings.defaultFullHeight); y += 22;
        chkAutoHide   = h.AddCheck(107, 14, y, 392, 20, L"Automatically hide SmartCenter when not in use", settings.autoHide); y += 22;
        chkAnim       = h.AddCheck(108, 14, y, 392, 20, L"Smoothly slide drawers open and closed", settings.animateDrawers); y += 22;
        chkSingle     = h.AddCheck(109, 14, y, 392, 20, L"Open shortcuts and files with a single click", settings.singleClickLaunch); y += 22;
        chkBackup     = h.AddCheck(110, 14, y, 392, 20, L"Keep automatic daily local data backups (last 14 days)", settings.autoBackup); y += 22;

        std::wstring startLabel = devMode
            ? L"Start automatically with Windows (disabled in dev mode)"
            : L"Start SmartCenter automatically when Windows starts";
        chkStartup = h.AddCheck(111, 14, y, 392, 20, startLabel.c_str(),
                                devMode ? false : IsStartupWithWindowsEnabled());
        if (devMode) EnableWindow(chkStartup, FALSE);
        y += 28;

        h.AddLabel(14, y, 392, 18, L"Local Backups Folder (leave blank for default):", true); y += 20;
        edBackupDir = h.AddEdit(113, 14, y, 250, 22, settings.customBackupDir);
        h.AddButton(114, 268, y - 1, 68, 24, L"Browse...", false);
        h.AddButton(115, 340, y - 1, 66, 24, L"Open", false);
        y += 26;

        std::wstring effHint = L"Current: " + effectiveBackupDir;
        h.AddLabel(14, y, 392, 18, effHint.c_str(), false, SS_PATHELLIPSIS);
        y += 26;

        h.AddButton(IDOK, 238, y, 80, 26, L"OK", true);
        h.AddButton(IDCANCEL, 326, y, 80, 26, L"Cancel", false);

        h.onCommand = [&](UINT id) -> bool {
            if (id == 114) {
                std::wstring chosen = BrowseForPath(h.hwnd, true);
                if (!chosen.empty()) {
                    SetWindowTextW(edBackupDir, chosen.c_str());
                }
                return true;
            }
            if (id == 115) {
                std::wstring target = ModalHost::GetText(edBackupDir);
                while (!target.empty() && iswspace(target.front())) target.erase(target.begin());
                while (!target.empty() && iswspace(target.back())) target.pop_back();
                if (target.empty()) target = effectiveBackupDir;
                if (!target.empty()) {
                    std::error_code ec;
                    std::filesystem::create_directories(target, ec);
                    LaunchTarget(h.hwnd, target);
                }
                return true;
            }
            if (id == IDOK) {
                settings.dockEdge = (ModalHost::ComboSel(cbEdge) == 1) ? DockEdge::Bottom : DockEdge::Top;
                int mIdx = ModalHost::ComboSel(cbMonitor);
                if (mIdx == 1) {
                    settings.monitorDevice = kMonitorSpanAll;
                } else if (mIdx >= 2 && (mIdx - 2) < static_cast<int>(monitors.size())) {
                    settings.monitorDevice = monitors[static_cast<size_t>(mIdx - 2)].deviceName;
                } else {
                    settings.monitorDevice = L"";
                }
                int tIdx = std::max(0, ModalHost::ComboSel(cbTheme));
                settings.theme = static_cast<ThemeId>(tIdx);
                int hIdx = std::max(0, ModalHost::ComboSel(cbHandle));
                settings.handleStyle = static_cast<HandleStyle>(hIdx);
                std::wstring lbl = ModalHost::GetText(edLabel);
                if (!lbl.empty()) settings.cabinetLabel = lbl;
                try {
                    settings.drawerWidthDip = std::clamp(std::stoi(ModalHost::GetText(edWidth)), 120, 260);
                } catch (...) {}
                settings.defaultFullHeight = ModalHost::IsChecked(chkFullHeight);
                settings.autoHide = ModalHost::IsChecked(chkAutoHide);
                settings.animateDrawers = ModalHost::IsChecked(chkAnim);
                settings.singleClickLaunch = ModalHost::IsChecked(chkSingle);
                settings.autoBackup = ModalHost::IsChecked(chkBackup);
                std::wstring bdir = ModalHost::GetText(edBackupDir);
                while (!bdir.empty() && iswspace(bdir.front())) bdir.erase(bdir.begin());
                while (!bdir.empty() && iswspace(bdir.back())) bdir.pop_back();
                settings.customBackupDir = bdir;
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

bool ShowDrawerDialog(HWND owner, DrawerModel& drawer, bool isNew, StarterFolderChoice* starterChoice) {
    const auto& icons = GetAvailableIcons();
    const auto& colors = GetFolderTabColors();
    const bool showStarter = (isNew && starterChoice != nullptr);
    HWND edName = nullptr, cbStarter = nullptr, edStarterDir = nullptr, btnStarterBrowse = nullptr;
    HWND cbIcon = nullptr, cbColor = nullptr, chkFullHeight = nullptr;

    auto findIconIndex = [&](const std::wstring& id) -> int {
        for (size_t i = 0; i < icons.size(); ++i) {
            if (icons[i] == id) return static_cast<int>(i);
        }
        return 0;
    };

    const int dlgW = showStarter ? 396 : 356;
    const int dlgH = showStarter ? 268 : 206;

    return RunModalDialog(owner, isNew ? L"New Drawer" : L"Drawer Properties", dlgW, dlgH, [&](ModalHost& h) {
        int y = 16;
        const int ctrlX = showStarter ? 124 : 114;
        const int ctrlW = dlgW - ctrlX - 14;

        h.AddLabel(14, y + 3, ctrlX - 18, 18, L"Drawer Name:");
        edName = h.AddEdit(201, ctrlX, y, ctrlW, 22, drawer.name);
        y += 30;

        if (showStarter) {
            h.AddLabel(14, y + 3, ctrlX - 18, 18, L"Starter Folder:");
            cbStarter = h.AddCombo(205, ctrlX, y, ctrlW, 160);
            SendMessageW(cbStarter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Shortcuts (Programs, Files & Web Links)"));
            SendMessageW(cbStarter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Reminders (Checklist & Floating Notes)"));
            SendMessageW(cbStarter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"File Folder (Auto-Populate Directory)"));
            SendMessageW(cbStarter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Calendar (Appointments & Day Planner)"));
            SendMessageW(cbStarter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Addresses (A-Z Rolodex Contact Book)"));
            SendMessageW(cbStarter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"None (Empty Drawer)"));
            int initStarter = 0;
            if (!starterChoice->createFolder) {
                initStarter = 5;
            } else {
                switch (starterChoice->folderType) {
                case FolderType::Shortcuts:  initStarter = 0; break;
                case FolderType::Reminders:  initStarter = 1; break;
                case FolderType::FileFolder: initStarter = 2; break;
                case FolderType::Calendar:   initStarter = 3; break;
                case FolderType::Addresses:  initStarter = 4; break;
                }
            }
            SendMessageW(cbStarter, CB_SETCURSEL, initStarter, 0);
            y += 30;

            h.AddLabel(14, y + 3, ctrlX - 18, 18, L"Directory Path:");
            edStarterDir = h.AddEdit(206, ctrlX, y, ctrlW - 70, 22, starterChoice->directoryPath);
            btnStarterBrowse = h.AddButton(207, ctrlX + ctrlW - 66, y - 1, 66, 24, L"Browse...", false);
            y += 30;
        }

        h.AddLabel(14, y + 3, ctrlX - 18, 18, L"Drawer Icon:");
        cbIcon = h.AddCombo(202, ctrlX, y, ctrlW, 150);
        for (const auto& ic : icons) {
            SendMessageW(cbIcon, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ic.c_str()));
        }
        SendMessageW(cbIcon, CB_SETCURSEL, findIconIndex(drawer.iconId), 0);
        y += 30;

        h.AddLabel(14, y + 3, ctrlX - 18, 18, L"Drawer Color:");
        cbColor = h.AddCombo(203, ctrlX, y, ctrlW, 180);
        SendMessageW(cbColor, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"(Use Cabinet Theme Default)"));
        int colSel = 0;
        for (size_t i = 0; i < colors.size(); ++i) {
            SendMessageW(cbColor, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(colors[i].name.c_str()));
            if (drawer.colorOverride != 0 && drawer.colorOverride == colors[i].rgb) {
                colSel = static_cast<int>(i) + 1;
            }
        }
        SendMessageW(cbColor, CB_SETCURSEL, colSel, 0);
        y += 30;

        chkFullHeight = h.AddCheck(204, 14, y, dlgW - 28, 20,
                                   L"Open this drawer full height (down to screen edge)", drawer.fullHeight);
        y += 36;

        h.AddButton(IDOK, dlgW - 182, y, 80, 26, L"OK", true);
        h.AddButton(IDCANCEL, dlgW - 94, y, 80, 26, L"Cancel", false);

        auto syncStarterUi = [&](bool updateIcon) {
            if (!showStarter) return;
            int sel = ModalHost::ComboSel(cbStarter);
            bool isFileDir = (sel == 2);
            EnableWindow(edStarterDir, isFileDir);
            EnableWindow(btnStarterBrowse, isFileDir);
            if (updateIcon) {
                std::wstring suggestedIcon = L"folder";
                switch (sel) {
                case 0: suggestedIcon = L"apps"; break;
                case 1: suggestedIcon = L"reminders"; break;
                case 2: suggestedIcon = L"folder"; break;
                case 3: suggestedIcon = L"calendar"; break;
                case 4: suggestedIcon = L"addresses"; break;
                default: suggestedIcon = L"folder"; break;
                }
                SendMessageW(cbIcon, CB_SETCURSEL, findIconIndex(suggestedIcon), 0);
            }
        };
        syncStarterUi(false);

        h.onCommand = [&](UINT id) -> bool {
            if (showStarter && id == 205 && h.lastNotify == CBN_SELCHANGE) {
                syncStarterUi(true);
                return false;
            }
            if (showStarter && id == 207) {
                std::wstring chosen = BrowseForPath(h.hwnd, true);
                if (!chosen.empty()) {
                    SetWindowTextW(edStarterDir, chosen.c_str());
                    std::wstring curName = ModalHost::GetText(edName);
                    if (curName.empty() || curName == L"New Drawer") {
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
                    MessageBoxW(h.hwnd, L"Please enter a name for the drawer.", L"SmartCenter", MB_ICONINFORMATION);
                    return true;
                }
                if (showStarter) {
                    int sel = ModalHost::ComboSel(cbStarter);
                    if (sel == 5) {
                        starterChoice->createFolder = false;
                    } else {
                        starterChoice->createFolder = true;
                        switch (sel) {
                        case 1: starterChoice->folderType = FolderType::Reminders;  starterChoice->folderName = nm; break;
                        case 2: starterChoice->folderType = FolderType::FileFolder; starterChoice->folderName = nm; break;
                        case 3: starterChoice->folderType = FolderType::Calendar;   starterChoice->folderName = nm; break;
                        case 4: starterChoice->folderType = FolderType::Addresses;  starterChoice->folderName = nm; break;
                        case 0:
                        default: starterChoice->folderType = FolderType::Shortcuts; starterChoice->folderName = L"My Shortcuts"; break;
                        }
                        starterChoice->directoryPath = ModalHost::GetText(edStarterDir);
                        if (starterChoice->folderType == FolderType::FileFolder && starterChoice->directoryPath.empty()) {
                            MessageBoxW(h.hwnd, L"Please choose a directory path for the File Folder.", L"SmartCenter", MB_ICONINFORMATION);
                            return true;
                        }
                    }
                }
                drawer.name = nm;
                int ii = std::max(0, ModalHost::ComboSel(cbIcon));
                drawer.iconId = icons[static_cast<size_t>(std::min<int>(ii, static_cast<int>(icons.size()) - 1))];
                int ci = ModalHost::ComboSel(cbColor);
                drawer.colorOverride = (ci > 0 && ci <= static_cast<int>(colors.size())) ? colors[static_cast<size_t>(ci - 1)].rgb : 0;
                drawer.fullHeight = ModalHost::IsChecked(chkFullHeight);
                h.accepted = true;
                h.done = true;
                return true;
            }
            return false;
        };
    });
}

bool ShowFolderDialog(HWND owner, FolderModel& folder, bool isNew, bool forceFileFolder, bool allowTypeChange) {
    const auto& colors = GetFolderTabColors();
    const auto& icons = GetAvailableIcons();
    if (forceFileFolder) {
        folder.type = FolderType::FileFolder;
        if (folder.iconId.empty()) folder.iconId = L"folder";
    }
    const bool canEditType = !forceFileFolder && (isNew || allowTypeChange);
    const FolderType initialType = folder.type;

    HWND edName = nullptr, cbType = nullptr, cbColor = nullptr, cbView = nullptr, edDir = nullptr, edFilter = nullptr, btnBrowse = nullptr;

    return RunModalDialog(owner, isNew ? (forceFileFolder ? L"Add File Folder" : L"New Folder") : L"Folder Properties",
                          400, 272, [&](ModalHost& h) {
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
        if (!canEditType) EnableWindow(cbType, FALSE);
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
        y += 40;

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
                if (isNew || folder.type != initialType) {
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
    HWND edTitle = nullptr, edDate = nullptr, cbStart = nullptr, cbDur = nullptr;
    HWND cbRepeat = nullptr, cbInterval = nullptr, cbUnit = nullptr, cbCustomNth = nullptr, edUntil = nullptr;
    HWND edNotes = nullptr;

    static const int kDurValues[] = { 30, 60, 90, 120, 180, 240 };
    static const wchar_t* kDurLabels[] = { L"30 minutes", L"1 hour", L"1.5 hours", L"2 hours", L"3 hours", L"4 hours" };

    // Determine initial repeat preset & custom controls from existing AppointmentItem
    int initPreset = 0;
    int initInterval = std::clamp(appt.recurInterval, 1, 33);
    int initUnit = 0; // 0=Days, 1=Weeks, 2=Months(same date), 3=Months(Nth weekday), 4=Years
    int initNthIdx = 0; // 0=1st, 1=2nd, 2=3rd, 3=4th, 4=Last
    if (appt.recurNth == -1) initNthIdx = 4;
    else if (appt.recurNth >= 1 && appt.recurNth <= 4) initNthIdx = appt.recurNth - 1;

    switch (appt.recurType) {
    case RecurrenceType::None:
        initPreset = 0;
        break;
    case RecurrenceType::Daily:
        if (initInterval == 1) initPreset = 1;
        else { initPreset = 10; initUnit = 0; }
        break;
    case RecurrenceType::Weekly:
        if (initInterval == 1) initPreset = 2;
        else { initPreset = 10; initUnit = 1; }
        break;
    case RecurrenceType::Weekdays:
        initPreset = 3;
        break;
    case RecurrenceType::MonthlyNth:
        if (initInterval == 1 && (appt.recurNth == -1 || (appt.recurNth >= 1 && appt.recurNth <= 4))) {
            initPreset = (appt.recurNth == -1) ? 8 : (3 + appt.recurNth);
        } else {
            initPreset = 10;
            initUnit = 3;
        }
        break;
    case RecurrenceType::MonthlyDay:
        initPreset = 10;
        initUnit = 2;
        break;
    case RecurrenceType::Annually:
        if (initInterval == 1) initPreset = 9;
        else { initPreset = 10; initUnit = 4; }
        break;
    }

    return RunModalDialog(owner, isNew ? L"New Appointment" : L"Edit Appointment", 412, 366, [&](ModalHost& h) {
        int y = 14;
        h.AddLabel(14, y + 3, 88, 18, L"Description:");
        edTitle = h.AddEdit(501, 106, y, 292, 22, appt.title);
        y += 28;

        h.AddLabel(14, y + 3, 88, 18, L"Date:");
        edDate = h.AddEdit(502, 106, y, 118, 22, appt.dateIso);
        h.AddLabel(230, y + 3, 168, 18, L"(YYYY-MM-DD)");
        y += 28;

        h.AddLabel(14, y + 3, 88, 18, L"Start Time:");
        cbStart = h.AddCombo(503, 106, y, 118, 180);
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

        h.AddLabel(232, y + 3, 56, 18, L"Duration:");
        cbDur = h.AddCombo(504, 292, y, 106, 140);
        int durSel = 1;
        for (int i = 0; i < 6; ++i) {
            SendMessageW(cbDur, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kDurLabels[i]));
            if (appt.durationMinutes == kDurValues[i]) durSel = i;
        }
        SendMessageW(cbDur, CB_SETCURSEL, durSel, 0);
        y += 32;

        h.AddLabel(14, y + 3, 88, 18, L"Repeat:");
        cbRepeat = h.AddCombo(510, 106, y, 292, 240);
        y += 28;

        h.AddLabel(14, y + 3, 88, 18, L"Repeat every:");
        cbInterval = h.AddCombo(511, 106, y, 56, 220);
        for (int n = 1; n <= 33; ++n) {
            std::wstring s = std::to_wstring(n);
            SendMessageW(cbInterval, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.c_str()));
        }
        SendMessageW(cbInterval, CB_SETCURSEL, initInterval - 1, 0);

        cbUnit = h.AddCombo(512, 168, y, 132, 140);
        SendMessageW(cbUnit, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Days"));
        SendMessageW(cbUnit, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Weeks"));
        SendMessageW(cbUnit, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Months (same day)"));
        SendMessageW(cbUnit, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Months (Nth day)"));
        SendMessageW(cbUnit, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Years"));
        SendMessageW(cbUnit, CB_SETCURSEL, initUnit, 0);

        cbCustomNth = h.AddCombo(513, 306, y, 92, 140);
        SendMessageW(cbCustomNth, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"1st"));
        SendMessageW(cbCustomNth, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"2nd"));
        SendMessageW(cbCustomNth, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"3rd"));
        SendMessageW(cbCustomNth, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"4th"));
        SendMessageW(cbCustomNth, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Last"));
        SendMessageW(cbCustomNth, CB_SETCURSEL, initNthIdx, 0);
        y += 28;

        h.AddLabel(14, y + 3, 88, 18, L"Ends on:");
        edUntil = h.AddEdit(514, 106, y, 118, 22, appt.recurUntil);
        h.AddLabel(230, y + 3, 168, 18, L"(optional, YYYY-MM-DD)");
        y += 30;

        h.AddLabel(14, y + 3, 88, 18, L"Notes:");
        edNotes = h.AddEdit(505, 106, y, 292, 108, appt.notes, true);
        y += 120;

        if (!isNew) {
            h.AddButton(506, 14, y, 82, 26, L"Delete", false);
        }
        h.AddButton(IDOK, 228, y, 80, 26, L"OK", true);
        h.AddButton(IDCANCEL, 318, y, 80, 26, L"Cancel", false);

        auto getDateParts = [&](int& outY, int& outM, int& outD, int& outDow) {
            std::wstring ds = ModalHost::GetText(edDate);
            if (!ParseIsoDate(ds, outY, outM, outD)) {
                if (!ParseIsoDate(appt.dateIso, outY, outM, outD)) {
                    ParseIsoDate(TodayIsoDate(), outY, outM, outD);
                }
            }
            outDow = DayOfWeekForDate(outY, outM, outD);
        };

        auto populateRepeatPresets = [&](int preserveSel) {
            int yy = 2026, mm = 12, dd = 29, dow = 2;
            getDateParts(yy, mm, dd, dow);
            std::wstring wd = FullWeekdayName(dow);
            std::wstring annualLbl = L"Annually on " + ShortMonthName(mm) + L" " + std::to_wstring(dd);

            SendMessageW(cbRepeat, WM_SETREDRAW, FALSE, 0);
            SendMessageW(cbRepeat, CB_RESETCONTENT, 0, 0);
            SendMessageW(cbRepeat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Does not repeat"));
            SendMessageW(cbRepeat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Daily"));
            std::wstring wLbl = L"Weekly on " + wd + L"s";
            SendMessageW(cbRepeat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wLbl.c_str()));
            SendMessageW(cbRepeat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Every weekday (Mon-Fri)"));
            for (int nth = 1; nth <= 4; ++nth) {
                std::wstring mLbl = L"Monthly on " + OrdinalNthName(nth) + L" " + wd;
                SendMessageW(cbRepeat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(mLbl.c_str()));
            }
            std::wstring lastLbl = L"Monthly on Last " + wd;
            SendMessageW(cbRepeat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(lastLbl.c_str()));
            SendMessageW(cbRepeat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(annualLbl.c_str()));
            SendMessageW(cbRepeat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Custom..."));
            SendMessageW(cbRepeat, CB_SETCURSEL, std::clamp(preserveSel, 0, 10), 0);
            SendMessageW(cbRepeat, WM_SETREDRAW, TRUE, 0);
            InvalidateRect(cbRepeat, nullptr, TRUE);
        };

        auto syncRepeatControls = [&]() {
            int pSel = ModalHost::ComboSel(cbRepeat);
            bool repeats = (pSel > 0);
            bool isCustom = (pSel == 10);
            bool isCustomNth = isCustom && (ModalHost::ComboSel(cbUnit) == 3);
            EnableWindow(cbInterval, isCustom);
            EnableWindow(cbUnit, isCustom);
            EnableWindow(cbCustomNth, isCustomNth);
            EnableWindow(edUntil, repeats);
        };

        populateRepeatPresets(initPreset);
        syncRepeatControls();

        h.onCommand = [&](UINT id) -> bool {
            if (id == 502 && h.lastNotify == EN_CHANGE) {
                int curSel = ModalHost::ComboSel(cbRepeat);
                if (curSel < 0) curSel = 0;
                populateRepeatPresets(curSel);
                return false;
            }
            if ((id == 510 || id == 512) && h.lastNotify == CBN_SELCHANGE) {
                syncRepeatControls();
                return false;
            }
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
                int dow = DayOfWeekForDate(yy, mm, dd);

                int pSel = std::clamp(ModalHost::ComboSel(cbRepeat), 0, 10);
                std::wstring untilRaw = ModalHost::GetText(edUntil);
                std::wstring untilIso;
                if (pSel > 0 && !untilRaw.empty()) {
                    int uy = 0, um = 0, ud = 0;
                    if (!ParseIsoDate(untilRaw, uy, um, ud)) {
                        MessageBoxW(h.hwnd, L"Please enter a valid End Date in YYYY-MM-DD format (or leave it blank).", L"SmartCenter", MB_ICONINFORMATION);
                        return true;
                    }
                    untilIso = FormatIsoDate(uy, um, ud);
                }

                appt.title = nm;
                appt.dateIso = FormatIsoDate(yy, mm, dd);
                appt.startMinutes = std::clamp(ModalHost::ComboSel(cbStart), 0, 47) * 30;
                int di = std::clamp(ModalHost::ComboSel(cbDur), 0, 5);
                appt.durationMinutes = kDurValues[di];
                appt.notes = ModalHost::GetText(edNotes);
                appt.recurUntil = untilIso;
                appt.recurInterval = 1;
                appt.recurNth = 0;
                appt.recurWeekday = -1;

                switch (pSel) {
                case 0:
                    appt.recurType = RecurrenceType::None;
                    appt.recurUntil.clear();
                    break;
                case 1:
                    appt.recurType = RecurrenceType::Daily;
                    appt.recurInterval = 1;
                    break;
                case 2:
                    appt.recurType = RecurrenceType::Weekly;
                    appt.recurInterval = 1;
                    appt.recurWeekday = dow;
                    break;
                case 3:
                    appt.recurType = RecurrenceType::Weekdays;
                    appt.recurInterval = 1;
                    break;
                case 4: case 5: case 6: case 7:
                    appt.recurType = RecurrenceType::MonthlyNth;
                    appt.recurInterval = 1;
                    appt.recurNth = pSel - 3; // 1..4
                    appt.recurWeekday = dow;
                    break;
                case 8:
                    appt.recurType = RecurrenceType::MonthlyNth;
                    appt.recurInterval = 1;
                    appt.recurNth = -1; // Last
                    appt.recurWeekday = dow;
                    break;
                case 9:
                    appt.recurType = RecurrenceType::Annually;
                    appt.recurInterval = 1;
                    break;
                case 10: {
                    int iv = std::clamp(ModalHost::ComboSel(cbInterval) + 1, 1, 33);
                    int unit = std::clamp(ModalHost::ComboSel(cbUnit), 0, 4);
                    appt.recurInterval = iv;
                    switch (unit) {
                    case 0: appt.recurType = RecurrenceType::Daily; break;
                    case 1: appt.recurType = RecurrenceType::Weekly; appt.recurWeekday = dow; break;
                    case 2: appt.recurType = RecurrenceType::MonthlyDay; break;
                    case 3: {
                        appt.recurType = RecurrenceType::MonthlyNth;
                        int ni = std::clamp(ModalHost::ComboSel(cbCustomNth), 0, 4);
                        appt.recurNth = (ni == 4) ? -1 : (ni + 1);
                        appt.recurWeekday = dow;
                        break;
                    }
                    case 4: appt.recurType = RecurrenceType::Annually; break;
                    }
                    break;
                }
                }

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
        L"SmartCenter 1.1\n"
        L"Classic Filing Cabinet Desktop Organizer for Windows 11\n\n"
        L"An independent tribute inspired by Lotus SmartCenter (1997).\n"
        L"Small, quiet, offline, and entirely yours.\n\n"
        L"Data location:\n" + dataDir;
    MessageBoxW(owner, msg.c_str(), L"About SmartCenter", MB_ICONINFORMATION | MB_OK);
}

} // namespace sc
