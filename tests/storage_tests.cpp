#include "core/Storage.h"
#include "core/DirWatcher.h"
#include "core/WinUtil.h"
#include "ui/Theme.h"
#include <windows.h>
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

    db.Close();
    cleanup();
    std::cout << "ALL STORAGE AND CORE TESTS PASSED!\n";
    return 0;
}
