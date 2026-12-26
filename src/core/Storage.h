#pragma once
#include "core/Models.h"
#include <sqlite3.h>
#include <optional>
#include <string>
#include <vector>

namespace sc {

struct BackupEntry {
    std::wstring filename;
    std::wstring fullPath;
    std::wstring timestampText;
    uint64_t sizeBytes = 0;
};

class Storage {
public:
    Storage() = default;
    ~Storage();

    Storage(const Storage&) = delete;
    Storage& operator=(const Storage&) = delete;

    bool Open(const std::wstring& dataDir);
    void Close();
    bool IsOpen() const { return db_ != nullptr; }

    std::wstring DataDir() const { return dataDir_; }
    std::wstring DbPath() const { return dbPath_; }
    std::wstring BackupDir() const { return backupDir_; }

    // Settings
    CabinetSettings LoadSettings();
    bool SaveSettings(const CabinetSettings& s);

    // Drawers
    std::vector<DrawerModel> LoadDrawers();
    int64_t CreateDrawer(const DrawerModel& d);
    bool UpdateDrawer(const DrawerModel& d);
    bool DeleteDrawer(int64_t drawerId);
    bool ReorderDrawers(const std::vector<int64_t>& orderedIds);

    // Folders
    std::vector<FolderModel> LoadFolders(int64_t drawerId);
    std::optional<FolderModel> GetFolder(int64_t folderId);
    int64_t CreateFolder(const FolderModel& f);
    bool UpdateFolder(const FolderModel& f);
    bool DeleteFolder(int64_t folderId);
    bool ReorderFolders(int64_t drawerId, const std::vector<int64_t>& orderedIds);

    // Shortcuts
    std::vector<ShortcutItem> LoadShortcuts(int64_t folderId);
    int64_t CreateShortcut(const ShortcutItem& item);
    bool UpdateShortcut(const ShortcutItem& item);
    bool DeleteShortcut(int64_t itemId);
    bool ReorderShortcuts(int64_t folderId, const std::vector<int64_t>& orderedIds);

    // Reminders
    std::vector<ReminderItem> LoadReminders(int64_t folderId);
    std::vector<ReminderItem> LoadFloatingReminders();
    std::optional<ReminderItem> GetReminder(int64_t reminderId);
    int64_t CreateReminder(const ReminderItem& item);
    bool UpdateReminder(const ReminderItem& item);
    bool DeleteReminder(int64_t reminderId);

    // Appointments
    std::vector<AppointmentItem> LoadAppointmentsForDate(int64_t folderId, const std::wstring& dateIso);
    std::vector<AppointmentItem> LoadAppointmentsInRange(int64_t folderId, const std::wstring& startIso, const std::wstring& endIso);
    std::vector<std::wstring> LoadDatesWithAppointmentsInMonth(int64_t folderId, int year, int month);
    int64_t CreateAppointment(const AppointmentItem& item);
    bool UpdateAppointment(const AppointmentItem& item);
    bool DeleteAppointment(int64_t appointmentId);

    // Contacts
    std::vector<ContactItem> LoadContacts(int64_t folderId);
    std::optional<ContactItem> GetContact(int64_t contactId);
    int64_t CreateContact(const ContactItem& item);
    bool UpdateContact(const ContactItem& item);
    bool DeleteContact(int64_t contactId);

    // Automatic local backups & restore
    bool CreateBackupNow(std::wstring* outBackupPath = nullptr);
    bool RunAutoBackupIfDue(int retentionCount = 14);
    std::vector<BackupEntry> ListBackups() const;
    bool RestoreFromBackup(const std::wstring& backupPath);

private:
    bool InitSchema();
    bool SeedDefaultCabinetIfEmpty();
    bool ExecSql(const char* sql);
    std::wstring GetSettingRaw(const std::string& key, const std::wstring& defVal);
    bool SetSettingRaw(const std::string& key, const std::wstring& val);
    void PruneOldBackups(int keepCount);

    sqlite3* db_ = nullptr;
    std::wstring dataDir_;
    std::wstring dbPath_;
    std::wstring backupDir_;
};

} // namespace sc
