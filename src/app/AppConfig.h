#pragma once
#include <string>

namespace sc {

struct AppConfig {
    std::wstring dataDir;         // --data-dir <path> (overrides %APPDATA%\SmartCenter)
    bool noAppBar = false;        // --no-appbar (skip SHAppBarMessage desktop reservation)
    bool noAnim = false;          // --no-anim (instant drawer open/close for testing)
    bool devMode = false;         // --dev (disables startup registry writes & single-instance lock clash)
    bool openDemoDrawers = false; // --open-demo (opens default drawers for visual inspection)
    int exitAfterMs = 0;          // --exit-after-ms <ms> (auto-exit for smoke/automated verification)
};

AppConfig ParseCommandLine(int argc, wchar_t** argv);

} // namespace sc
