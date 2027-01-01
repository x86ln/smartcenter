#include "core/Storage.h"
#include "core/WinUtil.h"
#include <shlobj.h>
#include <filesystem>
#include <algorithm>
#include <cstdio>

namespace fs = std::filesystem;

namespace sc {

namespace {

struct StmtGuard {
    sqlite3_stmt* stmt = nullptr;
    ~StmtGuard() {
        if (stmt) sqlite3_finalize(stmt);
    }
};

struct TransactionGuard {
    sqlite3* db = nullptr;
    bool active = false;
    explicit TransactionGuard(sqlite3* d) : db(d) {
        if (db) {
            char* err = nullptr;
            active = (sqlite3_exec(db, "BEGIN IMMEDIATE;", nullptr, nullptr, &err) == SQLITE_OK);
            if (err) sqlite3_free(err);
        }
    }
    bool Commit() {
        if (!active || !db) return false;
        char* err = nullptr;
        bool ok = (sqlite3_exec(db, "COMMIT;", nullptr, nullptr, &err) == SQLITE_OK);
        if (err) sqlite3_free(err);
        if (ok) active = false;
        return ok;
    }
    ~TransactionGuard() {
        if (active && db) {
            char* err = nullptr;
            sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, &err);
            if (err) sqlite3_free(err);
        }
    }
};

std::wstring ColWStr(sqlite3_stmt* stmt, int col) {
    const unsigned char* txt = sqlite3_column_text(stmt, col);
    if (!txt) return {};
    return Utf8ToWide(reinterpret_cast<const char*>(txt));
}

void BindWStr(sqlite3_stmt* stmt, int idx, const std::wstring& val) {
    std::string u8 = WideToUtf8(val);
    sqlite3_bind_text(stmt, idx, u8.c_str(), static_cast<int>(u8.size()), SQLITE_TRANSIENT);
}

int ParseIntSafe(const std::wstring& s, int defVal) {
    if (s.empty()) return defVal;
    try {
        return std::stoi(s);
    } catch (...) {
        return defVal;
    }
}

bool ParseBoolSafe(const std::wstring& s, bool defVal) {
    if (s == L"1" || s == L"true" || s == L"TRUE") return true;
    if (s == L"0" || s == L"false" || s == L"FALSE") return false;
    return defVal;
}

} // namespace

Storage::~Storage() {
    Close();
}

bool Storage::Open(const std::wstring& dataDir) {
    Close();
    dataDir_ = dataDir.empty() ? GetDefaultDataDirectory() : dataDir;
    std::error_code ec;
    fs::create_directories(dataDir_, ec);
    backupDir_ = (fs::path(dataDir_) / L"backups").wstring();
    fs::create_directories(backupDir_, ec);
    dbPath_ = (fs::path(dataDir_) / L"smartcenter.db").wstring();

    std::string u8Path = WideToUtf8(dbPath_);
    if (sqlite3_open(u8Path.c_str(), &db_) != SQLITE_OK) {
        Close();
        return false;
    }

    sqlite3_busy_timeout(db_, 3000);
    ExecSql("PRAGMA journal_mode=WAL;");
    ExecSql("PRAGMA synchronous=NORMAL;");
    ExecSql("PRAGMA foreign_keys=ON;");

    if (!InitSchema()) {
        Close();
        return false;
    }
    SeedDefaultCabinetIfEmpty();
    customBackupDir_ = GetSettingRaw("custom_backup_dir", L"");
    return true;
}

std::wstring Storage::BackupDir() const {
    return customBackupDir_.empty() ? backupDir_ : customBackupDir_;
}

void Storage::SetCustomBackupDir(const std::wstring& dir) {
    customBackupDir_ = dir;
    if (!customBackupDir_.empty()) {
        std::error_code ec;
        fs::create_directories(customBackupDir_, ec);
    }
}

void Storage::Close() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool Storage::ExecSql(const char* sql) {
    if (!db_) return false;
    char* err = nullptr;
    int rc = sqlite3_exec(db_, sql, nullptr, nullptr, &err);
    if (err) sqlite3_free(err);
    return rc == SQLITE_OK;
}

bool Storage::ColumnExists(const char* table, const char* col) {
    if (!db_) return false;
    std::string sql = std::string("PRAGMA table_info(") + table + ");";
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st.stmt, nullptr) != SQLITE_OK) return false;
    while (sqlite3_step(st.stmt) == SQLITE_ROW) {
        const unsigned char* name = sqlite3_column_text(st.stmt, 1);
        if (name && _stricmp(reinterpret_cast<const char*>(name), col) == 0) {
            return true;
        }
    }
    return false;
}

bool Storage::MigrateSchema() {
    // Non-destructive v1 -> v2 upgrade preserving all existing user data!
    if (!ColumnExists("drawers", "full_height")) {
        ExecSql("ALTER TABLE drawers ADD COLUMN full_height INTEGER NOT NULL DEFAULT 0;");
    }
    if (!ColumnExists("appointments", "recur_type")) {
        ExecSql("ALTER TABLE appointments ADD COLUMN recur_type TEXT NOT NULL DEFAULT 'none';");
    }
    if (!ColumnExists("appointments", "recur_interval")) {
        ExecSql("ALTER TABLE appointments ADD COLUMN recur_interval INTEGER NOT NULL DEFAULT 1;");
    }
    if (!ColumnExists("appointments", "recur_nth")) {
        ExecSql("ALTER TABLE appointments ADD COLUMN recur_nth INTEGER NOT NULL DEFAULT 0;");
    }
    if (!ColumnExists("appointments", "recur_weekday")) {
        ExecSql("ALTER TABLE appointments ADD COLUMN recur_weekday INTEGER NOT NULL DEFAULT -1;");
    }
    if (!ColumnExists("appointments", "recur_until")) {
        ExecSql("ALTER TABLE appointments ADD COLUMN recur_until TEXT NOT NULL DEFAULT '';");
    }
    if (!ColumnExists("appointments", "recur_exceptions")) {
        ExecSql("ALTER TABLE appointments ADD COLUMN recur_exceptions TEXT NOT NULL DEFAULT '';");
    }
    return ExecSql("PRAGMA user_version = 2;");
}

bool Storage::InitSchema() {
    const char* schema = R"SQL(
CREATE TABLE IF NOT EXISTS settings (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS drawers (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    name TEXT NOT NULL,
    icon_id TEXT NOT NULL DEFAULT 'folder',
    color_override INTEGER NOT NULL DEFAULT 0,
    sort_order INTEGER NOT NULL DEFAULT 0,
    is_open INTEGER NOT NULL DEFAULT 0,
    width_dip INTEGER NOT NULL DEFAULT 204,
    height_dip INTEGER NOT NULL DEFAULT 360,
    active_folder_id INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS folders (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    drawer_id INTEGER NOT NULL REFERENCES drawers(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    folder_type TEXT NOT NULL DEFAULT 'shortcuts',
    tab_color INTEGER NOT NULL DEFAULT 31611,
    icon_id TEXT NOT NULL DEFAULT 'folder',
    sort_order INTEGER NOT NULL DEFAULT 0,
    view_mode TEXT NOT NULL DEFAULT 'list',
    directory_path TEXT NOT NULL DEFAULT '',
    file_filter TEXT NOT NULL DEFAULT '*',
    calendar_days INTEGER NOT NULL DEFAULT 1
);

CREATE TABLE IF NOT EXISTS shortcut_items (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    folder_id INTEGER NOT NULL REFERENCES folders(id) ON DELETE CASCADE,
    title TEXT NOT NULL,
    target_path TEXT NOT NULL,
    arguments TEXT NOT NULL DEFAULT '',
    working_dir TEXT NOT NULL DEFAULT '',
    icon_path TEXT NOT NULL DEFAULT '',
    icon_index INTEGER NOT NULL DEFAULT 0,
    sort_order INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS reminders (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    folder_id INTEGER NOT NULL REFERENCES folders(id) ON DELETE CASCADE,
    text TEXT NOT NULL,
    completed INTEGER NOT NULL DEFAULT 0,
    sort_order INTEGER NOT NULL DEFAULT 0,
    is_floating INTEGER NOT NULL DEFAULT 0,
    float_x INTEGER NOT NULL DEFAULT 200,
    float_y INTEGER NOT NULL DEFAULT 160,
    float_w INTEGER NOT NULL DEFAULT 216,
    float_h INTEGER NOT NULL DEFAULT 86,
    note_color INTEGER NOT NULL DEFAULT 16775344,
    created_at TEXT NOT NULL DEFAULT '',
    completed_at TEXT NOT NULL DEFAULT ''
);

CREATE TABLE IF NOT EXISTS appointments (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    folder_id INTEGER NOT NULL REFERENCES folders(id) ON DELETE CASCADE,
    date_iso TEXT NOT NULL,
    start_minutes INTEGER NOT NULL DEFAULT 540,
    duration_minutes INTEGER NOT NULL DEFAULT 60,
    title TEXT NOT NULL,
    notes TEXT NOT NULL DEFAULT '',
    color INTEGER NOT NULL DEFAULT 14479099
);

CREATE INDEX IF NOT EXISTS idx_appointments_folder_date ON appointments(folder_id, date_iso);

CREATE TABLE IF NOT EXISTS contacts (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    folder_id INTEGER NOT NULL REFERENCES folders(id) ON DELETE CASCADE,
    first_name TEXT NOT NULL DEFAULT '',
    last_name TEXT NOT NULL DEFAULT '',
    company TEXT NOT NULL DEFAULT '',
    bus_address TEXT NOT NULL DEFAULT '',
    bus_phone TEXT NOT NULL DEFAULT '',
    bus_email TEXT NOT NULL DEFAULT '',
    home_address TEXT NOT NULL DEFAULT '',
    home_phone TEXT NOT NULL DEFAULT '',
    home_email TEXT NOT NULL DEFAULT '',
    mobile_phone TEXT NOT NULL DEFAULT '',
    notes TEXT NOT NULL DEFAULT ''
);

PRAGMA user_version = 1;
)SQL";
    if (!ExecSql(schema)) return false;
    return MigrateSchema();
}

bool Storage::SeedDefaultCabinetIfEmpty() {
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT COUNT(*) FROM drawers;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    int count = 0;
    if (sqlite3_step(st.stmt) == SQLITE_ROW) {
        count = sqlite3_column_int(st.stmt, 0);
    }
    if (count > 0) return true;

    TransactionGuard tx(db_);
    if (!tx.active) return false;

    auto docsPath = GetKnownFolderPathSafe(FOLDERID_Documents);
    auto desktopPath = GetKnownFolderPathSafe(FOLDERID_Desktop);
    auto picturesPath = GetKnownFolderPathSafe(FOLDERID_Pictures);
    auto downloadsPath = GetKnownFolderPathSafe(FOLDERID_Downloads);

    // 1. Programs drawer (echoing SmartSuite drawer)
    DrawerModel dProg;
    dProg.name = L"Programs";
    dProg.iconId = L"apps";
    dProg.sortOrder = 0;
    dProg.widthDip = 210;
    dProg.heightDip = 370;
    int64_t progId = CreateDrawer(dProg);

    FolderModel fApps;
    fApps.drawerId = progId;
    fApps.name = L"Applications";
    fApps.type = FolderType::Shortcuts;
    fApps.tabColor = 0x007B7B; // Classic SmartCenter teal
    fApps.iconId = L"apps";
    fApps.sortOrder = 0;
    fApps.viewMode = IconViewMode::List;
    int64_t fAppsId = CreateFolder(fApps);

    // Pre-populate handy native Windows accessories
    struct DefaultApp { const wchar_t* title; const wchar_t* target; };
    const DefaultApp apps[] = {
        { L"Notepad",       L"C:\\Windows\\System32\\notepad.exe" },
        { L"Calculator",    L"C:\\Windows\\System32\\calc.exe" },
        { L"Paint",         L"C:\\Windows\\System32\\mspaint.exe" },
        { L"File Explorer", L"C:\\Windows\\explorer.exe" },
    };
    int sIdx = 0;
    for (const auto& a : apps) {
        ShortcutItem si;
        si.folderId = fAppsId;
        si.title = a.title;
        si.targetPath = a.target;
        si.sortOrder = sIdx++;
        CreateShortcut(si);
    }

    if (!docsPath.empty()) {
        FolderModel fDocs;
        fDocs.drawerId = progId;
        fDocs.name = L"My Documents";
        fDocs.type = FolderType::FileFolder;
        fDocs.tabColor = 0x6B2D7B; // Royal purple
        fDocs.iconId = L"docs";
        fDocs.sortOrder = 1;
        fDocs.directoryPath = docsPath;
        CreateFolder(fDocs);
    }
    if (!desktopPath.empty()) {
        FolderModel fDesk;
        fDesk.drawerId = progId;
        fDesk.name = L"Desktop Files";
        fDesk.type = FolderType::FileFolder;
        fDesk.tabColor = 0x1E4C8A; // Classic navy
        fDesk.iconId = L"folder";
        fDesk.sortOrder = 2;
        fDesk.directoryPath = desktopPath;
        CreateFolder(fDesk);
    }
    if (!downloadsPath.empty()) {
        FolderModel fDl;
        fDl.drawerId = progId;
        fDl.name = L"Downloads";
        fDl.type = FolderType::FileFolder;
        fDl.tabColor = 0xA62639; // Crimson
        fDl.iconId = L"folder";
        fDl.sortOrder = 3;
        fDl.directoryPath = downloadsPath;
        CreateFolder(fDl);
    }
    dProg.id = progId;
    dProg.activeFolderId = fAppsId;
    UpdateDrawer(dProg);

    // 2. Reminders drawer (with Home & To Do folders + starter note cards)
    DrawerModel dRem;
    dRem.name = L"Reminders";
    dRem.iconId = L"reminders";
    dRem.sortOrder = 1;
    dRem.widthDip = 224;
    dRem.heightDip = 360;
    int64_t remId = CreateDrawer(dRem);

    FolderModel fHomeRem;
    fHomeRem.drawerId = remId;
    fHomeRem.name = L"Home";
    fHomeRem.type = FolderType::Reminders;
    fHomeRem.tabColor = 0x226F54; // Forest green
    fHomeRem.iconId = L"reminders";
    fHomeRem.sortOrder = 0;
    int64_t fHomeRemId = CreateFolder(fHomeRem);

    FolderModel fTodoRem;
    fTodoRem.drawerId = remId;
    fTodoRem.name = L"Errands";
    fTodoRem.type = FolderType::Reminders;
    fTodoRem.tabColor = 0x8F4B1E; // Warm amber
    fTodoRem.iconId = L"reminders";
    fTodoRem.sortOrder = 1;
    int64_t fTodoRemId = CreateFolder(fTodoRem);

    const wchar_t* starterNotes[] = {
        L"Drag any reminder out of this drawer onto your desktop so it stays on top!",
        L"Click the little box on the left to tick off a task when it's done.",
        L"Double-click any note to edit it, or click the blank card below to add a new one."
    };
    int rIdx = 0;
    for (const auto* txt : starterNotes) {
        ReminderItem ri;
        ri.folderId = fHomeRemId;
        ri.text = txt;
        ri.sortOrder = rIdx++;
        ri.noteColor = 0xFFF8B0;
        ri.createdAt = CurrentTimestampIso();
        CreateReminder(ri);
    }
    {
        ReminderItem ri;
        ri.folderId = fTodoRemId;
        ri.text = L"Pick up stamps and birthday cards";
        ri.sortOrder = 0;
        ri.noteColor = 0xFFF8B0;
        ri.createdAt = CurrentTimestampIso();
        CreateReminder(ri);
    }
    dRem.id = remId;
    dRem.activeFolderId = fHomeRemId;
    UpdateDrawer(dRem);

    // 3. Calendar drawer
    DrawerModel dCal;
    dCal.name = L"Calendar";
    dCal.iconId = L"calendar";
    dCal.sortOrder = 2;
    dCal.widthDip = 228;
    dCal.heightDip = 392;
    int64_t calId = CreateDrawer(dCal);

    FolderModel fCal;
    fCal.drawerId = calId;
    fCal.name = L"Calendar";
    fCal.type = FolderType::Calendar;
    fCal.tabColor = 0x007B7B; // Iconic SmartCenter Calendar teal
    fCal.iconId = L"calendar";
    fCal.sortOrder = 0;
    fCal.calendarDays = 1;
    int64_t fCalId = CreateFolder(fCal);

    {
        AppointmentItem ap;
        ap.folderId = fCalId;
        ap.dateIso = TodayIsoDate();
        ap.startMinutes = 10 * 60;
        ap.durationMinutes = 60;
        ap.title = L"Morning tea & catch up";
        ap.notes = L"Click any hour slot to add an appointment, or drag the ridged bars below to view multiple days.";
        ap.color = 0xD8ECFA;
        CreateAppointment(ap);
    }
    dCal.id = calId;
    dCal.activeFolderId = fCalId;
    UpdateDrawer(dCal);

    // 4. Addresses drawer
    DrawerModel dAddr;
    dAddr.name = L"Addresses";
    dAddr.iconId = L"addresses";
    dAddr.sortOrder = 3;
    dAddr.widthDip = 220;
    dAddr.heightDip = 392;
    int64_t addrId = CreateDrawer(dAddr);

    FolderModel fAddr;
    fAddr.drawerId = addrId;
    fAddr.name = L"Addresses";
    fAddr.type = FolderType::Addresses;
    fAddr.tabColor = 0x3A5A8C; // Classic steel blue
    fAddr.iconId = L"addresses";
    fAddr.sortOrder = 0;
    int64_t fAddrId = CreateFolder(fAddr);

    dAddr.id = addrId;
    dAddr.activeFolderId = fAddrId;
    UpdateDrawer(dAddr);

    // 5. My Files drawer
    DrawerModel dFiles;
    dFiles.name = L"My Files";
    dFiles.iconId = L"folder";
    dFiles.sortOrder = 4;
    dFiles.widthDip = 210;
    dFiles.heightDip = 360;
    int64_t filesId = CreateDrawer(dFiles);

    FolderModel fQuick;
    fQuick.drawerId = filesId;
    fQuick.name = L"Quick Shortcuts";
    fQuick.type = FolderType::Shortcuts;
    fQuick.tabColor = 0x7A2E4D; // Burgundy
    fQuick.iconId = L"star";
    fQuick.sortOrder = 0;
    int64_t fQuickId = CreateFolder(fQuick);

    if (!picturesPath.empty()) {
        FolderModel fPics;
        fPics.drawerId = filesId;
        fPics.name = L"Pictures";
        fPics.type = FolderType::FileFolder;
        fPics.tabColor = 0x2E6B5E;
        fPics.iconId = L"folder";
        fPics.sortOrder = 1;
        fPics.directoryPath = picturesPath;
        CreateFolder(fPics);
    }
    dFiles.id = filesId;
    dFiles.activeFolderId = fQuickId;
    UpdateDrawer(dFiles);

    // 6. Bookmarks drawer (offline shortcut links — launches user's browser on click)
    DrawerModel dWeb;
    dWeb.name = L"Web Links";
    dWeb.iconId = L"globe";
    dWeb.sortOrder = 5;
    dWeb.widthDip = 210;
    dWeb.heightDip = 340;
    int64_t webId = CreateDrawer(dWeb);

    FolderModel fBm;
    fBm.drawerId = webId;
    fBm.name = L"Bookmarks";
    fBm.type = FolderType::Shortcuts;
    fBm.tabColor = 0x1E5B7A;
    fBm.iconId = L"globe";
    fBm.sortOrder = 0;
    int64_t fBmId = CreateFolder(fBm);

    dWeb.id = webId;
    dWeb.activeFolderId = fBmId;
    UpdateDrawer(dWeb);

    return tx.Commit();
}

std::wstring Storage::GetSettingRaw(const std::string& key, const std::wstring& defVal) {
    if (!db_) return defVal;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT value FROM settings WHERE key = ?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return defVal;
    }
    sqlite3_bind_text(st.stmt, 1, key.c_str(), static_cast<int>(key.size()), SQLITE_TRANSIENT);
    if (sqlite3_step(st.stmt) == SQLITE_ROW) {
        return ColWStr(st.stmt, 0);
    }
    return defVal;
}

bool Storage::SetSettingRaw(const std::string& key, const std::wstring& val) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "INSERT INTO settings(key, value) VALUES(?, ?) ON CONFLICT(key) DO UPDATE SET value=excluded.value;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_text(st.stmt, 1, key.c_str(), static_cast<int>(key.size()), SQLITE_TRANSIENT);
    BindWStr(st.stmt, 2, val);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

CabinetSettings Storage::LoadSettings() {
    CabinetSettings s;
    s.dockEdge = static_cast<DockEdge>(ParseIntSafe(GetSettingRaw("dock_edge", L"0"), 0));
    s.monitorDevice = GetSettingRaw("monitor_device", L"");
    s.autoHide = ParseBoolSafe(GetSettingRaw("auto_hide", L"0"), false);
    s.theme = static_cast<ThemeId>(ParseIntSafe(GetSettingRaw("theme", L"0"), 0));
    s.handleStyle = static_cast<HandleStyle>(ParseIntSafe(GetSettingRaw("handle_style", L"0"), 0));
    s.cabinetLabel = GetSettingRaw("cabinet_label", L"SmartCenter");
    if (s.cabinetLabel.empty()) s.cabinetLabel = L"SmartCenter";
    s.animateDrawers = ParseBoolSafe(GetSettingRaw("animate_drawers", L"1"), true);
    s.singleClickLaunch = ParseBoolSafe(GetSettingRaw("single_click_launch", L"0"), false);
    s.startWithWindows = ParseBoolSafe(GetSettingRaw("start_with_windows", L"0"), false);
    s.autoBackup = ParseBoolSafe(GetSettingRaw("auto_backup", L"1"), true);
    s.defaultFullHeight = ParseBoolSafe(GetSettingRaw("default_full_height", L"0"), false);
    s.drawerWidthDip = std::clamp(ParseIntSafe(GetSettingRaw("drawer_width_dip", L"180"), 180), 120, 260);
    s.defaultDrawerHeightDip = std::clamp(ParseIntSafe(GetSettingRaw("default_drawer_height_dip", L"360"), 360), 200, 1200);
    s.backupRetentionDays = std::clamp(ParseIntSafe(GetSettingRaw("backup_retention", L"14"), 14), 3, 60);
    s.customBackupDir = GetSettingRaw("custom_backup_dir", L"");
    return s;
}

bool Storage::SaveSettings(const CabinetSettings& s) {
    TransactionGuard tx(db_);
    if (!tx.active) return false;
    bool ok = true;
    ok &= SetSettingRaw("dock_edge", std::to_wstring(static_cast<int>(s.dockEdge)));
    ok &= SetSettingRaw("monitor_device", s.monitorDevice);
    ok &= SetSettingRaw("auto_hide", s.autoHide ? L"1" : L"0");
    ok &= SetSettingRaw("theme", std::to_wstring(static_cast<int>(s.theme)));
    ok &= SetSettingRaw("handle_style", std::to_wstring(static_cast<int>(s.handleStyle)));
    ok &= SetSettingRaw("cabinet_label", s.cabinetLabel);
    ok &= SetSettingRaw("animate_drawers", s.animateDrawers ? L"1" : L"0");
    ok &= SetSettingRaw("single_click_launch", s.singleClickLaunch ? L"1" : L"0");
    ok &= SetSettingRaw("start_with_windows", s.startWithWindows ? L"1" : L"0");
    ok &= SetSettingRaw("auto_backup", s.autoBackup ? L"1" : L"0");
    ok &= SetSettingRaw("default_full_height", s.defaultFullHeight ? L"1" : L"0");
    ok &= SetSettingRaw("drawer_width_dip", std::to_wstring(s.drawerWidthDip));
    ok &= SetSettingRaw("default_drawer_height_dip", std::to_wstring(s.defaultDrawerHeightDip));
    ok &= SetSettingRaw("backup_retention", std::to_wstring(s.backupRetentionDays));
    ok &= SetSettingRaw("custom_backup_dir", s.customBackupDir);
    SetCustomBackupDir(s.customBackupDir);
    return ok && tx.Commit();
}

std::vector<DrawerModel> Storage::LoadDrawers() {
    std::vector<DrawerModel> out;
    if (!db_) return out;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT id, name, icon_id, color_override, sort_order, is_open, width_dip, height_dip, active_folder_id, full_height FROM drawers ORDER BY sort_order ASC, id ASC;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    while (sqlite3_step(st.stmt) == SQLITE_ROW) {
        DrawerModel d;
        d.id = sqlite3_column_int64(st.stmt, 0);
        d.name = ColWStr(st.stmt, 1);
        d.iconId = ColWStr(st.stmt, 2);
        d.colorOverride = static_cast<uint32_t>(sqlite3_column_int64(st.stmt, 3));
        d.sortOrder = sqlite3_column_int(st.stmt, 4);
        d.isOpen = sqlite3_column_int(st.stmt, 5) != 0;
        d.widthDip = sqlite3_column_int(st.stmt, 6);
        d.heightDip = sqlite3_column_int(st.stmt, 7);
        d.activeFolderId = sqlite3_column_int64(st.stmt, 8);
        d.fullHeight = sqlite3_column_int(st.stmt, 9) != 0;
        out.push_back(std::move(d));
    }
    return out;
}

int64_t Storage::CreateDrawer(const DrawerModel& d) {
    if (!db_) return 0;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "INSERT INTO drawers(name, icon_id, color_override, sort_order, is_open, width_dip, height_dip, active_folder_id, full_height) VALUES(?,?,?,?,?,?,?,?,?);", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return 0;
    }
    BindWStr(st.stmt, 1, d.name);
    BindWStr(st.stmt, 2, d.iconId);
    sqlite3_bind_int64(st.stmt, 3, d.colorOverride);
    sqlite3_bind_int(st.stmt, 4, d.sortOrder);
    sqlite3_bind_int(st.stmt, 5, d.isOpen ? 1 : 0);
    sqlite3_bind_int(st.stmt, 6, d.widthDip);
    sqlite3_bind_int(st.stmt, 7, d.heightDip);
    sqlite3_bind_int64(st.stmt, 8, d.activeFolderId);
    sqlite3_bind_int(st.stmt, 9, d.fullHeight ? 1 : 0);
    if (sqlite3_step(st.stmt) != SQLITE_DONE) return 0;
    return sqlite3_last_insert_rowid(db_);
}

bool Storage::UpdateDrawer(const DrawerModel& d) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE drawers SET name=?, icon_id=?, color_override=?, sort_order=?, is_open=?, width_dip=?, height_dip=?, active_folder_id=?, full_height=? WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    BindWStr(st.stmt, 1, d.name);
    BindWStr(st.stmt, 2, d.iconId);
    sqlite3_bind_int64(st.stmt, 3, d.colorOverride);
    sqlite3_bind_int(st.stmt, 4, d.sortOrder);
    sqlite3_bind_int(st.stmt, 5, d.isOpen ? 1 : 0);
    sqlite3_bind_int(st.stmt, 6, d.widthDip);
    sqlite3_bind_int(st.stmt, 7, d.heightDip);
    sqlite3_bind_int64(st.stmt, 8, d.activeFolderId);
    sqlite3_bind_int(st.stmt, 9, d.fullHeight ? 1 : 0);
    sqlite3_bind_int64(st.stmt, 10, d.id);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

bool Storage::DeleteDrawer(int64_t drawerId) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "DELETE FROM drawers WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st.stmt, 1, drawerId);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

bool Storage::ReorderDrawers(const std::vector<int64_t>& orderedIds) {
    if (!db_) return false;
    TransactionGuard tx(db_);
    if (!tx.active) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE drawers SET sort_order=? WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    for (size_t i = 0; i < orderedIds.size(); ++i) {
        sqlite3_reset(st.stmt);
        sqlite3_bind_int(st.stmt, 1, static_cast<int>(i));
        sqlite3_bind_int64(st.stmt, 2, orderedIds[i]);
        if (sqlite3_step(st.stmt) != SQLITE_DONE) return false;
    }
    return tx.Commit();
}

std::vector<FolderModel> Storage::LoadFolders(int64_t drawerId) {
    std::vector<FolderModel> out;
    if (!db_) return out;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT id, drawer_id, name, folder_type, tab_color, icon_id, sort_order, view_mode, directory_path, file_filter, calendar_days FROM folders WHERE drawer_id=? ORDER BY sort_order ASC, id ASC;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    sqlite3_bind_int64(st.stmt, 1, drawerId);
    while (sqlite3_step(st.stmt) == SQLITE_ROW) {
        FolderModel f;
        f.id = sqlite3_column_int64(st.stmt, 0);
        f.drawerId = sqlite3_column_int64(st.stmt, 1);
        f.name = ColWStr(st.stmt, 2);
        f.type = FolderTypeFromString(ColWStr(st.stmt, 3));
        f.tabColor = static_cast<uint32_t>(sqlite3_column_int64(st.stmt, 4));
        f.iconId = ColWStr(st.stmt, 5);
        f.sortOrder = sqlite3_column_int(st.stmt, 6);
        f.viewMode = (ColWStr(st.stmt, 7) == L"large") ? IconViewMode::LargeIcons : IconViewMode::List;
        f.directoryPath = ColWStr(st.stmt, 8);
        f.fileFilter = ColWStr(st.stmt, 9);
        f.calendarDays = std::clamp(sqlite3_column_int(st.stmt, 10), 1, 7);
        out.push_back(std::move(f));
    }
    return out;
}

std::optional<FolderModel> Storage::GetFolder(int64_t folderId) {
    if (!db_) return std::nullopt;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT id, drawer_id, name, folder_type, tab_color, icon_id, sort_order, view_mode, directory_path, file_filter, calendar_days FROM folders WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    sqlite3_bind_int64(st.stmt, 1, folderId);
    if (sqlite3_step(st.stmt) == SQLITE_ROW) {
        FolderModel f;
        f.id = sqlite3_column_int64(st.stmt, 0);
        f.drawerId = sqlite3_column_int64(st.stmt, 1);
        f.name = ColWStr(st.stmt, 2);
        f.type = FolderTypeFromString(ColWStr(st.stmt, 3));
        f.tabColor = static_cast<uint32_t>(sqlite3_column_int64(st.stmt, 4));
        f.iconId = ColWStr(st.stmt, 5);
        f.sortOrder = sqlite3_column_int(st.stmt, 6);
        f.viewMode = (ColWStr(st.stmt, 7) == L"large") ? IconViewMode::LargeIcons : IconViewMode::List;
        f.directoryPath = ColWStr(st.stmt, 8);
        f.fileFilter = ColWStr(st.stmt, 9);
        f.calendarDays = std::clamp(sqlite3_column_int(st.stmt, 10), 1, 7);
        return f;
    }
    return std::nullopt;
}

int64_t Storage::CreateFolder(const FolderModel& f) {
    if (!db_) return 0;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "INSERT INTO folders(drawer_id, name, folder_type, tab_color, icon_id, sort_order, view_mode, directory_path, file_filter, calendar_days) VALUES(?,?,?,?,?,?,?,?,?,?);", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return 0;
    }
    sqlite3_bind_int64(st.stmt, 1, f.drawerId);
    BindWStr(st.stmt, 2, f.name);
    BindWStr(st.stmt, 3, FolderTypeToString(f.type));
    sqlite3_bind_int64(st.stmt, 4, f.tabColor);
    BindWStr(st.stmt, 5, f.iconId);
    sqlite3_bind_int(st.stmt, 6, f.sortOrder);
    BindWStr(st.stmt, 7, f.viewMode == IconViewMode::LargeIcons ? L"large" : L"list");
    BindWStr(st.stmt, 8, f.directoryPath);
    BindWStr(st.stmt, 9, f.fileFilter.empty() ? L"*" : f.fileFilter);
    sqlite3_bind_int(st.stmt, 10, std::clamp(f.calendarDays, 1, 7));
    if (sqlite3_step(st.stmt) != SQLITE_DONE) return 0;
    return sqlite3_last_insert_rowid(db_);
}

bool Storage::UpdateFolder(const FolderModel& f) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE folders SET drawer_id=?, name=?, folder_type=?, tab_color=?, icon_id=?, sort_order=?, view_mode=?, directory_path=?, file_filter=?, calendar_days=? WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int64(st.stmt, 1, f.drawerId);
    BindWStr(st.stmt, 2, f.name);
    BindWStr(st.stmt, 3, FolderTypeToString(f.type));
    sqlite3_bind_int64(st.stmt, 4, f.tabColor);
    BindWStr(st.stmt, 5, f.iconId);
    sqlite3_bind_int(st.stmt, 6, f.sortOrder);
    BindWStr(st.stmt, 7, f.viewMode == IconViewMode::LargeIcons ? L"large" : L"list");
    BindWStr(st.stmt, 8, f.directoryPath);
    BindWStr(st.stmt, 9, f.fileFilter.empty() ? L"*" : f.fileFilter);
    sqlite3_bind_int(st.stmt, 10, std::clamp(f.calendarDays, 1, 7));
    sqlite3_bind_int64(st.stmt, 11, f.id);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

bool Storage::DeleteFolder(int64_t folderId) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "DELETE FROM folders WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st.stmt, 1, folderId);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

bool Storage::ReorderFolders(int64_t drawerId, const std::vector<int64_t>& orderedIds) {
    if (!db_) return false;
    TransactionGuard tx(db_);
    if (!tx.active) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE folders SET sort_order=? WHERE id=? AND drawer_id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    for (size_t i = 0; i < orderedIds.size(); ++i) {
        sqlite3_reset(st.stmt);
        sqlite3_bind_int(st.stmt, 1, static_cast<int>(i));
        sqlite3_bind_int64(st.stmt, 2, orderedIds[i]);
        sqlite3_bind_int64(st.stmt, 3, drawerId);
        if (sqlite3_step(st.stmt) != SQLITE_DONE) return false;
    }
    return tx.Commit();
}

int Storage::GetFolderItemCount(int64_t folderId) {
    if (!db_) return 0;
    int total = 0;
    const char* queries[] = {
        "SELECT COUNT(*) FROM shortcut_items WHERE folder_id=?;",
        "SELECT COUNT(*) FROM reminders WHERE folder_id=?;",
        "SELECT COUNT(*) FROM appointments WHERE folder_id=?;",
        "SELECT COUNT(*) FROM contacts WHERE folder_id=?;",
    };
    for (const char* q : queries) {
        StmtGuard st;
        if (sqlite3_prepare_v2(db_, q, -1, &st.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int64(st.stmt, 1, folderId);
            if (sqlite3_step(st.stmt) == SQLITE_ROW) {
                total += sqlite3_column_int(st.stmt, 0);
            }
        }
    }
    return total;
}

std::vector<ShortcutItem> Storage::LoadShortcuts(int64_t folderId) {
    std::vector<ShortcutItem> out;
    if (!db_) return out;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT id, folder_id, title, target_path, arguments, working_dir, icon_path, icon_index, sort_order FROM shortcut_items WHERE folder_id=? ORDER BY sort_order ASC, id ASC;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    sqlite3_bind_int64(st.stmt, 1, folderId);
    while (sqlite3_step(st.stmt) == SQLITE_ROW) {
        ShortcutItem item;
        item.id = sqlite3_column_int64(st.stmt, 0);
        item.folderId = sqlite3_column_int64(st.stmt, 1);
        item.title = ColWStr(st.stmt, 2);
        item.targetPath = ColWStr(st.stmt, 3);
        item.arguments = ColWStr(st.stmt, 4);
        item.workingDir = ColWStr(st.stmt, 5);
        item.iconPath = ColWStr(st.stmt, 6);
        item.iconIndex = sqlite3_column_int(st.stmt, 7);
        item.sortOrder = sqlite3_column_int(st.stmt, 8);
        out.push_back(std::move(item));
    }
    return out;
}

int64_t Storage::CreateShortcut(const ShortcutItem& item) {
    if (!db_) return 0;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "INSERT INTO shortcut_items(folder_id, title, target_path, arguments, working_dir, icon_path, icon_index, sort_order) VALUES(?,?,?,?,?,?,?,?);", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return 0;
    }
    sqlite3_bind_int64(st.stmt, 1, item.folderId);
    BindWStr(st.stmt, 2, item.title);
    BindWStr(st.stmt, 3, item.targetPath);
    BindWStr(st.stmt, 4, item.arguments);
    BindWStr(st.stmt, 5, item.workingDir);
    BindWStr(st.stmt, 6, item.iconPath);
    sqlite3_bind_int(st.stmt, 7, item.iconIndex);
    sqlite3_bind_int(st.stmt, 8, item.sortOrder);
    if (sqlite3_step(st.stmt) != SQLITE_DONE) return 0;
    return sqlite3_last_insert_rowid(db_);
}

bool Storage::UpdateShortcut(const ShortcutItem& item) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE shortcut_items SET folder_id=?, title=?, target_path=?, arguments=?, working_dir=?, icon_path=?, icon_index=?, sort_order=? WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int64(st.stmt, 1, item.folderId);
    BindWStr(st.stmt, 2, item.title);
    BindWStr(st.stmt, 3, item.targetPath);
    BindWStr(st.stmt, 4, item.arguments);
    BindWStr(st.stmt, 5, item.workingDir);
    BindWStr(st.stmt, 6, item.iconPath);
    sqlite3_bind_int(st.stmt, 7, item.iconIndex);
    sqlite3_bind_int(st.stmt, 8, item.sortOrder);
    sqlite3_bind_int64(st.stmt, 9, item.id);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

bool Storage::DeleteShortcut(int64_t itemId) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "DELETE FROM shortcut_items WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st.stmt, 1, itemId);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

bool Storage::ReorderShortcuts(int64_t folderId, const std::vector<int64_t>& orderedIds) {
    if (!db_) return false;
    TransactionGuard tx(db_);
    if (!tx.active) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE shortcut_items SET sort_order=? WHERE id=? AND folder_id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    for (size_t i = 0; i < orderedIds.size(); ++i) {
        sqlite3_reset(st.stmt);
        sqlite3_bind_int(st.stmt, 1, static_cast<int>(i));
        sqlite3_bind_int64(st.stmt, 2, orderedIds[i]);
        sqlite3_bind_int64(st.stmt, 3, folderId);
        if (sqlite3_step(st.stmt) != SQLITE_DONE) return false;
    }
    return tx.Commit();
}

static ReminderItem ReadReminderRow(sqlite3_stmt* stmt) {
    ReminderItem r;
    r.id = sqlite3_column_int64(stmt, 0);
    r.folderId = sqlite3_column_int64(stmt, 1);
    r.text = ColWStr(stmt, 2);
    r.completed = sqlite3_column_int(stmt, 3) != 0;
    r.sortOrder = sqlite3_column_int(stmt, 4);
    r.isFloating = sqlite3_column_int(stmt, 5) != 0;
    r.floatX = sqlite3_column_int(stmt, 6);
    r.floatY = sqlite3_column_int(stmt, 7);
    r.floatW = sqlite3_column_int(stmt, 8);
    r.floatH = sqlite3_column_int(stmt, 9);
    r.noteColor = static_cast<uint32_t>(sqlite3_column_int64(stmt, 10));
    r.createdAt = ColWStr(stmt, 11);
    r.completedAt = ColWStr(stmt, 12);
    return r;
}

std::vector<ReminderItem> Storage::LoadReminders(int64_t folderId) {
    std::vector<ReminderItem> out;
    if (!db_) return out;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT id, folder_id, text, completed, sort_order, is_floating, float_x, float_y, float_w, float_h, note_color, created_at, completed_at FROM reminders WHERE folder_id=? ORDER BY sort_order ASC, id ASC;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    sqlite3_bind_int64(st.stmt, 1, folderId);
    while (sqlite3_step(st.stmt) == SQLITE_ROW) {
        out.push_back(ReadReminderRow(st.stmt));
    }
    return out;
}

std::vector<ReminderItem> Storage::LoadFloatingReminders() {
    std::vector<ReminderItem> out;
    if (!db_) return out;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT id, folder_id, text, completed, sort_order, is_floating, float_x, float_y, float_w, float_h, note_color, created_at, completed_at FROM reminders WHERE is_floating=1 ORDER BY id ASC;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    while (sqlite3_step(st.stmt) == SQLITE_ROW) {
        out.push_back(ReadReminderRow(st.stmt));
    }
    return out;
}

std::optional<ReminderItem> Storage::GetReminder(int64_t reminderId) {
    if (!db_) return std::nullopt;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT id, folder_id, text, completed, sort_order, is_floating, float_x, float_y, float_w, float_h, note_color, created_at, completed_at FROM reminders WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    sqlite3_bind_int64(st.stmt, 1, reminderId);
    if (sqlite3_step(st.stmt) == SQLITE_ROW) {
        return ReadReminderRow(st.stmt);
    }
    return std::nullopt;
}

int64_t Storage::CreateReminder(const ReminderItem& item) {
    if (!db_) return 0;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "INSERT INTO reminders(folder_id, text, completed, sort_order, is_floating, float_x, float_y, float_w, float_h, note_color, created_at, completed_at) VALUES(?,?,?,?,?,?,?,?,?,?,?,?);", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return 0;
    }
    sqlite3_bind_int64(st.stmt, 1, item.folderId);
    BindWStr(st.stmt, 2, item.text);
    sqlite3_bind_int(st.stmt, 3, item.completed ? 1 : 0);
    sqlite3_bind_int(st.stmt, 4, item.sortOrder);
    sqlite3_bind_int(st.stmt, 5, item.isFloating ? 1 : 0);
    sqlite3_bind_int(st.stmt, 6, item.floatX);
    sqlite3_bind_int(st.stmt, 7, item.floatY);
    sqlite3_bind_int(st.stmt, 8, item.floatW);
    sqlite3_bind_int(st.stmt, 9, item.floatH);
    sqlite3_bind_int64(st.stmt, 10, item.noteColor);
    BindWStr(st.stmt, 11, item.createdAt.empty() ? CurrentTimestampIso() : item.createdAt);
    BindWStr(st.stmt, 12, item.completedAt);
    if (sqlite3_step(st.stmt) != SQLITE_DONE) return 0;
    return sqlite3_last_insert_rowid(db_);
}

bool Storage::UpdateReminder(const ReminderItem& item) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE reminders SET folder_id=?, text=?, completed=?, sort_order=?, is_floating=?, float_x=?, float_y=?, float_w=?, float_h=?, note_color=?, completed_at=? WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int64(st.stmt, 1, item.folderId);
    BindWStr(st.stmt, 2, item.text);
    sqlite3_bind_int(st.stmt, 3, item.completed ? 1 : 0);
    sqlite3_bind_int(st.stmt, 4, item.sortOrder);
    sqlite3_bind_int(st.stmt, 5, item.isFloating ? 1 : 0);
    sqlite3_bind_int(st.stmt, 6, item.floatX);
    sqlite3_bind_int(st.stmt, 7, item.floatY);
    sqlite3_bind_int(st.stmt, 8, item.floatW);
    sqlite3_bind_int(st.stmt, 9, item.floatH);
    sqlite3_bind_int64(st.stmt, 10, item.noteColor);
    BindWStr(st.stmt, 11, item.completedAt);
    sqlite3_bind_int64(st.stmt, 12, item.id);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

bool Storage::DeleteReminder(int64_t reminderId) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "DELETE FROM reminders WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st.stmt, 1, reminderId);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

bool Storage::ReorderReminders(int64_t folderId, const std::vector<int64_t>& orderedIds) {
    if (!db_) return false;
    TransactionGuard tx(db_);
    if (!tx.active) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE reminders SET sort_order=? WHERE id=? AND folder_id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    for (size_t i = 0; i < orderedIds.size(); ++i) {
        sqlite3_reset(st.stmt);
        sqlite3_bind_int(st.stmt, 1, static_cast<int>(i));
        sqlite3_bind_int64(st.stmt, 2, orderedIds[i]);
        sqlite3_bind_int64(st.stmt, 3, folderId);
        if (sqlite3_step(st.stmt) != SQLITE_DONE) return false;
    }
    return tx.Commit();
}

static AppointmentItem ReadAppointmentRow(sqlite3_stmt* stmt) {
    AppointmentItem a;
    a.id = sqlite3_column_int64(stmt, 0);
    a.folderId = sqlite3_column_int64(stmt, 1);
    a.dateIso = ColWStr(stmt, 2);
    a.startMinutes = sqlite3_column_int(stmt, 3);
    a.durationMinutes = sqlite3_column_int(stmt, 4);
    a.title = ColWStr(stmt, 5);
    a.notes = ColWStr(stmt, 6);
    a.color = static_cast<uint32_t>(sqlite3_column_int64(stmt, 7));
    a.recurType = RecurrenceTypeFromString(ColWStr(stmt, 8));
    a.recurInterval = std::max(1, sqlite3_column_int(stmt, 9));
    a.recurNth = sqlite3_column_int(stmt, 10);
    a.recurWeekday = sqlite3_column_int(stmt, 11);
    a.recurUntil = ColWStr(stmt, 12);
    a.recurExceptions = ColWStr(stmt, 13);
    return a;
}

std::optional<AppointmentItem> Storage::GetAppointment(int64_t appointmentId) {
    if (!db_) return std::nullopt;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT id, folder_id, date_iso, start_minutes, duration_minutes, title, notes, color, recur_type, recur_interval, recur_nth, recur_weekday, recur_until, recur_exceptions FROM appointments WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    sqlite3_bind_int64(st.stmt, 1, appointmentId);
    if (sqlite3_step(st.stmt) == SQLITE_ROW) {
        return ReadAppointmentRow(st.stmt);
    }
    return std::nullopt;
}

std::vector<AppointmentItem> Storage::LoadAppointmentsForDate(int64_t folderId, const std::wstring& dateIso) {
    return LoadAppointmentsInRange(folderId, dateIso, dateIso);
}

std::vector<AppointmentItem> Storage::LoadAppointmentsInRange(int64_t folderId, const std::wstring& startIso, const std::wstring& endIso) {
    std::vector<AppointmentItem> out;
    if (!db_) return out;

    StmtGuard st;
    const char* sql =
        "SELECT id, folder_id, date_iso, start_minutes, duration_minutes, title, notes, color, "
        "recur_type, recur_interval, recur_nth, recur_weekday, recur_until, recur_exceptions "
        "FROM appointments WHERE folder_id=? AND ("
        "(recur_type='none' AND date_iso>=? AND date_iso<=?) OR "
        "(recur_type!='none' AND date_iso<=? AND (recur_until='' OR recur_until>=?))"
        ");";
    if (sqlite3_prepare_v2(db_, sql, -1, &st.stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    sqlite3_bind_int64(st.stmt, 1, folderId);
    BindWStr(st.stmt, 2, startIso);
    BindWStr(st.stmt, 3, endIso);
    BindWStr(st.stmt, 4, endIso);
    BindWStr(st.stmt, 5, startIso);

    std::vector<AppointmentItem> candidates;
    while (sqlite3_step(st.stmt) == SQLITE_ROW) {
        candidates.push_back(ReadAppointmentRow(st.stmt));
    }

    int64_t spanDays = DaysBetweenIsoDates(startIso, endIso);
    if (spanDays < 0 || spanDays > 400) spanDays = 0;

    for (const auto& ap : candidates) {
        if (!ap.IsRecurring()) {
            AppointmentItem copy = ap;
            copy.occurrenceDateIso = ap.dateIso;
            out.push_back(std::move(copy));
        } else {
            for (int64_t d = 0; d <= spanDays; ++d) {
                std::wstring dayIso = OffsetIsoDate(startIso, static_cast<int>(d));
                if (AppointmentOccursOnDate(ap, dayIso)) {
                    AppointmentItem occ = ap;
                    occ.occurrenceDateIso = dayIso;
                    out.push_back(std::move(occ));
                }
            }
        }
    }

    std::sort(out.begin(), out.end(), [](const AppointmentItem& a, const AppointmentItem& b) {
        const auto& da = a.EffectiveDateIso();
        const auto& db = b.EffectiveDateIso();
        if (da != db) return da < db;
        if (a.startMinutes != b.startMinutes) return a.startMinutes < b.startMinutes;
        return a.id < b.id;
    });
    return out;
}

std::vector<std::wstring> Storage::LoadDatesWithAppointmentsInMonth(int64_t folderId, int year, int month) {
    std::vector<std::wstring> out;
    if (!db_) return out;
    std::wstring startIso = FormatIsoDate(year, month, 1);
    std::wstring endIso = FormatIsoDate(year, month, DaysInMonth(year, month));
    auto expanded = LoadAppointmentsInRange(folderId, startIso, endIso);
    for (const auto& ap : expanded) {
        const auto& d = ap.EffectiveDateIso();
        if (out.empty() || out.back() != d) {
            out.push_back(d);
        }
    }
    return out;
}

int64_t Storage::CreateAppointment(const AppointmentItem& item) {
    if (!db_) return 0;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "INSERT INTO appointments(folder_id, date_iso, start_minutes, duration_minutes, title, notes, color, recur_type, recur_interval, recur_nth, recur_weekday, recur_until, recur_exceptions) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?);", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return 0;
    }
    sqlite3_bind_int64(st.stmt, 1, item.folderId);
    BindWStr(st.stmt, 2, item.dateIso);
    sqlite3_bind_int(st.stmt, 3, item.startMinutes);
    sqlite3_bind_int(st.stmt, 4, item.durationMinutes);
    BindWStr(st.stmt, 5, item.title);
    BindWStr(st.stmt, 6, item.notes);
    sqlite3_bind_int64(st.stmt, 7, item.color);
    BindWStr(st.stmt, 8, RecurrenceTypeToString(item.recurType));
    sqlite3_bind_int(st.stmt, 9, std::max(1, item.recurInterval));
    sqlite3_bind_int(st.stmt, 10, item.recurNth);
    sqlite3_bind_int(st.stmt, 11, item.recurWeekday);
    BindWStr(st.stmt, 12, item.recurUntil);
    BindWStr(st.stmt, 13, item.recurExceptions);
    if (sqlite3_step(st.stmt) != SQLITE_DONE) return 0;
    return sqlite3_last_insert_rowid(db_);
}

bool Storage::UpdateAppointment(const AppointmentItem& item) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE appointments SET folder_id=?, date_iso=?, start_minutes=?, duration_minutes=?, title=?, notes=?, color=?, recur_type=?, recur_interval=?, recur_nth=?, recur_weekday=?, recur_until=?, recur_exceptions=? WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int64(st.stmt, 1, item.folderId);
    BindWStr(st.stmt, 2, item.dateIso);
    sqlite3_bind_int(st.stmt, 3, item.startMinutes);
    sqlite3_bind_int(st.stmt, 4, item.durationMinutes);
    BindWStr(st.stmt, 5, item.title);
    BindWStr(st.stmt, 6, item.notes);
    sqlite3_bind_int64(st.stmt, 7, item.color);
    BindWStr(st.stmt, 8, RecurrenceTypeToString(item.recurType));
    sqlite3_bind_int(st.stmt, 9, std::max(1, item.recurInterval));
    sqlite3_bind_int(st.stmt, 10, item.recurNth);
    sqlite3_bind_int(st.stmt, 11, item.recurWeekday);
    BindWStr(st.stmt, 12, item.recurUntil);
    BindWStr(st.stmt, 13, item.recurExceptions);
    sqlite3_bind_int64(st.stmt, 14, item.id);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

bool Storage::AddAppointmentException(int64_t appointmentId, const std::wstring& exceptionDateIso) {
    auto opt = GetAppointment(appointmentId);
    if (!opt || exceptionDateIso.empty()) return false;
    AppointmentItem ap = *opt;
    if (!ap.recurExceptions.empty()) {
        if (ap.recurExceptions.find(exceptionDateIso) != std::wstring::npos) return true;
        ap.recurExceptions += L",";
    }
    ap.recurExceptions += exceptionDateIso;
    return UpdateAppointment(ap);
}

bool Storage::DeleteAppointment(int64_t appointmentId) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "DELETE FROM appointments WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st.stmt, 1, appointmentId);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

static ContactItem ReadContactRow(sqlite3_stmt* stmt) {
    ContactItem c;
    c.id = sqlite3_column_int64(stmt, 0);
    c.folderId = sqlite3_column_int64(stmt, 1);
    c.firstName = ColWStr(stmt, 2);
    c.lastName = ColWStr(stmt, 3);
    c.company = ColWStr(stmt, 4);
    c.busAddress = ColWStr(stmt, 5);
    c.busPhone = ColWStr(stmt, 6);
    c.busEmail = ColWStr(stmt, 7);
    c.homeAddress = ColWStr(stmt, 8);
    c.homePhone = ColWStr(stmt, 9);
    c.homeEmail = ColWStr(stmt, 10);
    c.mobilePhone = ColWStr(stmt, 11);
    c.notes = ColWStr(stmt, 12);
    return c;
}

std::vector<ContactItem> Storage::LoadContacts(int64_t folderId) {
    std::vector<ContactItem> out;
    if (!db_) return out;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT id, folder_id, first_name, last_name, company, bus_address, bus_phone, bus_email, home_address, home_phone, home_email, mobile_phone, notes FROM contacts WHERE folder_id=? ORDER BY LOWER(CASE WHEN last_name != '' THEN last_name WHEN first_name != '' THEN first_name ELSE company END) ASC, LOWER(first_name) ASC;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    sqlite3_bind_int64(st.stmt, 1, folderId);
    while (sqlite3_step(st.stmt) == SQLITE_ROW) {
        out.push_back(ReadContactRow(st.stmt));
    }
    return out;
}

std::optional<ContactItem> Storage::GetContact(int64_t contactId) {
    if (!db_) return std::nullopt;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT id, folder_id, first_name, last_name, company, bus_address, bus_phone, bus_email, home_address, home_phone, home_email, mobile_phone, notes FROM contacts WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    sqlite3_bind_int64(st.stmt, 1, contactId);
    if (sqlite3_step(st.stmt) == SQLITE_ROW) {
        return ReadContactRow(st.stmt);
    }
    return std::nullopt;
}

int64_t Storage::CreateContact(const ContactItem& item) {
    if (!db_) return 0;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "INSERT INTO contacts(folder_id, first_name, last_name, company, bus_address, bus_phone, bus_email, home_address, home_phone, home_email, mobile_phone, notes) VALUES(?,?,?,?,?,?,?,?,?,?,?,?);", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return 0;
    }
    sqlite3_bind_int64(st.stmt, 1, item.folderId);
    BindWStr(st.stmt, 2, item.firstName);
    BindWStr(st.stmt, 3, item.lastName);
    BindWStr(st.stmt, 4, item.company);
    BindWStr(st.stmt, 5, item.busAddress);
    BindWStr(st.stmt, 6, item.busPhone);
    BindWStr(st.stmt, 7, item.busEmail);
    BindWStr(st.stmt, 8, item.homeAddress);
    BindWStr(st.stmt, 9, item.homePhone);
    BindWStr(st.stmt, 10, item.homeEmail);
    BindWStr(st.stmt, 11, item.mobilePhone);
    BindWStr(st.stmt, 12, item.notes);
    if (sqlite3_step(st.stmt) != SQLITE_DONE) return 0;
    return sqlite3_last_insert_rowid(db_);
}

bool Storage::UpdateContact(const ContactItem& item) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE contacts SET folder_id=?, first_name=?, last_name=?, company=?, bus_address=?, bus_phone=?, bus_email=?, home_address=?, home_phone=?, home_email=?, mobile_phone=?, notes=? WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int64(st.stmt, 1, item.folderId);
    BindWStr(st.stmt, 2, item.firstName);
    BindWStr(st.stmt, 3, item.lastName);
    BindWStr(st.stmt, 4, item.company);
    BindWStr(st.stmt, 5, item.busAddress);
    BindWStr(st.stmt, 6, item.busPhone);
    BindWStr(st.stmt, 7, item.busEmail);
    BindWStr(st.stmt, 8, item.homeAddress);
    BindWStr(st.stmt, 9, item.homePhone);
    BindWStr(st.stmt, 10, item.homeEmail);
    BindWStr(st.stmt, 11, item.mobilePhone);
    BindWStr(st.stmt, 12, item.notes);
    sqlite3_bind_int64(st.stmt, 13, item.id);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

bool Storage::DeleteContact(int64_t contactId) {
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "DELETE FROM contacts WHERE id=?;", -1, &st.stmt, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st.stmt, 1, contactId);
    return sqlite3_step(st.stmt) == SQLITE_DONE;
}

bool Storage::CreateBackupNow(std::wstring* outBackupPath) {
    if (!db_) return false;
    std::wstring targetDir = BackupDir();
    std::error_code ec;
    fs::create_directories(targetDir, ec);

    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t name[128]{};
    swprintf_s(name, L"smartcenter_%04d-%02d-%02d_%02d%02d%02d_%03d.db",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    std::wstring destPath = (fs::path(targetDir) / name).wstring();

    sqlite3* destDb = nullptr;
    if (sqlite3_open(WideToUtf8(destPath).c_str(), &destDb) != SQLITE_OK) {
        if (destDb) sqlite3_close(destDb);
        return false;
    }

    sqlite3_backup* backup = sqlite3_backup_init(destDb, "main", db_, "main");
    bool ok = false;
    if (backup) {
        int rc = sqlite3_backup_step(backup, -1);
        int fin = sqlite3_backup_finish(backup);
        ok = (rc == SQLITE_DONE && fin == SQLITE_OK);
    }
    sqlite3_close(destDb);

    if (ok) {
        SetSettingRaw("last_backup_date", TodayIsoDate());
        if (outBackupPath) *outBackupPath = destPath;
    } else {
        fs::remove(destPath, ec);
    }
    return ok;
}

bool Storage::RunAutoBackupIfDue(int retentionCount) {
    if (!db_) return false;
    std::wstring lastDate = GetSettingRaw("last_backup_date", L"");
    std::wstring today = TodayIsoDate();
    if (lastDate == today && !ListBackups().empty()) {
        return true;
    }
    bool ok = CreateBackupNow();
    if (ok) {
        PruneOldBackups(retentionCount);
    }
    return ok;
}

std::vector<BackupEntry> Storage::ListBackups() const {
    std::vector<BackupEntry> out;
    std::wstring targetDir = BackupDir();
    std::error_code ec;
    if (!fs::exists(targetDir, ec)) return out;
    for (const auto& entry : fs::directory_iterator(targetDir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        if (entry.path().extension() != L".db") continue;
        BackupEntry b;
        b.filename = entry.path().filename().wstring();
        b.fullPath = entry.path().wstring();
        b.sizeBytes = entry.file_size(ec);
        // Derive friendly timestamp from smartcenter_YYYY-MM-DD_HHMMSS...
        if (b.filename.size() >= 29 && b.filename.rfind(L"smartcenter_", 0) == 0) {
            b.timestampText = b.filename.substr(12, 10) + L" " +
                b.filename.substr(23, 2) + L":" + b.filename.substr(25, 2) + L":" + b.filename.substr(27, 2);
        } else {
            b.timestampText = b.filename;
        }
        out.push_back(std::move(b));
    }
    std::sort(out.begin(), out.end(), [](const BackupEntry& a, const BackupEntry& b) {
        return a.filename > b.filename; // newest first
    });
    return out;
}

void Storage::PruneOldBackups(int keepCount) {
    auto list = ListBackups();
    if (keepCount < 1) keepCount = 1;
    std::error_code ec;
    for (size_t i = static_cast<size_t>(keepCount); i < list.size(); ++i) {
        fs::remove(list[i].fullPath, ec);
    }
}

bool Storage::RestoreFromBackup(const std::wstring& backupPath) {
    std::error_code ec;
    if (!db_ || !fs::exists(backupPath, ec) || !fs::is_regular_file(backupPath, ec)) return false;

    // Validate the candidate backup BEFORE overwriting the live database
    sqlite3* srcDb = nullptr;
    if (sqlite3_open_v2(WideToUtf8(backupPath).c_str(), &srcDb, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        if (srcDb) sqlite3_close(srcDb);
        return false;
    }

    auto validateBackup = [](sqlite3* cand) -> bool {
        StmtGuard qc;
        if (sqlite3_prepare_v2(cand, "PRAGMA quick_check;", -1, &qc.stmt, nullptr) != SQLITE_OK) return false;
        if (sqlite3_step(qc.stmt) != SQLITE_ROW) return false;
        if (ColWStr(qc.stmt, 0) != L"ok") return false;

        StmtGuard tbl;
        if (sqlite3_prepare_v2(cand, "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name IN ('settings','drawers','folders','reminders');", -1, &tbl.stmt, nullptr) != SQLITE_OK) {
            return false;
        }
        return (sqlite3_step(tbl.stmt) == SQLITE_ROW && sqlite3_column_int(tbl.stmt, 0) == 4);
    };

    if (!validateBackup(srcDb)) {
        sqlite3_close(srcDb);
        return false;
    }

    // Take a safety snapshot of current live database first
    CreateBackupNow();

    sqlite3_backup* backup = sqlite3_backup_init(db_, "main", srcDb, "main");
    bool ok = false;
    if (backup) {
        int rc = sqlite3_backup_step(backup, -1);
        int fin = sqlite3_backup_finish(backup);
        ok = (rc == SQLITE_DONE && fin == SQLITE_OK);
    }
    sqlite3_close(srcDb);

    if (ok) {
        ExecSql("PRAGMA journal_mode=WAL;");
        ExecSql("PRAGMA foreign_keys=ON;");
        InitSchema();
    }
    return ok;
}

} // namespace sc
