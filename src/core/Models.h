#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace sc {

enum class DockEdge : int {
    Top = 0,
    Bottom = 1,
};

enum class ThemeId : int {
    ClassicSlate = 0,
    MillenniumCobalt = 1,
    WarmPutty = 2,
    ForestSage = 3,
    BurledOak = 4,
};

enum class HandleStyle : int {
    SculptedBar = 0,
    ChromePull = 1,
    ClassicBevel = 2,
};

enum class FolderType : int {
    Shortcuts = 0,
    FileFolder = 1,
    Reminders = 2,
    Calendar = 3,
    Addresses = 4,
};

enum class IconViewMode : int {
    List = 0,
    LargeIcons = 1,
};

enum class RecurrenceType : int {
    None = 0,
    Daily = 1,      // Every N days (1..33+)
    Weekly = 2,     // Every N weeks on start weekday (e.g., Weekly on Tuesdays)
    Weekdays = 3,   // Every weekday (Mon–Fri)
    MonthlyDay = 4, // Every N months on same day-of-month (clamped to month end)
    MonthlyNth = 5, // Every N months on 1st/2nd/3rd/4th/Last weekday (e.g., 1st Tuesday)
    Annually = 6,   // Every N years on month/day (e.g., Annually on Dec 29)
};

constexpr const wchar_t* kMonitorSpanAll = L"__ALL__";

struct CabinetSettings {
    DockEdge dockEdge = DockEdge::Top;
    std::wstring monitorDevice; // Empty = primary monitor, kMonitorSpanAll = span across all monitors
    bool autoHide = false;
    ThemeId theme = ThemeId::ClassicSlate;
    HandleStyle handleStyle = HandleStyle::SculptedBar;
    std::wstring cabinetLabel = L"SmartCenter";
    bool animateDrawers = true;
    bool singleClickLaunch = false;
    bool startWithWindows = false;
    bool autoBackup = true;
    bool defaultFullHeight = false;
    int drawerWidthDip = 180;
    int defaultDrawerHeightDip = 360;
    int backupRetentionDays = 14;
    std::wstring customBackupDir; // Empty = <dataDir>\backups
};

struct DrawerModel {
    int64_t id = 0;
    std::wstring name;
    std::wstring iconId = L"folder"; // apps, calendar, addresses, reminders, files, globe, folder, star, docs
    uint32_t colorOverride = 0;      // 0 = use theme default
    int sortOrder = 0;
    bool isOpen = false;
    bool fullHeight = false;         // Stretch drawer all the way to opposite edge of screen workArea
    int widthDip = 204;
    int heightDip = 360;
    int64_t activeFolderId = 0;
};

struct FolderModel {
    int64_t id = 0;
    int64_t drawerId = 0;
    std::wstring name;
    FolderType type = FolderType::Shortcuts;
    uint32_t tabColor = 0x007B7B; // RGB (0xRRGGBB)
    std::wstring iconId = L"folder";
    int sortOrder = 0;
    IconViewMode viewMode = IconViewMode::List;
    std::wstring directoryPath; // Used when type == FileFolder
    std::wstring fileFilter = L"*";
    int calendarDays = 1;       // 1..7 for Calendar folders
};

struct ShortcutItem {
    int64_t id = 0;
    int64_t folderId = 0;
    std::wstring title;
    std::wstring targetPath;
    std::wstring arguments;
    std::wstring workingDir;
    std::wstring iconPath;
    int iconIndex = 0;
    int sortOrder = 0;
};

struct ReminderItem {
    int64_t id = 0;
    int64_t folderId = 0;
    std::wstring text;
    bool completed = false;
    int sortOrder = 0;
    bool isFloating = false;
    int floatX = 200;
    int floatY = 160;
    int floatW = 210;
    int floatH = 88;
    uint32_t noteColor = 0xFFF8B0; // Classic canary yellow sticky note
    std::wstring createdAt;
    std::wstring completedAt;
};

struct AppointmentItem {
    int64_t id = 0;
    int64_t folderId = 0;
    std::wstring dateIso;       // Series start date (YYYY-MM-DD)
    int startMinutes = 9 * 60;  // Minutes from midnight (e.g., 540 = 9:00 AM)
    int durationMinutes = 60;   // Duration in minutes
    std::wstring title;
    std::wstring notes;
    uint32_t color = 0xDCEEFB;  // Soft pastel highlight for appointment block

    // Recurrence fields (schema v2)
    RecurrenceType recurType = RecurrenceType::None;
    int recurInterval = 1;      // 1..33+ (days/weeks/months/years)
    int recurNth = 0;           // 1..4 or -1 (Last) for MonthlyNth
    int recurWeekday = -1;      // 0=Sun..6=Sat (-1 = derive from dateIso)
    std::wstring recurUntil;    // Optional end date YYYY-MM-DD (empty = no end)
    std::wstring recurExceptions; // Comma-separated skipped YYYY-MM-DD dates

    // Transient runtime date for expanded occurrences (empty -> use dateIso)
    std::wstring occurrenceDateIso;

    bool IsRecurring() const { return recurType != RecurrenceType::None; }
    std::wstring EffectiveDateIso() const {
        return occurrenceDateIso.empty() ? dateIso : occurrenceDateIso;
    }
};

struct ContactItem {
    int64_t id = 0;
    int64_t folderId = 0;
    std::wstring firstName;
    std::wstring lastName;
    std::wstring company;
    std::wstring busAddress;
    std::wstring busPhone;
    std::wstring busEmail;
    std::wstring homeAddress;
    std::wstring homePhone;
    std::wstring homeEmail;
    std::wstring mobilePhone;
    std::wstring notes;

    std::wstring DisplayName() const {
        if (!firstName.empty() && !lastName.empty()) return firstName + L" " + lastName;
        if (!lastName.empty()) return lastName;
        if (!firstName.empty()) return firstName;
        if (!company.empty()) return company;
        return L"(Unnamed)";
    }

    wchar_t IndexLetter() const {
        const std::wstring& key = !lastName.empty() ? lastName : (!firstName.empty() ? firstName : company);
        if (key.empty()) return L'#';
        wchar_t ch = key[0];
        if (ch >= L'a' && ch <= L'z') ch = static_cast<wchar_t>(ch - L'a' + L'A');
        if (ch >= L'A' && ch <= L'Z') return ch;
        return L'#';
    }
};

std::wstring FolderTypeToString(FolderType t);
FolderType FolderTypeFromString(const std::wstring& s);
std::wstring RecurrenceTypeToString(RecurrenceType t);
RecurrenceType RecurrenceTypeFromString(const std::wstring& s);
bool AppointmentOccursOnDate(const AppointmentItem& ap, const std::wstring& targetIso);
std::wstring FormatRecurrenceSummary(const AppointmentItem& ap);

} // namespace sc
