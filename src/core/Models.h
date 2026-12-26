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

struct CabinetSettings {
    DockEdge dockEdge = DockEdge::Top;
    std::wstring monitorDevice; // Empty = primary monitor
    bool autoHide = false;
    ThemeId theme = ThemeId::ClassicSlate;
    HandleStyle handleStyle = HandleStyle::SculptedBar;
    std::wstring cabinetLabel = L"SmartCenter";
    bool animateDrawers = true;
    bool singleClickLaunch = false;
    bool startWithWindows = false;
    bool autoBackup = true;
    int drawerWidthDip = 180;
    int defaultDrawerHeightDip = 360;
    int backupRetentionDays = 14;
};

struct DrawerModel {
    int64_t id = 0;
    std::wstring name;
    std::wstring iconId = L"folder"; // apps, calendar, addresses, reminders, files, globe, folder, star, docs
    uint32_t colorOverride = 0;      // 0 = use theme default
    int sortOrder = 0;
    bool isOpen = false;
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
    std::wstring dateIso;       // YYYY-MM-DD
    int startMinutes = 9 * 60;  // Minutes from midnight (e.g., 540 = 9:00 AM)
    int durationMinutes = 60;   // Duration in minutes
    std::wstring title;
    std::wstring notes;
    uint32_t color = 0xDCEEFB;  // Soft pastel highlight for appointment block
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

} // namespace sc
