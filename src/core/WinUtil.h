#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace sc {

std::string WideToUtf8(const std::wstring& wstr);
std::wstring Utf8ToWide(const std::string& str);

// DPI helpers
UINT GetWindowDpiSafe(HWND hwnd);
int DipToPx(int dip, UINT dpi);
float DipToPxF(float dip, UINT dpi);
int PxToDip(int px, UINT dpi);
float PxToDipF(int px, UINT dpi);

// Monitor discovery
struct MonitorInfoEx {
    HMONITOR hmon = nullptr;
    std::wstring deviceName;
    RECT bounds{};
    RECT workArea{};
    bool isPrimary = false;
    UINT dpi = 96;
};

std::vector<MonitorInfoEx> EnumerateMonitors();
MonitorInfoEx FindMonitorByDevice(const std::wstring& deviceName);

// Known user folders
std::wstring GetDefaultDataDirectory();
std::wstring GetKnownFolderPathSafe(const GUID& folderId);
std::wstring GetExecutablePath();

// Shell shortcut (.lnk) resolution & launching
struct ResolvedShortcut {
    std::wstring title;
    std::wstring targetPath;
    std::wstring arguments;
    std::wstring workingDir;
    std::wstring iconPath;
    int iconIndex = 0;
};

ResolvedShortcut ResolveDroppedPath(const std::wstring& path);
bool LaunchTarget(HWND owner, const std::wstring& target, const std::wstring& args = L"", const std::wstring& workDir = L"");
bool RevealInExplorer(const std::wstring& path);

// Extract shell HICON (caller owns and must DestroyIcon)
HICON ExtractFileIcon(const std::wstring& path, bool largeIcon);

// Clipboard helper
bool CopyTextToClipboard(HWND owner, const std::wstring& text);

// Startup with Windows (HKCU\Software\Microsoft\Windows\CurrentVersion\Run)
bool IsStartupWithWindowsEnabled();
bool SetStartupWithWindowsEnabled(bool enabled, bool devModeGuard);

// Date/time helpers
std::wstring TodayIsoDate();
std::wstring OffsetIsoDate(const std::wstring& isoDate, int deltaDays);
int64_t DaysBetweenIsoDates(const std::wstring& fromIso, const std::wstring& toIso);
bool ParseIsoDate(const std::wstring& isoDate, int& year, int& month, int& day);
std::wstring FormatIsoDate(int year, int month, int day);
int DayOfWeekForDate(int year, int month, int day); // 0=Sun..6=Sat
int DaysInMonth(int year, int month);
std::wstring ShortWeekdayName(int dow);
std::wstring FullWeekdayName(int dow);
std::wstring OrdinalNthName(int nth); // 1="1st", 2="2nd", 3="3rd", 4="4th", -1="Last"
std::wstring ShortMonthName(int month);
std::wstring FullMonthName(int month);
std::wstring CurrentTimestampIso();
int CurrentMinutesOfDay();

} // namespace sc
