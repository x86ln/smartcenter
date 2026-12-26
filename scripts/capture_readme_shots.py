"""
Captures spotless, privacy-safe showcase screenshots of SmartCenter for README.md
against a classic 1997 Windows desktop teal (#008080) backdrop window (without
modifying the user's real wallpaper or exposing any background windows).
"""

import ctypes
import ctypes.wintypes as wt
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path
from PIL import ImageGrab

# Reuse helper functions from visual_test.py
sys.path.insert(0, str(Path(__file__).resolve().parent))
import visual_test as vt

user32 = ctypes.windll.user32
gdi32 = ctypes.windll.gdi32
kernel32 = ctypes.windll.kernel32
user32.DefWindowProcW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
user32.DefWindowProcW.restype = ctypes.c_ssize_t
user32.SetWindowPos.argtypes = [wt.HWND, wt.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wt.UINT]
user32.SetWindowPos.restype = wt.BOOL
WS_EX_TOPMOST = 0x00000008

WS_POPUP = 0x80000000
WS_VISIBLE = 0x10000000
WS_EX_TOOLWINDOW = 0x00000080
WS_EX_NOACTIVATE = 0x08000000
WM_PAINT = 0x000F
WM_DESTROY = 0x0002
WM_CLOSE = 0x0010
HWND_TOP = 0
HWND_TOPMOST = -1
SWP_NOMOVE = 0x0002
SWP_NOSIZE = 0x0001
SWP_NOACTIVATE = 0x0010
SWP_SHOWWINDOW = 0x0040


class WNDCLASSEXW(ctypes.Structure):
    _fields_ = [
        ("cbSize", wt.UINT),
        ("style", wt.UINT),
        ("lpfnWndProc", ctypes.WINFUNCTYPE(ctypes.c_ssize_t, wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM)),
        ("cbClsExtra", ctypes.c_int),
        ("cbWndExtra", ctypes.c_int),
        ("hInstance", wt.HINSTANCE),
        ("hIcon", wt.HICON),
        ("hCursor", wt.HANDLE),
        ("hbrBackground", wt.HBRUSH),
        ("lpszMenuName", wt.LPCWSTR),
        ("lpszClassName", wt.LPCWSTR),
        ("hIconSm", wt.HICON),
    ]


class TealBackdrop:
    """Classic Windows 95/97 #008080 desktop teal backdrop sitting behind SmartCenter."""
    def __init__(self, width, height):
        self.width = width
        self.height = height
        self.hwnd = None
        self.ready = threading.Event()
        self.thread = threading.Thread(target=self._run, daemon=True)
        self._wndproc_ref = None

    def start(self):
        self.thread.start()
        self.ready.wait(timeout=3.0)
        time.sleep(0.15)

    def stop(self):
        if self.hwnd:
            user32.PostMessageW(self.hwnd, WM_CLOSE, 0, 0)
        self.thread.join(timeout=2.0)

    def _run(self):
        hinst = kernel32.GetModuleHandleW(None)
        # Classic Windows 95/97 desktop teal: COLORREF is 0x00BBGGRR -> RGB(0, 128, 128) = 0x00808000
        brush = gdi32.CreateSolidBrush(0x00808000)

        WNDPROC = ctypes.WINFUNCTYPE(ctypes.c_ssize_t, wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM)

        def wndproc(hwnd, msg, wp, lp):
            if msg == WM_DESTROY:
                user32.PostQuitMessage(0)
                return 0
            return user32.DefWindowProcW(hwnd, msg, wp, lp)

        self._wndproc_ref = WNDPROC(wndproc)
        cls_name = f"SmartCenterBackdrop_{time.time_ns()}"
        wc = WNDCLASSEXW()
        wc.cbSize = ctypes.sizeof(WNDCLASSEXW)
        wc.lpfnWndProc = self._wndproc_ref
        wc.hInstance = hinst
        wc.hbrBackground = brush
        wc.lpszClassName = cls_name
        user32.RegisterClassExW(ctypes.byref(wc))

        # Normal non-topmost backdrop (1px inside work area so Windows never treats it as fullscreen):
        # sits cleanly above regular desktop apps while ALL WS_EX_TOPMOST SmartCenter windows float above it!
        self.hwnd = user32.CreateWindowExW(
            WS_EX_TOOLWINDOW,
            cls_name,
            "Backdrop",
            WS_POPUP | WS_VISIBLE,
            0, 0, self.width, self.height - 48,
            None, None, hinst, None,
        )
        user32.ShowWindow(self.hwnd, 5)
        user32.SetForegroundWindow(self.hwnd)
        self.ready.set()

        msg = wt.MSG()
        while user32.GetMessageW(ctypes.byref(msg), None, 0, 0) > 0:
            user32.TranslateMessage(ctypes.byref(msg))
            user32.DispatchMessageW(ctypes.byref(msg))

        gdi32.DeleteObject(brush)


def raise_smartcenter_above(backdrop_hwnd):
    # Bring non-topmost teal backdrop in front of regular windows (IDE/Explorer);
    # SmartCenter's WS_EX_TOPMOST cabinet, drawers, popups, and notes stay cleanly on top!
    user32.SetWindowPos(backdrop_hwnd, ctypes.c_void_p(0), 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW)
    time.sleep(0.15)


def sanitize_demo_contacts(data_dir: Path):
    """Ensure public README screenshots use purely fictional sample names."""
    import sqlite3
    conn = sqlite3.connect(data_dir / "smartcenter.db")
    conn.execute("UPDATE contacts SET first_name='Eleanor', last_name='Vance', home_email='eleanor@family.example', notes='' WHERE first_name='Sham'")
    conn.commit()
    conn.close()


def main():
    repo_root = Path(__file__).resolve().parent.parent
    exe = repo_root / "build" / "Release" / "SmartCenter.exe"
    out_dir = repo_root / "docs" / "screenshots"
    out_dir.mkdir(parents=True, exist_ok=True)

    screen_w = user32.GetSystemMetrics(0)
    screen_h = user32.GetSystemMetrics(1)
    orig_wa = vt.get_work_area()
    temp_data = Path(tempfile.mkdtemp(prefix="smartcenter_docs_"))

    backdrop = TealBackdrop(screen_w, screen_h)
    backdrop.start()

    try:
        # First initialize DB schema cleanly
        p0 = subprocess.Popen([str(exe), "--data-dir", str(temp_data), "--no-anim", "--no-appbar"])
        assert vt.wait_for_cabinet() is not None
        time.sleep(0.25)
        vt.stop_proc_cleanly(p0)

        # 1. Hero Shot: Classic Slate (1997) with 4 open drawers + floating sticky note
        vt.seed_rich_showcase_db(temp_data, theme_id=0, handle_style=0, dock_edge=0, cal_days=1,
                                 open_names=("Programs", "Reminders", "Calendar", "Addresses"),
                                 add_floating_note=True)
        sanitize_demo_contacts(temp_data)
        proc = subprocess.Popen([str(exe), "--data-dir", str(temp_data), "--no-anim", "--no-appbar"])
        cab = vt.wait_for_cabinet()
        assert cab is not None
        time.sleep(0.45)
        raise_smartcenter_above(backdrop.hwnd)
        wins = vt.enum_smartcenter_windows()
        drawers = [w for w in wins if w["class"] == "SmartCenterDrawerWindowClass"]

        # Move cursor out of the way to bottom-right corner
        user32.SetCursorPos(screen_w - 4, screen_h - 4)
        time.sleep(0.1)
        vt.capture_region(out_dir / "classic-slate-hero.png", bbox=(0, 0, min(screen_w, 1360), 460))

        # 2. Calendar Month Picker popup
        cal_win = next(w for w in drawers if w["title"] == "Calendar")
        cx = cal_win["rect"][0] + (cal_win["rect"][2] - cal_win["rect"][0]) * 0.62
        cy = cal_win["rect"][1] + 50
        vt.click_screen(cx, cy)
        time.sleep(0.25)
        month_popups = [w for w in vt.enum_smartcenter_windows() if w["class"] == "SmartCenterMonthPopupClass"]
        assert len(month_popups) == 1
        user32.SetCursorPos(screen_w - 4, screen_h - 4)
        time.sleep(0.08)
        vt.capture_region(out_dir / "calendar-month-picker.png",
                          bbox=(cal_win["rect"][0] - 12, 0, min(screen_w, month_popups[0]["rect"][2] + 18), 445))
        vt.click_screen(cal_win["rect"][0] + 10, cal_win["rect"][1] + 10)
        time.sleep(0.2)

        # 3. Addresses Contact Card popup
        addr_win = next(w for w in drawers if w["title"] == "Addresses")
        vt.click_screen(addr_win["rect"][0] + 75, addr_win["rect"][1] + 58)
        time.sleep(0.25)
        card_popups = [w for w in vt.enum_smartcenter_windows() if w["class"] == "SmartCenterContactCardClass"]
        assert len(card_popups) == 1
        user32.SetCursorPos(screen_w - 4, screen_h - 4)
        time.sleep(0.08)
        vt.capture_region(out_dir / "address-contact-card.png",
                          bbox=(max(0, card_popups[0]["rect"][0] - 14), 0, min(screen_w, addr_win["rect"][2] + 14), 445))
        vt.stop_proc_cleanly(proc)

        # 4. Millennium Cobalt + Chrome Pull Handles + 3-Day Expanded Calendar
        backdrop.stop()
        backdrop = TealBackdrop(screen_w, screen_h)
        backdrop.start()
        vt.seed_rich_showcase_db(temp_data, theme_id=1, handle_style=1, dock_edge=0, cal_days=3,
                                 open_names=("Programs", "Calendar"), add_floating_note=True)
        proc = subprocess.Popen([str(exe), "--data-dir", str(temp_data), "--no-anim", "--no-appbar"])
        cab = vt.wait_for_cabinet()
        assert cab is not None
        time.sleep(0.45)
        user32.SetCursorPos(screen_w - 4, screen_h - 4)
        time.sleep(0.08)
        vt.capture_region(out_dir / "millennium-cobalt-3day.png", bbox=(0, 0, min(screen_w, 1360), 460))
        vt.stop_proc_cleanly(proc)

        # 5. Executive Oak Woodgrain Bottom-Docked opening upward
        backdrop.stop()
        backdrop = TealBackdrop(screen_w, screen_h)
        backdrop.start()
        vt.seed_rich_showcase_db(temp_data, theme_id=4, handle_style=1, dock_edge=1, cal_days=1,
                                 open_names=("Reminders", "Calendar"), add_floating_note=False)
        proc = subprocess.Popen([str(exe), "--data-dir", str(temp_data), "--no-anim", "--no-appbar"])
        cab = vt.wait_for_cabinet()
        assert cab is not None
        time.sleep(0.45)
        user32.SetCursorPos(screen_w - 4, 4)
        time.sleep(0.08)
        # Crop cleanly above taskbar (pure teal backdrop + bottom-docked oak bar + upward drawers)
        vt.capture_region(out_dir / "executive-oak-bottom.png",
                          bbox=(0, max(0, cab["rect"][1] - 425), min(screen_w, 1180), cab["rect"][3] + 2))
        vt.stop_proc_cleanly(proc)

        assert vt.get_work_area() == orig_wa, "Work area not restored!"
        print(f"Captured spotless README screenshots in {out_dir}")
        return 0
    finally:
        backdrop.stop()
        shutil.rmtree(temp_data, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
