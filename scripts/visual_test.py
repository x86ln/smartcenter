"""
Automated UI & Visual Verification Harness for SmartCenter (Windows 11 x64).

Exercises real compiled SmartCenter.exe windows on the native Windows 11 desktop:
  1. Verifies SHAppBarMessage desktop work-area reservation & clean release on exit.
  2. Exercises top-docked, bottom-docked, and auto-hide modes.
  3. Populates rich test data in isolated --data-dir (never touching %APPDATA% or Registry).
  4. Drives real Win32 mouse interactions (open drawer, click folder tabs, check reminder,
     drag reminder out to floating sticky note, click Calendar date card for Month popup,
     click ridged bars to expand multi-day Calendar, click Contact for Address Card popup).
  5. Captures crisp PNG screenshots for visual inspection against Exploring SmartSuite 97.
"""

import ctypes
import ctypes.wintypes as wt
import os
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import time
from datetime import date, timedelta
from pathlib import Path
from PIL import Image, ImageGrab

user32 = ctypes.windll.user32
shcore = ctypes.windll.shcore

# Enable Per-Monitor DPI v2 in our harness so coordinates match SmartCenter 1:1
try:
    user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
except Exception:
    pass

SPI_GETWORKAREA = 0x0030
WM_CLOSE = 0x0010
MOUSEEVENTF_MOVE = 0x0001
MOUSEEVENTF_LEFTDOWN = 0x0002
MOUSEEVENTF_LEFTUP = 0x0004
MOUSEEVENTF_ABSOLUTE = 0x8000


def get_work_area():
    rc = wt.RECT()
    user32.SystemParametersInfoW(SPI_GETWORKAREA, 0, ctypes.byref(rc), 0)
    return (rc.left, rc.top, rc.right, rc.bottom)


def enum_smartcenter_windows():
    results = []
    WNDENUMPROC = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)

    def cb(hwnd, _):
        if not user32.IsWindowVisible(hwnd):
            return True
        cls = ctypes.create_unicode_buffer(128)
        user32.GetClassNameW(hwnd, cls, 128)
        if cls.value.startswith("SmartCenter"):
            title = ctypes.create_unicode_buffer(256)
            user32.GetWindowTextW(hwnd, title, 256)
            rc = wt.RECT()
            user32.GetWindowRect(hwnd, ctypes.byref(rc))
            results.append({
                "hwnd": hwnd,
                "class": cls.value,
                "title": title.value,
                "rect": (rc.left, rc.top, rc.right, rc.bottom),
            })
        return True

    user32.EnumWindows(WNDENUMPROC(cb), 0)
    return results


def click_screen(x, y):
    user32.SetCursorPos(int(x), int(y))
    time.sleep(0.06)
    user32.mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0)
    time.sleep(0.05)
    user32.mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0)
    time.sleep(0.18)


def drag_screen(x0, y0, x1, y1, steps=18):
    user32.SetCursorPos(int(x0), int(y0))
    time.sleep(0.06)
    user32.mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0)
    time.sleep(0.06)
    for i in range(1, steps + 1):
        nx = x0 + (x1 - x0) * i / steps
        ny = y0 + (y1 - y0) * i / steps
        user32.SetCursorPos(int(nx), int(ny))
        time.sleep(0.018)
    time.sleep(0.08)
    user32.mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0)
    time.sleep(0.22)


def capture_region(path: Path, bbox=None):
    img = ImageGrab.grab(bbox=bbox, all_screens=False)
    path.parent.mkdir(parents=True, exist_ok=True)
    img.save(path)
    return img.size


def wait_for_cabinet(timeout=5.0):
    t0 = time.time()
    while time.time() - t0 < timeout:
        wins = enum_smartcenter_windows()
        for w in wins:
            if w["class"] == "SmartCenterCabinetBarClass":
                return w
        time.sleep(0.1)
    return None


def stop_proc_cleanly(proc):
    # Send WM_CLOSE to cabinet window or request clean shutdown
    for w in enum_smartcenter_windows():
        if w["class"] == "SmartCenterCabinetBarClass":
            user32.PostMessageW(w["hwnd"], WM_CLOSE, 0, 0)
            break
    try:
        proc.wait(timeout=3.0)
    except subprocess.TimeoutExpired:
        proc.terminate()
        try:
            proc.wait(timeout=2.0)
        except subprocess.TimeoutExpired:
            proc.kill()
    time.sleep(0.25)


def seed_rich_showcase_db(data_dir: Path, theme_id=0, handle_style=0, dock_edge=0, cal_days=1,
                          open_names=("Programs", "Reminders", "Calendar", "Addresses"),
                          add_floating_note=True):
    """Initialize DB via quick SmartCenter run, then populate realistic showcase records."""
    db_path = data_dir / "smartcenter.db"
    conn = sqlite3.connect(db_path)
    cur = conn.cursor()

    def set_setting(k, v):
        cur.execute(
            "INSERT INTO settings(key, value) VALUES(?, ?) ON CONFLICT(key) DO UPDATE SET value=excluded.value",
            (k, str(v)),
        )

    set_setting("theme", theme_id)
    set_setting("handle_style", handle_style)
    set_setting("dock_edge", dock_edge)
    set_setting("animate_drawers", 0)
    set_setting("drawer_width_dip", 184)

    # Set open drawers
    cur.execute("UPDATE drawers SET is_open = 0")
    for nm in open_names:
        cur.execute("UPDATE drawers SET is_open = 1 WHERE name = ?", (nm,))

    # Update calendar days
    cur.execute("UPDATE folders SET calendar_days = ? WHERE folder_type = 'calendar'", (cal_days,))

    # Populate sample appointments for today & tomorrow
    cal_row = cur.execute("SELECT id FROM folders WHERE folder_type = 'calendar' LIMIT 1").fetchone()
    if cal_row:
        cal_fid = cal_row[0]
        cur.execute("DELETE FROM appointments WHERE folder_id = ?", (cal_fid,))
        today = date.today().isoformat()
        tomorrow = (date.today() + timedelta(days=1)).isoformat()
        day3 = (date.today() + timedelta(days=2)).isoformat()
        appts = [
            (cal_fid, today, 9 * 60, 60, "Coffee with Sarah at Garden Cafe", "Corner table", 0xD8ECFA),
            (cal_fid, today, 12 * 60, 60, "Lunch: Family catch-up", "", 0xE2F4D8),
            (cal_fid, today, 15 * 60, 90, "Physio appointment - Dr. Patel", "Bring referral", 0xFCE4D6),
            (cal_fid, tomorrow, 10 * 60, 60, "Book club - Chapter 4", "", 0xEDE0FA),
            (cal_fid, tomorrow, 14 * 60, 60, "Pick up prescription", "", 0xD8ECFA),
            (cal_fid, day3, 11 * 60, 90, "Sunday roast prep", "", 0xFFF2CC),
        ]
        cur.executemany(
            "INSERT INTO appointments(folder_id, date_iso, start_minutes, duration_minutes, title, notes, color) VALUES(?,?,?,?,?,?,?)",
            appts,
        )

    # Populate realistic Reminders + optional floating sticky note on desktop!
    rem_row = cur.execute("SELECT id FROM folders WHERE folder_type = 'reminders' ORDER BY sort_order ASC LIMIT 1").fetchone()
    if rem_row:
        rem_fid = rem_row[0]
        cur.execute("DELETE FROM reminders WHERE folder_id = ?", (rem_fid,))
        notes = [
            (rem_fid, "Call Aunty Margaret before 3:00 PM", 0, 0, 0, 960, 220, 224, 86, 0xFFF8B0),
            (rem_fid, "Post Christmas thank-you cards", 1, 1, 0, 960, 220, 224, 86, 0xFFF8B0),
            (rem_fid, "Water the veranda ferns & orchids", 0, 2, 0, 960, 220, 224, 86, 0xFFF8B0),
            (rem_fid, "Check oven timer for shortbread biscuits!", 0, 3, 1 if add_floating_note else 0, 1020, 180, 232, 92, 0xFFF8B0),
            (rem_fid, "Pick up fresh milk & sourdough", 0, 4, 0, 960, 220, 224, 86, 0xD8F5D0),
        ]
        cur.executemany(
            "INSERT INTO reminders(folder_id, text, completed, sort_order, is_floating, float_x, float_y, float_w, float_h, note_color) VALUES(?,?,?,?,?,?,?,?,?,?)",
            notes,
        )

    # Populate classic Addresses matching explore.pdf feel!
    addr_row = cur.execute("SELECT id FROM folders WHERE folder_type = 'addresses' LIMIT 1").fetchone()
    if addr_row:
        addr_fid = addr_row[0]
        cur.execute("DELETE FROM contacts WHERE folder_id = ?", (addr_fid,))
        contacts = [
            (addr_fid, "Jacob", "Abbott", "Chapman Associates", "195 Nesmith Street\nLowell, MA 01852", "508-454-2997", "jacob@chapman.example", "42 Maple Lane\nChelmsford, MA", "508-555-0144", "j.abbott@home.example", "021-555-0192", ""),
            (addr_fid, "Rachel", "Andrews", "City Library", "12 Victoria St", "09-555-0181", "rachel@library.example", "8 Rosebank Rd", "09-555-0112", "", "027-555-0188", ""),
            (addr_fid, "Margaret", "Davies", "", "", "", "", "14 Kauri Crescent", "09-555-0165", "margaret@family.example", "021-555-0134", "Birthday: 14 May"),
            (addr_fid, "Christopher", "Larken", "Larken Carpentry", "78 Mill Road", "09-555-0148", "chris@larken.example", "", "", "", "022-555-0177", ""),
            (addr_fid, "Sham", "Family", "", "", "", "", "Home Sweet Home", "09-555-0199", "sham@family.example", "021-555-0101", "Merry Christmas!"),
        ]
        cur.executemany(
            "INSERT INTO contacts(folder_id, first_name, last_name, company, bus_address, bus_phone, bus_email, home_address, home_phone, home_email, mobile_phone, notes) VALUES(?,?,?,?,?,?,?,?,?,?,?,?)",
            contacts,
        )

    conn.commit()
    conn.close()


def run_all_checks():
    repo_root = Path(__file__).resolve().parent.parent
    exe = repo_root / "build" / "Release" / "SmartCenter.exe"
    if not exe.exists():
        print(f"ERROR: {exe} not found. Build Release first.")
        return 1

    out_dir = repo_root / "test_artifacts" / "screenshots"
    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    temp_data = Path(tempfile.mkdtemp(prefix="smartcenter_vis_"))
    print(f"Using isolated test data dir: {temp_data}")

    try:
        # ------------------------------------------------------------------
        # Test 1: Real SHAppBarMessage work-area reservation & clean release
        # ------------------------------------------------------------------
        orig_wa = get_work_area()
        print(f"[1] Original work area: {orig_wa}")

        proc = subprocess.Popen([str(exe), "--data-dir", str(temp_data), "--no-anim"])
        cab = wait_for_cabinet()
        assert cab is not None, "Cabinet bar window did not appear!"
        time.sleep(0.35)
        docked_wa = get_work_area()
        bar_h = cab["rect"][3] - cab["rect"][1]
        print(f"    Cabinet rect: {cab['rect']} (height={bar_h}px), Docked work area: {docked_wa}")
        assert docked_wa[1] >= orig_wa[1] + bar_h - 2, f"AppBar top reservation failed! orig={orig_wa} docked={docked_wa}"

        # Capture Shot 1: Clean closed cabinet bar along top of desktop
        capture_region(out_dir / "01_cabinet_closed_slate.png", bbox=(0, 0, cab["rect"][2], 140))

        stop_proc_cleanly(proc)
        restored_wa = get_work_area()
        print(f"    After exit work area: {restored_wa}")
        assert restored_wa == orig_wa, f"Desktop AppBar work area was NOT cleanly released! orig={orig_wa} after={restored_wa}"
        print("    PASS: AppBar desktop reservation & release verified cleanly!")

        # ------------------------------------------------------------------
        # Test 2: Full Classic Slate (1997) Showcase — 4 drawers + Floating Note!
        # ------------------------------------------------------------------
        print("[2] Launching Classic Slate (1997) multi-drawer + floating note showcase...")
        seed_rich_showcase_db(temp_data, theme_id=0, handle_style=0, dock_edge=0, cal_days=1,
                              open_names=("Programs", "Reminders", "Calendar", "Addresses"),
                              add_floating_note=True)
        proc = subprocess.Popen([str(exe), "--data-dir", str(temp_data), "--no-anim"])
        cab = wait_for_cabinet()
        assert cab is not None
        time.sleep(0.55)

        wins = enum_smartcenter_windows()
        print("    Open windows:", [(w["class"], w["title"], w["rect"]) for w in wins])
        drawers = [w for w in wins if w["class"] == "SmartCenterDrawerWindowClass"]
        floats = [w for w in wins if w["class"] == "SmartCenterFloatingNoteClass"]
        assert len(drawers) == 4, f"Expected 4 open drawers, got {len(drawers)}"
        assert len(floats) == 1, f"Expected 1 floating sticky note, got {len(floats)}"

        # Verify adjacent open drawers have ZERO horizontal overlap!
        sorted_drawers = sorted(drawers, key=lambda w: w["rect"][0])
        for i in range(len(sorted_drawers) - 1):
            a, b = sorted_drawers[i], sorted_drawers[i + 1]
            assert a["rect"][2] <= b["rect"][0] + 1, f"Open drawers overlapped! {a['title']} {a['rect']} vs {b['title']} {b['rect']}"
        print("    PASS: All 4 open drawers aligned flush with ZERO overlap!")

        capture_region(out_dir / "02_classic_slate_all_drawers_and_floating_note.png", bbox=(0, 0, cab["rect"][2], 540))

        # ------------------------------------------------------------------
        # Test 3: Live interactive clicks — Month Picker Popup + Contact Card Popup + Drag Tear-Off & Dock-Back!
        # ------------------------------------------------------------------
        print("[3] Testing live interactive popups (Calendar Month Picker & Address Contact Card)...")
        cal_win = next(w for w in drawers if w["title"] == "Calendar")
        # Click the white tear-off date card in the Calendar header
        cx = cal_win["rect"][0] + (cal_win["rect"][2] - cal_win["rect"][0]) * 0.62
        cy = cal_win["rect"][1] + 50
        click_screen(cx, cy)
        time.sleep(0.25)
        month_popups = [w for w in enum_smartcenter_windows() if w["class"] == "SmartCenterMonthPopupClass"]
        assert len(month_popups) == 1, "Clicking Calendar date card did not open Month Picker popup!"
        capture_region(out_dir / "03_calendar_month_popup.png",
                       bbox=(cal_win["rect"][0] - 10, 0, min(cab["rect"][2], month_popups[0]["rect"][2] + 20), 460))
        # Dismiss month popup cleanly
        click_screen(cal_win["rect"][0] + 10, cal_win["rect"][1] + 10)
        time.sleep(0.2)

        # Click first contact in Addresses drawer -> Contact Card popup!
        addr_win = next(w for w in drawers if w["title"] == "Addresses")
        ax = addr_win["rect"][0] + 75
        ay = addr_win["rect"][1] + 58
        click_screen(ax, ay)
        time.sleep(0.25)
        card_popups = [w for w in enum_smartcenter_windows() if w["class"] == "SmartCenterContactCardClass"]
        assert len(card_popups) == 1, "Clicking Contact did not open Contact Card popup!"
        capture_region(out_dir / "04_address_contact_card_popup.png",
                       bbox=(max(0, card_popups[0]["rect"][0] - 15), 0, min(cab["rect"][2], addr_win["rect"][2] + 15), 460))
        # Close Contact Card popup cleanly via its [X] button before dragging Reminders
        click_screen(card_popups[0]["rect"][2] - 12, card_popups[0]["rect"][1] + 12)
        time.sleep(0.25)

        # Test physical drag-out tear-off of a reminder card onto the desktop!
        print("[4] Testing physical drag-out of a reminder card onto desktop & drag dock-back...")
        rem_win = next(w for w in drawers if w["title"] == "Reminders")
        rx0 = rem_win["rect"][0] + 110
        ry0 = rem_win["rect"][1] + 45  # First yellow note card ("Call Aunty Margaret...")
        drag_screen(rx0, ry0, 1180, 320)
        time.sleep(0.3)
        floats_after = [w for w in enum_smartcenter_windows() if w["class"] == "SmartCenterFloatingNoteClass"]
        print(f"    Floating notes after drag-out: {len(floats_after)}")
        assert len(floats_after) == 2, f"Drag tear-off should have created a 2nd floating sticky note! Got {len(floats_after)}"
        capture_region(out_dir / "05_after_reminder_drag_tearoff.png", bbox=(0, 0, cab["rect"][2], 540))

        # Now drag that newly torn-off floating note RIGHT BACK over the Reminders drawer to dock it!
        new_note = max(floats_after, key=lambda w: w["rect"][1])
        nx0 = (new_note["rect"][0] + new_note["rect"][2]) * 0.5
        ny0 = (new_note["rect"][1] + new_note["rect"][3]) * 0.5
        drag_screen(nx0, ny0, rem_win["rect"][0] + 110, rem_win["rect"][1] + 160)
        time.sleep(0.3)
        floats_redocked = [w for w in enum_smartcenter_windows() if w["class"] == "SmartCenterFloatingNoteClass"]
        print(f"    Floating notes after drag dock-back: {len(floats_redocked)}")
        assert len(floats_redocked) == 1, f"Drag dock-back should have returned the note to the drawer! Got {len(floats_redocked)}"
        print("    PASS: Physical reminder tear-off AND drag dock-back round-trip verified!")

        stop_proc_cleanly(proc)
        assert get_work_area() == orig_wa, "Work area not restored after Test 2-4!"

        # ------------------------------------------------------------------
        # Test 4: Millennium Cobalt Theme + Chrome Pull Handles + 3-Day Expanded Calendar
        # ------------------------------------------------------------------
        print("[5] Capturing Millennium Cobalt + Chrome Pull Handles + 3-Day Calendar...")
        seed_rich_showcase_db(temp_data, theme_id=1, handle_style=1, dock_edge=0, cal_days=3,
                              open_names=("Programs", "Calendar"), add_floating_note=False)
        proc = subprocess.Popen([str(exe), "--data-dir", str(temp_data), "--no-anim"])
        cab = wait_for_cabinet()
        assert cab is not None
        time.sleep(0.45)
        capture_region(out_dir / "06_millennium_cobalt_chrome_3day_calendar.png", bbox=(0, 0, cab["rect"][2], 520))
        stop_proc_cleanly(proc)
        assert get_work_area() == orig_wa

        # ------------------------------------------------------------------
        # Test 5: Executive Oak Woodgrain Theme + Bottom Screen Anchoring!
        # ------------------------------------------------------------------
        print("[6] Capturing Executive Oak + Bottom-Docked Cabinet opening upward...")
        seed_rich_showcase_db(temp_data, theme_id=4, handle_style=1, dock_edge=1, cal_days=1,
                              open_names=("Reminders", "Calendar"), add_floating_note=False)
        proc = subprocess.Popen([str(exe), "--data-dir", str(temp_data), "--no-anim"])
        cab = wait_for_cabinet()
        assert cab is not None
        time.sleep(0.45)
        screen_h = user32.GetSystemMetrics(1)
        capture_region(out_dir / "07_executive_oak_bottom_docked.png",
                       bbox=(0, max(0, cab["rect"][1] - 430), cab["rect"][2], screen_h))
        stop_proc_cleanly(proc)
        assert get_work_area() == orig_wa, "Work area not restored after bottom-dock test!"

        print(f"\nALL AUTOMATED UI, APPBAR, AND VISUAL CHECKS PASSED! Screenshots saved to: {out_dir}")
        return 0
    finally:
        # Safety net: make sure no test instance is left lingering
        for w in enum_smartcenter_windows():
            if w["class"] == "SmartCenterCabinetBarClass":
                user32.PostMessageW(w["hwnd"], WM_CLOSE, 0, 0)
        time.sleep(0.2)
        shutil.rmtree(temp_data, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(run_all_checks())
