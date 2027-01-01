#include "core/WinUtil.h"
#include "core/Models.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <wil/com.h>
#include <wil/resource.h>
#include <filesystem>
#include <cstdio>
#include <ctime>
#include <algorithm>

namespace fs = std::filesystem;

namespace sc {

std::wstring FolderTypeToString(FolderType t) {
    switch (t) {
    case FolderType::Shortcuts:  return L"shortcuts";
    case FolderType::FileFolder: return L"file_folder";
    case FolderType::Reminders:  return L"reminders";
    case FolderType::Calendar:   return L"calendar";
    case FolderType::Addresses:  return L"addresses";
    }
    return L"shortcuts";
}

FolderType FolderTypeFromString(const std::wstring& s) {
    if (s == L"file_folder") return FolderType::FileFolder;
    if (s == L"reminders")   return FolderType::Reminders;
    if (s == L"calendar")    return FolderType::Calendar;
    if (s == L"addresses")   return FolderType::Addresses;
    return FolderType::Shortcuts;
}

std::wstring RecurrenceTypeToString(RecurrenceType t) {
    switch (t) {
    case RecurrenceType::None:       return L"none";
    case RecurrenceType::Daily:      return L"daily";
    case RecurrenceType::Weekly:     return L"weekly";
    case RecurrenceType::Weekdays:   return L"weekdays";
    case RecurrenceType::MonthlyDay: return L"monthly_day";
    case RecurrenceType::MonthlyNth: return L"monthly_nth";
    case RecurrenceType::Annually:   return L"annually";
    }
    return L"none";
}

RecurrenceType RecurrenceTypeFromString(const std::wstring& s) {
    if (s == L"daily")       return RecurrenceType::Daily;
    if (s == L"weekly")      return RecurrenceType::Weekly;
    if (s == L"weekdays")    return RecurrenceType::Weekdays;
    if (s == L"monthly_day") return RecurrenceType::MonthlyDay;
    if (s == L"monthly_nth") return RecurrenceType::MonthlyNth;
    if (s == L"annually")    return RecurrenceType::Annually;
    return RecurrenceType::None;
}

static bool IsDateInExceptions(const std::wstring& exceptions, const std::wstring& targetIso) {
    if (exceptions.empty() || targetIso.empty()) return false;
    size_t pos = 0;
    while (pos < exceptions.size()) {
        size_t comma = exceptions.find(L',', pos);
        std::wstring token = (comma == std::wstring::npos)
            ? exceptions.substr(pos)
            : exceptions.substr(pos, comma - pos);
        if (token == targetIso) return true;
        if (comma == std::wstring::npos) break;
        pos = comma + 1;
    }
    return false;
}

bool AppointmentOccursOnDate(const AppointmentItem& ap, const std::wstring& targetIso) {
    int sy = 0, sm = 0, sd = 0;
    int ty = 0, tm = 0, td = 0;
    if (!ParseIsoDate(ap.dateIso, sy, sm, sd) || !ParseIsoDate(targetIso, ty, tm, td)) {
        return false;
    }
    if (targetIso < ap.dateIso) return false;
    if (!ap.recurUntil.empty() && targetIso > ap.recurUntil) return false;
    if (IsDateInExceptions(ap.recurExceptions, targetIso)) return false;

    int interval = std::max(1, ap.recurInterval);
    int64_t deltaDays = DaysBetweenIsoDates(ap.dateIso, targetIso);
    if (deltaDays < 0) return false;

    switch (ap.recurType) {
    case RecurrenceType::None:
        return deltaDays == 0;
    case RecurrenceType::Daily:
        return (deltaDays % interval) == 0;
    case RecurrenceType::Weekly:
        return (deltaDays % (static_cast<int64_t>(interval) * 7)) == 0;
    case RecurrenceType::Weekdays: {
        int dow = DayOfWeekForDate(ty, tm, td);
        return dow >= 1 && dow <= 5;
    }
    case RecurrenceType::MonthlyDay: {
        int monthsDiff = (ty - sy) * 12 + (tm - sm);
        if (monthsDiff < 0 || (monthsDiff % interval) != 0) return false;
        int expectedDay = std::min(sd, DaysInMonth(ty, tm));
        return td == expectedDay;
    }
    case RecurrenceType::MonthlyNth: {
        int monthsDiff = (ty - sy) * 12 + (tm - sm);
        if (monthsDiff < 0 || (monthsDiff % interval) != 0) return false;
        int wd = (ap.recurWeekday >= 0 && ap.recurWeekday <= 6)
            ? ap.recurWeekday
            : DayOfWeekForDate(sy, sm, sd);
        int nth = ap.recurNth;
        if (nth == 0) {
            nth = ((sd - 1) / 7) + 1;
            if (nth > 4) nth = -1;
        }
        int dim = DaysInMonth(ty, tm);
        if (nth > 0) {
            int firstDow = DayOfWeekForDate(ty, tm, 1);
            int firstMatch = 1 + ((wd - firstDow + 7) % 7);
            int expectedDay = firstMatch + (nth - 1) * 7;
            return expectedDay <= dim && td == expectedDay;
        } else {
            int lastDow = DayOfWeekForDate(ty, tm, dim);
            int expectedDay = dim - ((lastDow - wd + 7) % 7);
            return td == expectedDay;
        }
    }
    case RecurrenceType::Annually: {
        int yearsDiff = ty - sy;
        if (yearsDiff < 0 || (yearsDiff % interval) != 0) return false;
        if (tm != sm) return false;
        int expectedDay = std::min(sd, DaysInMonth(ty, tm));
        return td == expectedDay;
    }
    }
    return false;
}

std::wstring FormatRecurrenceSummary(const AppointmentItem& ap) {
    int y = 0, m = 0, d = 0;
    if (!ParseIsoDate(ap.dateIso, y, m, d)) return L"Does not repeat";
    int dow = (ap.recurWeekday >= 0 && ap.recurWeekday <= 6) ? ap.recurWeekday : DayOfWeekForDate(y, m, d);
    int interval = std::max(1, ap.recurInterval);

    switch (ap.recurType) {
    case RecurrenceType::None:
        return L"Does not repeat";
    case RecurrenceType::Daily:
        return (interval == 1) ? L"Daily" : (L"Every " + std::to_wstring(interval) + L" days");
    case RecurrenceType::Weekly:
        return (interval == 1)
            ? (L"Weekly on " + FullWeekdayName(dow) + L"s")
            : (L"Every " + std::to_wstring(interval) + L" weeks on " + FullWeekdayName(dow));
    case RecurrenceType::Weekdays:
        return L"Every weekday (Mon-Fri)";
    case RecurrenceType::MonthlyDay:
        return (interval == 1)
            ? (L"Monthly on day " + std::to_wstring(d))
            : (L"Every " + std::to_wstring(interval) + L" months on day " + std::to_wstring(d));
    case RecurrenceType::MonthlyNth: {
        int nth = ap.recurNth != 0 ? ap.recurNth : (((d - 1) / 7) + 1);
        if (nth > 4) nth = -1;
        return (interval == 1)
            ? (L"Monthly on " + OrdinalNthName(nth) + L" " + FullWeekdayName(dow))
            : (L"Every " + std::to_wstring(interval) + L" months on " + OrdinalNthName(nth) + L" " + FullWeekdayName(dow));
    }
    case RecurrenceType::Annually:
        return (interval == 1)
            ? (L"Annually on " + ShortMonthName(m) + L" " + std::to_wstring(d))
            : (L"Every " + std::to_wstring(interval) + L" years on " + ShortMonthName(m) + L" " + std::to_wstring(d));
    }
    return L"Does not repeat";
}

std::string WideToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& str) {
    if (str.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), out.data(), len);
    return out;
}

UINT GetWindowDpiSafe(HWND hwnd) {
    if (hwnd && IsWindow(hwnd)) {
        UINT dpi = GetDpiForWindow(hwnd);
        if (dpi > 0) return dpi;
    }
    UINT dpi = GetDpiForSystem();
    return dpi > 0 ? dpi : 96;
}

int DipToPx(int dip, UINT dpi) {
    return MulDiv(dip, static_cast<int>(dpi), 96);
}

float DipToPxF(float dip, UINT dpi) {
    return dip * (static_cast<float>(dpi) / 96.0f);
}

int PxToDip(int px, UINT dpi) {
    return MulDiv(px, 96, static_cast<int>(dpi));
}

float PxToDipF(int px, UINT dpi) {
    return static_cast<float>(px) * 96.0f / static_cast<float>(dpi > 0 ? dpi : 96);
}

std::vector<MonitorInfoEx> EnumerateMonitors() {
    std::vector<MonitorInfoEx> result;
    EnumDisplayMonitors(nullptr, nullptr,
        [](HMONITOR hmon, HDC, LPRECT, LPARAM lp) -> BOOL {
            auto* list = reinterpret_cast<std::vector<MonitorInfoEx>*>(lp);
            MONITORINFOEXW mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hmon, &mi)) {
                MonitorInfoEx info;
                info.hmon = hmon;
                info.deviceName = mi.szDevice;
                info.bounds = mi.rcMonitor;
                info.workArea = mi.rcWork;
                info.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
                UINT dpiX = 96, dpiY = 96;
                if (SUCCEEDED(GetDpiForMonitor(hmon, MDT_EFFECTIVE_DPI, &dpiX, &dpiY))) {
                    info.dpi = dpiX;
                }
                list->push_back(std::move(info));
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&result));
    return result;
}

MonitorInfoEx FindMonitorByDevice(const std::wstring& deviceName) {
    auto list = EnumerateMonitors();
    if (!deviceName.empty()) {
        for (const auto& m : list) {
            if (_wcsicmp(m.deviceName.c_str(), deviceName.c_str()) == 0) {
                return m;
            }
        }
    }
    for (const auto& m : list) {
        if (m.isPrimary) return m;
    }
    if (!list.empty()) return list.front();
    MonitorInfoEx fallback;
    fallback.bounds = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &fallback.workArea, 0);
    fallback.isPrimary = true;
    fallback.dpi = GetDpiForSystem();
    return fallback;
}

std::wstring GetKnownFolderPathSafe(const GUID& folderId) {
    wil::unique_cotaskmem_string path;
    if (SUCCEEDED(SHGetKnownFolderPath(folderId, KF_FLAG_DEFAULT, nullptr, path.put())) && path) {
        return std::wstring(path.get());
    }
    return {};
}

std::wstring GetDefaultDataDirectory() {
    std::wstring appData = GetKnownFolderPathSafe(FOLDERID_RoamingAppData);
    if (appData.empty()) {
        wchar_t buf[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH) > 0) {
            appData = buf;
        }
    }
    if (appData.empty()) appData = L".";
    return (fs::path(appData) / L"SmartCenter").wstring();
}

std::wstring GetExecutablePath() {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return {};
        if (len < buf.size() - 1) {
            buf.resize(len);
            return buf;
        }
        buf.resize(buf.size() * 2);
    }
}

ResolvedShortcut ResolveDroppedPath(const std::wstring& path) {
    ResolvedShortcut res;
    fs::path p(path);
    res.title = p.stem().wstring();
    if (res.title.empty()) res.title = p.filename().wstring();
    if (res.title.empty()) res.title = path;
    res.targetPath = path;

    std::wstring ext = p.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);

    if (ext == L".lnk") {
        wil::com_ptr<IShellLinkW> shellLink;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(shellLink.put())))) {
            wil::com_ptr<IPersistFile> pf;
            if (SUCCEEDED(shellLink->QueryInterface(IID_PPV_ARGS(pf.put()))) &&
                SUCCEEDED(pf->Load(path.c_str(), STGM_READ))) {
                wchar_t target[MAX_PATH * 2]{};
                wchar_t args[MAX_PATH * 2]{};
                wchar_t workDir[MAX_PATH * 2]{};
                wchar_t iconLoc[MAX_PATH * 2]{};
                int iconIdx = 0;
                if (SUCCEEDED(shellLink->GetPath(target, ARRAYSIZE(target), nullptr, SLGP_RAWPATH)) && target[0]) {
                    res.targetPath = target;
                }
                if (SUCCEEDED(shellLink->GetArguments(args, ARRAYSIZE(args)))) {
                    res.arguments = args;
                }
                if (SUCCEEDED(shellLink->GetWorkingDirectory(workDir, ARRAYSIZE(workDir)))) {
                    res.workingDir = workDir;
                }
                if (SUCCEEDED(shellLink->GetIconLocation(iconLoc, ARRAYSIZE(iconLoc), &iconIdx)) && iconLoc[0]) {
                    res.iconPath = iconLoc;
                    res.iconIndex = iconIdx;
                }
            }
        }
    } else if (ext == L".url") {
        wchar_t urlBuf[2048]{};
        if (GetPrivateProfileStringW(L"InternetShortcut", L"URL", L"", urlBuf, ARRAYSIZE(urlBuf), path.c_str()) > 0) {
            res.targetPath = urlBuf;
        }
    }
    return res;
}

bool LaunchTarget(HWND owner, const std::wstring& target, const std::wstring& args, const std::wstring& workDir) {
    if (target.empty()) return false;
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.hwnd = owner;
    sei.lpVerb = L"open";
    sei.lpFile = target.c_str();
    sei.lpParameters = args.empty() ? nullptr : args.c_str();
    sei.lpDirectory = workDir.empty() ? nullptr : workDir.c_str();
    sei.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&sei) != FALSE;
}

bool RevealInExplorer(const std::wstring& path) {
    if (path.empty()) return false;
    std::wstring param = L"/select,\"" + path + L"\"";
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
}

HICON ExtractFileIcon(const std::wstring& path, bool largeIcon) {
    SHFILEINFOW sfi{};
    UINT flags = SHGFI_ICON | (largeIcon ? SHGFI_LARGEICON : SHGFI_SMALLICON);

    std::wstring lookupPath = path;
    bool isUrl = (path.rfind(L"http://", 0) == 0 || path.rfind(L"https://", 0) == 0 || path.rfind(L"mailto:", 0) == 0);
    if (isUrl) {
        flags |= SHGFI_USEFILEATTRIBUTES;
        lookupPath = L"dummy.url";
        if (SHGetFileInfoW(lookupPath.c_str(), FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi), flags) && sfi.hIcon) {
            return sfi.hIcon;
        }
    }

    if (SHGetFileInfoW(lookupPath.c_str(), 0, &sfi, sizeof(sfi), flags) && sfi.hIcon) {
        return sfi.hIcon;
    }

    // Fallback to extension-based icon if path doesn't currently exist
    flags |= SHGFI_USEFILEATTRIBUTES;
    if (SHGetFileInfoW(lookupPath.c_str(), FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi), flags) && sfi.hIcon) {
        return sfi.hIcon;
    }
    return nullptr;
}

bool CopyTextToClipboard(HWND owner, const std::wstring& text) {
    if (!OpenClipboard(owner)) return false;
    auto closeGuard = wil::scope_exit([] { CloseClipboard(); });
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hMem) return false;
    void* ptr = GlobalLock(hMem);
    if (!ptr) {
        GlobalFree(hMem);
        return false;
    }
    memcpy(ptr, text.c_str(), bytes);
    GlobalUnlock(hMem);
    if (!SetClipboardData(CF_UNICODETEXT, hMem)) {
        GlobalFree(hMem);
        return false;
    }
    return true;
}

static constexpr const wchar_t* kRunRegSubKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static constexpr const wchar_t* kRunValueName = L"SmartCenter";

bool IsStartupWithWindowsEnabled() {
    wil::unique_hkey key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegSubKey, 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    LONG rc = RegQueryValueExW(key.get(), kRunValueName, nullptr, &type, nullptr, &size);
    return rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && size > sizeof(wchar_t);
}

bool SetStartupWithWindowsEnabled(bool enabled, bool devModeGuard) {
    if (devModeGuard) {
        // Safety rule: development / test builds must never modify Windows startup entries.
        return false;
    }
    wil::unique_hkey key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegSubKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }
    if (enabled) {
        std::wstring cmd = L"\"" + GetExecutablePath() + L"\"";
        LONG rc = RegSetValueExW(
            key.get(),
            kRunValueName,
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(cmd.c_str()),
            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
        return rc == ERROR_SUCCESS;
    } else {
        LONG rc = RegDeleteValueW(key.get(), kRunValueName);
        return rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND;
    }
}

namespace {
// Howard Hinnant's exact civil-from-days / days-from-civil algorithms (valid for all Gregorian years)
int64_t DaysFromCivil(int y, unsigned m, unsigned d) {
    y -= (m <= 2);
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

void CivilFromDays(int64_t z, int& y, int& m, int& d) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = static_cast<int>(yoe) + static_cast<int>(era * 400);
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    m = static_cast<int>(mp + (mp < 10 ? 3 : -9));
    y += (m <= 2);
}
} // namespace

bool ParseIsoDate(const std::wstring& isoDate, int& year, int& month, int& day) {
    if (isoDate.size() < 10) return false;
    if (swscanf_s(isoDate.c_str(), L"%d-%d-%d", &year, &month, &day) != 3) return false;
    if (year < 1900 || year > 2999 || month < 1 || month > 12) return false;
    if (day < 1 || day > DaysInMonth(year, month)) return false;
    return true;
}

std::wstring FormatIsoDate(int year, int month, int day) {
    wchar_t buf[32]{};
    swprintf_s(buf, L"%04d-%02d-%02d", year, month, day);
    return buf;
}

std::wstring TodayIsoDate() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    return FormatIsoDate(st.wYear, st.wMonth, st.wDay);
}

std::wstring OffsetIsoDate(const std::wstring& isoDate, int deltaDays) {
    int y = 0, m = 0, d = 0;
    if (!ParseIsoDate(isoDate, y, m, d)) {
        return TodayIsoDate();
    }
    int64_t days = DaysFromCivil(y, static_cast<unsigned>(m), static_cast<unsigned>(d)) + deltaDays;
    CivilFromDays(days, y, m, d);
    return FormatIsoDate(y, m, d);
}

int64_t DaysBetweenIsoDates(const std::wstring& fromIso, const std::wstring& toIso) {
    int y1 = 0, m1 = 0, d1 = 0, y2 = 0, m2 = 0, d2 = 0;
    if (!ParseIsoDate(fromIso, y1, m1, d1) || !ParseIsoDate(toIso, y2, m2, d2)) return 0;
    return DaysFromCivil(y2, static_cast<unsigned>(m2), static_cast<unsigned>(d2)) -
           DaysFromCivil(y1, static_cast<unsigned>(m1), static_cast<unsigned>(d1));
}

int DayOfWeekForDate(int year, int month, int day) {
    int64_t z = DaysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
    // 1970-01-01 (z=0) was Thursday (4)
    int dow = static_cast<int>((z + 4) % 7);
    return dow < 0 ? dow + 7 : dow;
}

int DaysInMonth(int year, int month) {
    static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 30;
    if (month == 2) {
        bool leap = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
        return leap ? 29 : 28;
    }
    return kDays[month - 1];
}

std::wstring ShortWeekdayName(int dow) {
    static const wchar_t* kNames[7] = {L"Sun", L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat"};
    return (dow >= 0 && dow < 7) ? kNames[dow] : L"";
}

std::wstring FullWeekdayName(int dow) {
    static const wchar_t* kNames[7] = {L"Sunday", L"Monday", L"Tuesday", L"Wednesday", L"Thursday", L"Friday", L"Saturday"};
    return (dow >= 0 && dow < 7) ? kNames[dow] : L"";
}

std::wstring OrdinalNthName(int nth) {
    switch (nth) {
    case 1:  return L"1st";
    case 2:  return L"2nd";
    case 3:  return L"3rd";
    case 4:  return L"4th";
    default: return L"Last";
    }
}

std::wstring ShortMonthName(int month) {
    static const wchar_t* kNames[12] = {
        L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun",
        L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"
    };
    return (month >= 1 && month <= 12) ? kNames[month - 1] : L"";
}

std::wstring FullMonthName(int month) {
    static const wchar_t* kNames[12] = {
        L"January", L"February", L"March", L"April", L"May", L"June",
        L"July", L"August", L"September", L"October", L"November", L"December"
    };
    return (month >= 1 && month <= 12) ? kNames[month - 1] : L"";
}

std::wstring CurrentTimestampIso() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[64]{};
    swprintf_s(buf, L"%04d-%02d-%02dT%02d:%02d:%02d",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

int CurrentMinutesOfDay() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    return st.wHour * 60 + st.wMinute;
}

} // namespace sc
