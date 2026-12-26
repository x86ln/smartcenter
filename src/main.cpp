#include "app/App.h"
#include "ui/AppBar.h"
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <objbase.h>
#include <wil/resource.h>
#include <cstdlib>

namespace {

LONG WINAPI CrashCleanupFilter(EXCEPTION_POINTERS*) {
    sc::AppBarManager::EmergencyCleanupAll();
    return EXCEPTION_CONTINUE_SEARCH;
}

BOOL WINAPI ConsoleCtrlCleanup(DWORD) {
    sc::AppBarManager::EmergencyCleanupAll();
    return FALSE;
}

void AtExitCleanup() {
    sc::AppBarManager::EmergencyCleanupAll();
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // Guarantee desktop AppBar work-area reservations are released even on abnormal exit
    std::atexit(AtExitCleanup);
    SetUnhandledExceptionFilter(CrashCleanupFilter);
    SetConsoleCtrlHandler(ConsoleCtrlCleanup, TRUE);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    sc::AppConfig config = sc::ParseCommandLine(argc, argv);
    if (argv) LocalFree(argv);

    // Single-instance guard for production runs (isolated dev/test runs use separate mutex scope)
    wil::unique_handle instanceMutex;
    if (!config.devMode) {
        instanceMutex.reset(CreateMutexW(nullptr, TRUE, L"Local\\SmartCenter_SingleInstance_Mutex_v1"));
        if (instanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
            HWND existing = FindWindowW(L"SmartCenterCabinetBarClass", L"SmartCenter");
            if (existing) {
                SetForegroundWindow(existing);
            }
            return 0;
        }
    }

    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    auto comGuard = wil::scope_exit([hrCom] {
        if (SUCCEEDED(hrCom)) CoUninitialize();
    });

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);

    sc::App app(config);
    if (!app.Initialize()) {
        sc::AppBarManager::EmergencyCleanupAll();
        return 1;
    }

    int rc = app.Run();
    sc::AppBarManager::EmergencyCleanupAll();
    return rc;
}
