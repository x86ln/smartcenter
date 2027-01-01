#include "core/Storage.h"
#include "core/DirWatcher.h"
#include "core/WinUtil.h"
#include "ui/Theme.h"
#include <sqlite3.h>
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cassert>

namespace fs = std::filesystem;

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "FAIL at line " << __LINE__ << ": " #cond << "\n"; \
        return 1; \
    } \
} while (0)

int main() {
    fs::path tempRoot = fs::temp_directory_path() / L"smartcenter_unit_tests";
    std::error_code ec;
    fs::remove_all(tempRoot, ec);
    fs::create_directories(tempRoot, ec);

    auto cleanup = [&]() { fs::remove_all(tempRoot, ec); };

    // 1. Date helpers (including invalid date rejection and pre-1970 dates)
    {
        CHECK(sc::FormatIsoDate(1997, 9, 21) == L"1997-09-21");
        int y = 0, m = 0, d = 0;
        CHECK(sc::ParseIsoDate(L"1997-09-21", y, m, d) && y == 1997 && m == 9 && d == 21);
        CHECK(!sc::ParseIsoDate(L"2026-02-31", y, m, d)); // Invalid day in Feb rejected
        CHECK(!sc::ParseIsoDate(L"2025-02-29", y, m, d)); // Non-leap year Feb 29 rejected
        CHECK(sc::ParseIsoDate(L"2024-02-29", y, m, d));  // Leap year Feb 29 accepted
        CHECK(sc::OffsetIsoDate(L"2026-12-31", 1) == L"2027-01-01");
        CHECK(sc::OffsetIsoDate(L"2026-01-01", -1) == L"2025-12-31");
        CHECK(sc::OffsetIsoDate(L"1955-06-15", 10) == L"1955-06-25"); // Pre-1970 works cleanly
        CHECK(sc::DayOfWeekForDate(1997, 9, 21) == 0); // Sunday Sept 21, 1997
        CHECK(sc::DaysInMonth(2024, 2) == 29);
        CHECK(sc::DaysInMonth(2026, 2) == 28);
    }

    // 2. Startup dev-mode safety guard
    {
        CHECK(!sc::SetStartupWithWindowsEnabled(true, true));
    }

    // 3. Theme palettes
    {
        auto themes = sc::GetAllThemes();
        CHECK(themes.size() == 5);
        CHECK(sc::GetFolderTabColors().size() >= 10);
        CHECK(sc::GetNotePastelColors().size() >= 5);
    }

    // 4. Storage open, default seeding, settings persistence
    sc::Storage db;
    CHECK(db.Open(tempRoot.wstring()));

    auto drawers = db.LoadDrawers();
    CHECK(drawers.size() == 6); // Programs, Reminders, Calendar, Addresses, My Files, Web Links

    sc::CabinetSettings s = db.LoadSettings();
    CHECK(s.dockEdge == sc::DockEdge::Top);
    s.dockEdge = sc::DockEdge::Bottom;
    s.theme = sc::ThemeId::MillenniumCobalt;
    s.handleStyle = sc::HandleStyle::ChromePull;
    s.autoHide = true;
    CHECK(db.SaveSettings(s));

    sc::CabinetSettings s2 = db.LoadSettings();
    CHECK(s2.dockEdge == sc::DockEdge::Bottom);
    CHECK(s2.theme == sc::ThemeId::MillenniumCobalt);
    CHECK(s2.handleStyle == sc::HandleStyle::ChromePull);
    CHECK(s2.autoHide == true);

    // 5. Drawer + Folder + Shortcuts CRUD
    sc::DrawerModel customD;
    customD.name = L"Recipes";
    customD.iconId = L"star";
    customD.sortOrder = 99;
    int64_t dId = db.CreateDrawer(customD);
    CHECK(dId > 0);

    sc::FolderModel f;
    f.drawerId = dId;
    f.name = L"Baking";
    f.type = sc::FolderType::Shortcuts;
    f.tabColor = 0xA62639;
    int64_t fId = db.CreateFolder(f);
    CHECK(fId > 0);

    sc::ShortcutItem si;
    si.folderId = fId;
    si.title = L"Scone Recipe";
    si.targetPath = L"C:\\Recipes\\scones.txt";
    int64_t siId = db.CreateShortcut(si);
    CHECK(siId > 0);
    CHECK(db.LoadShortcuts(fId).size() == 1);

    // 6. Reminders + Floating state persistence
    sc::FolderModel fRem;
    fRem.drawerId = dId;
    fRem.name = L"Kitchen List";
    fRem.type = sc::FolderType::Reminders;
    int64_t fRemId = db.CreateFolder(fRem);
    CHECK(fRemId > 0);

    sc::ReminderItem ri;
    ri.folderId = fRemId;
    ri.text = L"Buy cinnamon and butter";
    ri.isFloating = true;
    ri.floatX = 333;
    ri.floatY = 222;
    int64_t rId = db.CreateReminder(ri);
    CHECK(rId > 0);

    auto floating = db.LoadFloatingReminders();
    CHECK(floating.size() == 1);
    CHECK(floating[0].floatX == 333 && floating[0].floatY == 222);

    floating[0].completed = true;
    floating[0].isFloating = false;
    CHECK(db.UpdateReminder(floating[0]));
    CHECK(db.LoadFloatingReminders().empty());

    // 7. Calendar Appointments CRUD
    sc::FolderModel fCal;
    fCal.drawerId = dId;
    fCal.name = L"Family Calendar";
    fCal.type = sc::FolderType::Calendar;
    fCal.calendarDays = 3;
    int64_t fCalId = db.CreateFolder(fCal);
    CHECK(fCalId > 0);

    sc::AppointmentItem ap;
    ap.folderId = fCalId;
    ap.dateIso = L"2026-12-26";
    ap.startMinutes = 14 * 60;
    ap.durationMinutes = 90;
    ap.title = L"Boxing Day Lunch";
    int64_t apId = db.CreateAppointment(ap);
    CHECK(apId > 0);
    auto appts = db.LoadAppointmentsInRange(fCalId, L"2026-12-25", L"2026-12-27");
    CHECK(appts.size() == 1 && appts[0].title == L"Boxing Day Lunch");

    // 8. Contacts CRUD + IndexLetter
    sc::FolderModel fAddr;
    fAddr.drawerId = dId;
    fAddr.name = L"Family";
    fAddr.type = sc::FolderType::Addresses;
    int64_t fAddrId = db.CreateFolder(fAddr);
    CHECK(fAddrId > 0);

    sc::ContactItem c;
    c.folderId = fAddrId;
    c.firstName = L"Jacob";
    c.lastName = L"Abbott";
    c.company = L"Chapman Associates";
    c.busPhone = L"508-454-2997";
    int64_t cId = db.CreateContact(c);
    CHECK(cId > 0);
    auto contacts = db.LoadContacts(fAddrId);
    CHECK(contacts.size() == 1 && contacts[0].IndexLetter() == L'A');

    // 9. Online Backup & Restore
    std::wstring backupFile;
    CHECK(db.CreateBackupNow(&backupFile));
    CHECK(fs::exists(backupFile));

    // Delete the custom drawer, verify cascade delete, then restore from backup!
    CHECK(db.DeleteDrawer(dId));
    CHECK(db.LoadDrawers().size() == 6);
    CHECK(db.LoadContacts(fAddrId).empty());

    CHECK(db.RestoreFromBackup(backupFile));
    CHECK(db.LoadDrawers().size() == 7);
    CHECK(db.LoadContacts(fAddrId).size() == 1);

    // 10. Unicode UTF-8 / UTF-16 round-trip & corrupt backup rejection
    {
        sc::ReminderItem uni;
        uni.folderId = fRemId;
        uni.text = L"Caf\u00e9 cr\u00e8me & M\u0101ori bread \u2014 3\u00b0C";
        int64_t uniId = db.CreateReminder(uni);
        CHECK(uniId > 0);
        auto loaded = db.GetReminder(uniId);
        CHECK(loaded.has_value() && loaded->text == uni.text);

        fs::path corruptPath = tempRoot / L"corrupt.db";
        {
            std::ofstream ofs(corruptPath, std::ios::binary);
            ofs << "NOT A VALID SQLITE DATABASE";
        }
        CHECK(!db.RestoreFromBackup(corruptPath.wstring()));
        // Live database must remain completely intact after rejected restore
        CHECK(db.LoadDrawers().size() == 7);
    }

    // 11. DirWatcher rapid start/stop stress test (async overlapped I/O safety)
    {
        fs::path watchDir = tempRoot / L"watch_me";
        fs::create_directories(watchDir, ec);
        HWND dummyHwnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 1, 1, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
        CHECK(dummyHwnd != nullptr);
        for (int i = 0; i < 8; ++i) {
            sc::DirWatcher watcher;
            CHECK(watcher.Start(watchDir.wstring(), dummyHwnd, WM_APP + 1));
            watcher.Stop();
        }
        DestroyWindow(dummyHwnd);
    }

    // 12. v1.1.0: Reminder reordering, GetFolderItemCount, fullHeight, span-all & custom backup dir
    {
        // Create fresh Reminders folder and verify GetFolderItemCount == 0 when empty
        sc::FolderModel emptyRem;
        emptyRem.drawerId = dId;
        emptyRem.name = L"Shopping";
        emptyRem.type = sc::FolderType::Reminders;
        int64_t shopFId = db.CreateFolder(emptyRem);
        CHECK(shopFId > 0);
        CHECK(db.GetFolderItemCount(shopFId) == 0);

        sc::ReminderItem r1; r1.folderId = shopFId; r1.text = L"First";  r1.sortOrder = 0;
        sc::ReminderItem r2; r2.folderId = shopFId; r2.text = L"Second"; r2.sortOrder = 1;
        sc::ReminderItem r3; r3.folderId = shopFId; r3.text = L"Third";  r3.sortOrder = 2;
        int64_t id1 = db.CreateReminder(r1);
        int64_t id2 = db.CreateReminder(r2);
        int64_t id3 = db.CreateReminder(r3);
        CHECK(db.GetFolderItemCount(shopFId) == 3);

        CHECK(db.ReorderReminders(shopFId, { id3, id1, id2 }));
        auto reordered = db.LoadReminders(shopFId);
        CHECK(reordered.size() == 3);
        CHECK(reordered[0].id == id3 && reordered[1].id == id1 && reordered[2].id == id2);

        // Drawer fullHeight + CabinetSettings defaultFullHeight + kMonitorSpanAll + customBackupDir
        auto drws = db.LoadDrawers();
        auto itD = std::find_if(drws.begin(), drws.end(), [&](const sc::DrawerModel& dm) { return dm.id == dId; });
        CHECK(itD != drws.end());
        itD->fullHeight = true;
        CHECK(db.UpdateDrawer(*itD));
        auto drws2 = db.LoadDrawers();
        auto itD2 = std::find_if(drws2.begin(), drws2.end(), [&](const sc::DrawerModel& dm) { return dm.id == dId; });
        CHECK(itD2 != drws2.end() && itD2->fullHeight == true);

        fs::path customBackup = tempRoot / L"LindaBackups";
        sc::CabinetSettings st = db.LoadSettings();
        st.monitorDevice = sc::kMonitorSpanAll;
        st.defaultFullHeight = true;
        st.customBackupDir = customBackup.wstring();
        CHECK(db.SaveSettings(st));
        sc::CabinetSettings st2 = db.LoadSettings();
        CHECK(st2.monitorDevice == sc::kMonitorSpanAll);
        CHECK(st2.defaultFullHeight == true);
        CHECK(st2.customBackupDir == customBackup.wstring());
        CHECK(db.BackupDir() == customBackup.wstring());

        std::wstring customBackupFile;
        CHECK(db.CreateBackupNow(&customBackupFile));
        CHECK(fs::exists(customBackupFile));
        CHECK(fs::path(customBackupFile).parent_path() == customBackup);
    }

    // 13. v1.1.0: Exhaustive Calendar Recurrence Engine (every pattern Linda requested!)
    {
        sc::FolderModel fRec;
        fRec.drawerId = dId;
        fRec.name = L"Recurring Tests";
        fRec.type = sc::FolderType::Calendar;
        int64_t fRecId = db.CreateFolder(fRec);
        CHECK(fRecId > 0);

        // 13a. Daily (every 1 day) & Custom Every 33 Days
        sc::AppointmentItem daily33;
        daily33.folderId = fRecId;
        daily33.dateIso = L"2026-12-29";
        daily33.startMinutes = 9 * 60;
        daily33.title = L"Every 33 Days";
        daily33.recurType = sc::RecurrenceType::Daily;
        daily33.recurInterval = 33;
        CHECK(sc::AppointmentOccursOnDate(daily33, L"2026-12-29"));
        CHECK(!sc::AppointmentOccursOnDate(daily33, L"2026-12-30"));
        CHECK(sc::AppointmentOccursOnDate(daily33, L"2027-01-31")); // +33 days from Dec 29
        CHECK(sc::AppointmentOccursOnDate(daily33, L"2027-03-05")); // +66 days from Dec 29
        CHECK(!sc::AppointmentOccursOnDate(daily33, L"2026-11-26")); // Before start date

        // 13b. Weekly on Tuesdays (2026-12-29 is Tuesday) & Custom Every 3 Weeks
        sc::AppointmentItem weeklyTue;
        weeklyTue.folderId = fRecId;
        weeklyTue.dateIso = L"2026-12-29";
        weeklyTue.startMinutes = 10 * 60;
        weeklyTue.title = L"Tuesday Gardening";
        weeklyTue.recurType = sc::RecurrenceType::Weekly;
        weeklyTue.recurInterval = 1;
        weeklyTue.recurWeekday = 2;
        int64_t wId = db.CreateAppointment(weeklyTue);
        CHECK(wId > 0);
        auto wHits = db.LoadAppointmentsInRange(fRecId, L"2026-12-29", L"2027-01-19");
        CHECK(wHits.size() == 4);
        CHECK(wHits[0].EffectiveDateIso() == L"2026-12-29");
        CHECK(wHits[1].EffectiveDateIso() == L"2027-01-05");
        CHECK(wHits[2].EffectiveDateIso() == L"2027-01-12");
        CHECK(wHits[3].EffectiveDateIso() == L"2027-01-19");

        // Single-occurrence exception removes ONLY 2027-01-05
        CHECK(db.AddAppointmentException(wId, L"2027-01-05"));
        auto wAfterEx = db.LoadAppointmentsInRange(fRecId, L"2026-12-29", L"2027-01-19");
        CHECK(wAfterEx.size() == 3);
        CHECK(wAfterEx[0].EffectiveDateIso() == L"2026-12-29");
        CHECK(wAfterEx[1].EffectiveDateIso() == L"2027-01-12");
        CHECK(wAfterEx[2].EffectiveDateIso() == L"2027-01-19");

        // Month picker marks recurring occurrences properly
        auto janDates = db.LoadDatesWithAppointmentsInMonth(fRecId, 2027, 1);
        CHECK(janDates.size() == 3); // Jan 12, 19, 26 (Jan 5 was excluded!)

        sc::AppointmentItem every3Weeks = weeklyTue;
        every3Weeks.recurInterval = 3;
        CHECK(sc::AppointmentOccursOnDate(every3Weeks, L"2026-12-29"));
        CHECK(!sc::AppointmentOccursOnDate(every3Weeks, L"2027-01-05"));
        CHECK(!sc::AppointmentOccursOnDate(every3Weeks, L"2027-01-12"));
        CHECK(sc::AppointmentOccursOnDate(every3Weeks, L"2027-01-19"));

        // 13c. Every weekday (Mon-Fri)
        sc::AppointmentItem wkday;
        wkday.dateIso = L"2027-01-01"; // Friday
        wkday.recurType = sc::RecurrenceType::Weekdays;
        CHECK(sc::AppointmentOccursOnDate(wkday, L"2027-01-01"));  // Fri
        CHECK(!sc::AppointmentOccursOnDate(wkday, L"2027-01-02")); // Sat
        CHECK(!sc::AppointmentOccursOnDate(wkday, L"2027-01-03")); // Sun
        CHECK(sc::AppointmentOccursOnDate(wkday, L"2027-01-04"));  // Mon

        // 13d. Monthly on 1st, 2nd, 3rd, 4th, Last Tuesday
        // Dec 2026 has 5 Tuesdays: 1, 8, 15, 22, 29. Jan 2027 has 4 Tuesdays: 5, 12, 19, 26.
        sc::AppointmentItem mNth;
        mNth.dateIso = L"2026-12-01";
        mNth.recurType = sc::RecurrenceType::MonthlyNth;
        mNth.recurInterval = 1;
        mNth.recurWeekday = 2; // Tuesday

        mNth.recurNth = 1;
        CHECK(sc::AppointmentOccursOnDate(mNth, L"2026-12-01"));
        CHECK(sc::AppointmentOccursOnDate(mNth, L"2027-01-05"));
        CHECK(!sc::AppointmentOccursOnDate(mNth, L"2027-01-12"));

        mNth.recurNth = 2;
        CHECK(sc::AppointmentOccursOnDate(mNth, L"2026-12-08"));
        CHECK(sc::AppointmentOccursOnDate(mNth, L"2027-01-12"));

        mNth.recurNth = 3;
        CHECK(sc::AppointmentOccursOnDate(mNth, L"2026-12-15"));
        CHECK(sc::AppointmentOccursOnDate(mNth, L"2027-01-19"));

        mNth.recurNth = 4;
        CHECK(sc::AppointmentOccursOnDate(mNth, L"2026-12-22"));
        CHECK(sc::AppointmentOccursOnDate(mNth, L"2027-01-26"));

        mNth.recurNth = -1; // Last Tuesday!
        CHECK(!sc::AppointmentOccursOnDate(mNth, L"2026-12-22")); // 4th, NOT last in Dec 2026
        CHECK(sc::AppointmentOccursOnDate(mNth, L"2026-12-29"));  // 5th & last in Dec 2026
        CHECK(sc::AppointmentOccursOnDate(mNth, L"2027-01-26"));  // 4th & last in Jan 2027

        // 13e. Monthly (same day) with month-end clamping (Jan 31 -> Feb 28 / leap Feb 29)
        sc::AppointmentItem mDay;
        mDay.dateIso = L"2027-01-31";
        mDay.recurType = sc::RecurrenceType::MonthlyDay;
        mDay.recurInterval = 1;
        CHECK(sc::AppointmentOccursOnDate(mDay, L"2027-01-31"));
        CHECK(sc::AppointmentOccursOnDate(mDay, L"2027-02-28"));
        CHECK(sc::AppointmentOccursOnDate(mDay, L"2027-03-31"));
        CHECK(sc::AppointmentOccursOnDate(mDay, L"2028-02-29"));

        // 13f. Annually on Dec 29 + leap day Feb 29 + recurUntil cutoff
        sc::AppointmentItem ann;
        ann.dateIso = L"2026-12-29";
        ann.recurType = sc::RecurrenceType::Annually;
        ann.recurInterval = 1;
        ann.recurUntil = L"2028-12-31";
        CHECK(sc::AppointmentOccursOnDate(ann, L"2026-12-29"));
        CHECK(sc::AppointmentOccursOnDate(ann, L"2027-12-29"));
        CHECK(sc::AppointmentOccursOnDate(ann, L"2028-12-29"));
        CHECK(!sc::AppointmentOccursOnDate(ann, L"2029-12-29")); // Past recurUntil

        sc::AppointmentItem leapAnn;
        leapAnn.dateIso = L"2024-02-29";
        leapAnn.recurType = sc::RecurrenceType::Annually;
        leapAnn.recurInterval = 1;
        CHECK(sc::AppointmentOccursOnDate(leapAnn, L"2025-02-28"));
        CHECK(sc::AppointmentOccursOnDate(leapAnn, L"2028-02-29"));
    }

    // 14. v1.1.0: Non-destructive v1.0.0 -> v1.1.0 SQLite database migration test!
    {
        fs::path v1Dir = tempRoot / L"v1_migration_test";
        fs::create_directories(v1Dir, ec);
        fs::path v1DbPath = v1Dir / L"smartcenter.db";

        sqlite3* rawDb = nullptr;
        CHECK(sqlite3_open(sc::WideToUtf8(v1DbPath.wstring()).c_str(), &rawDb) == SQLITE_OK);
        const char* v1Sql = R"SQL(
            CREATE TABLE settings (key TEXT PRIMARY KEY, value TEXT NOT NULL);
            CREATE TABLE drawers (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL, icon_id TEXT NOT NULL DEFAULT 'folder',
                color_override INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL DEFAULT 0,
                is_open INTEGER NOT NULL DEFAULT 0, width_dip INTEGER NOT NULL DEFAULT 204,
                height_dip INTEGER NOT NULL DEFAULT 360, active_folder_id INTEGER NOT NULL DEFAULT 0
            );
            CREATE TABLE folders (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                drawer_id INTEGER NOT NULL REFERENCES drawers(id) ON DELETE CASCADE,
                name TEXT NOT NULL, folder_type TEXT NOT NULL DEFAULT 'shortcuts',
                tab_color INTEGER NOT NULL DEFAULT 31611, icon_id TEXT NOT NULL DEFAULT 'folder',
                sort_order INTEGER NOT NULL DEFAULT 0, view_mode TEXT NOT NULL DEFAULT 'list',
                directory_path TEXT NOT NULL DEFAULT '', file_filter TEXT NOT NULL DEFAULT '*',
                calendar_days INTEGER NOT NULL DEFAULT 1
            );
            CREATE TABLE shortcut_items (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                folder_id INTEGER NOT NULL REFERENCES folders(id) ON DELETE CASCADE,
                title TEXT NOT NULL, target_path TEXT NOT NULL, arguments TEXT NOT NULL DEFAULT '',
                working_dir TEXT NOT NULL DEFAULT '', icon_path TEXT NOT NULL DEFAULT '',
                icon_index INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL DEFAULT 0
            );
            CREATE TABLE reminders (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                folder_id INTEGER NOT NULL REFERENCES folders(id) ON DELETE CASCADE,
                text TEXT NOT NULL, completed INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL DEFAULT 0,
                is_floating INTEGER NOT NULL DEFAULT 0, float_x INTEGER NOT NULL DEFAULT 200,
                float_y INTEGER NOT NULL DEFAULT 160, float_w INTEGER NOT NULL DEFAULT 216,
                float_h INTEGER NOT NULL DEFAULT 86, note_color INTEGER NOT NULL DEFAULT 16775344,
                created_at TEXT NOT NULL DEFAULT '', completed_at TEXT NOT NULL DEFAULT ''
            );
            CREATE TABLE appointments (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                folder_id INTEGER NOT NULL REFERENCES folders(id) ON DELETE CASCADE,
                date_iso TEXT NOT NULL, start_minutes INTEGER NOT NULL DEFAULT 540,
                duration_minutes INTEGER NOT NULL DEFAULT 60, title TEXT NOT NULL,
                notes TEXT NOT NULL DEFAULT '', color INTEGER NOT NULL DEFAULT 14479099
            );
            CREATE TABLE contacts (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                folder_id INTEGER NOT NULL REFERENCES folders(id) ON DELETE CASCADE,
                first_name TEXT NOT NULL DEFAULT '', last_name TEXT NOT NULL DEFAULT '',
                company TEXT NOT NULL DEFAULT '', bus_address TEXT NOT NULL DEFAULT '',
                bus_phone TEXT NOT NULL DEFAULT '', bus_email TEXT NOT NULL DEFAULT '',
                home_address TEXT NOT NULL DEFAULT '', home_phone TEXT NOT NULL DEFAULT '',
                home_email TEXT NOT NULL DEFAULT '', mobile_phone TEXT NOT NULL DEFAULT '',
                notes TEXT NOT NULL DEFAULT ''
            );
            INSERT INTO drawers(name, icon_id) VALUES('Linda Notes', 'reminders');
            INSERT INTO folders(drawer_id, name, folder_type) VALUES(1, 'Calendar', 'calendar');
            INSERT INTO appointments(folder_id, date_iso, title) VALUES(1, '2026-12-25', 'Christmas Lunch');
            PRAGMA user_version = 1;
        )SQL";
        char* err = nullptr;
        int rc = sqlite3_exec(rawDb, v1Sql, nullptr, nullptr, &err);
        if (err) sqlite3_free(err);
        sqlite3_close(rawDb);
        CHECK(rc == SQLITE_OK);

        // Open v1 DB with v1.1.0 Storage -> must upgrade cleanly & preserve existing rows!
        sc::Storage migrated;
        CHECK(migrated.Open(v1Dir.wstring()));
        auto mDrawers = migrated.LoadDrawers();
        CHECK(mDrawers.size() == 1 && mDrawers[0].name == L"Linda Notes" && !mDrawers[0].fullHeight);
        auto mAppts = migrated.LoadAppointmentsInRange(1, L"2026-12-25", L"2026-12-25");
        CHECK(mAppts.size() == 1 && mAppts[0].title == L"Christmas Lunch" && mAppts[0].recurType == sc::RecurrenceType::None);

        // Confirm v2 columns are live and writable
        mDrawers[0].fullHeight = true;
        CHECK(migrated.UpdateDrawer(mDrawers[0]));
        mAppts[0].recurType = sc::RecurrenceType::Annually;
        CHECK(migrated.UpdateAppointment(mAppts[0]));
        auto nextYear = migrated.LoadAppointmentsInRange(1, L"2027-12-25", L"2027-12-25");
        CHECK(nextYear.size() == 1 && nextYear[0].EffectiveDateIso() == L"2027-12-25");
        migrated.Close();
    }

    db.Close();
    cleanup();
    std::cout << "ALL STORAGE AND CORE TESTS PASSED!\n";
    return 0;
}
