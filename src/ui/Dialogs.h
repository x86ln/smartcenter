#pragma once
#include "core/Models.h"
#include "core/Storage.h"
#include <windows.h>
#include <string>
#include <vector>

namespace sc {

struct StarterFolderChoice {
    bool createFolder = true;
    FolderType folderType = FolderType::Shortcuts;
    std::wstring folderName;
    std::wstring directoryPath;
};

bool ShowCabinetPropertiesDialog(HWND owner, CabinetSettings& settings, bool devMode, const std::wstring& effectiveBackupDir);
bool ShowDrawerDialog(HWND owner, DrawerModel& drawer, bool isNew, StarterFolderChoice* starterChoice = nullptr);
bool ShowFolderDialog(HWND owner, FolderModel& folder, bool isNew, bool forceFileFolder, bool allowTypeChange = false);
bool ShowShortcutDialog(HWND owner, ShortcutItem& item, bool isNew);
bool ShowAppointmentDialog(HWND owner, AppointmentItem& appt, bool isNew, bool& outDelete);
bool ShowContactDialog(HWND owner, ContactItem& contact, bool isNew, bool& outDelete);
bool ShowRestoreBackupDialog(HWND owner, const std::vector<BackupEntry>& backups, std::wstring& outSelectedPath);
void ShowAboutDialog(HWND owner, const std::wstring& dataDir);

} // namespace sc
