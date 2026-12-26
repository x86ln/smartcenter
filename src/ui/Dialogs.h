#pragma once
#include "core/Models.h"
#include "core/Storage.h"
#include <windows.h>
#include <string>
#include <vector>

namespace sc {

bool ShowCabinetPropertiesDialog(HWND owner, CabinetSettings& settings, bool devMode);
bool ShowDrawerDialog(HWND owner, DrawerModel& drawer, bool isNew);
bool ShowFolderDialog(HWND owner, FolderModel& folder, bool isNew, bool forceFileFolder);
bool ShowShortcutDialog(HWND owner, ShortcutItem& item, bool isNew);
bool ShowAppointmentDialog(HWND owner, AppointmentItem& appt, bool isNew, bool& outDelete);
bool ShowContactDialog(HWND owner, ContactItem& contact, bool isNew, bool& outDelete);
bool ShowRestoreBackupDialog(HWND owner, const std::vector<BackupEntry>& backups, std::wstring& outSelectedPath);
void ShowAboutDialog(HWND owner, const std::wstring& dataDir);

} // namespace sc
