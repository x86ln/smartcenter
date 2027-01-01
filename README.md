# SmartCenter

An independent native **Windows 11 (x64)** recreation of the classic 1997 **Lotus SmartCenter** filing-cabinet desktop organizer — preserving the bevels, handles, hanging folder tabs, tactile buttons, and tear-off desktop reminders of late-1990s personal software.

**No Electron. No accounts. No subscriptions. No telemetry. No internet dependency. No installer required.**  
Just a single **1.91 MB** statically linked native Win32 executable (`SmartCenter.exe`) that lives quietly along the edge of your desktop.

![SmartCenter — Classic Slate (1997) with open Programs, Reminders, Calendar, and Addresses drawers plus a floating desktop sticky note](docs/screenshots/classic-slate-hero.png)

---

## Download & Quick Start

1. Download **`SmartCenter.exe`** from the **[Releases](https://github.com/x86ln/smartcenter/releases/latest)** page.
2. Place `SmartCenter.exe` anywhere you like (for example, `Documents\SmartCenter\SmartCenter.exe` or `%LOCALAPPDATA%\Programs\SmartCenter\SmartCenter.exe`) and double-click it — **zero runtime dependencies** (statically linked MSVC runtime + embedded SQLite; imports only standard Windows OS DLLs).
3. *(Optional)* Click **SmartCenter → Cabinet Properties...** and tick **"Start SmartCenter automatically when Windows starts"** (uses a standard per-user `HKCU\...\Run` entry — no administrator rights required).

All your drawers, shortcuts, reminders, appointments, contacts, and automatic daily rolling backups are stored locally in `%APPDATA%\SmartCenter\`.

---

## Gallery

### Calendar Month Picker & Rolodex Address Cards
| Tear-Off Desk Calendar & Pop-Out Month Picker | Vertical A–Z Rolodex & Business/Home Contact Card |
| :---: | :---: |
| ![Calendar Drawer with Month Picker](docs/screenshots/calendar-month-picker.png) | ![Addresses Drawer with Contact Card](docs/screenshots/address-contact-card.png) |

### Millennium Cobalt, Chrome Pull Handles & Multi-Day Calendar (1–7 Days)
Click the classic ridged vertical bars (`||||||`) at the bottom-right of the Calendar drawer to expand from 1 day up to a full 7-day spread side-by-side:

![Millennium Cobalt finish with Chrome filing-cabinet pulls and 3-day Calendar](docs/screenshots/millennium-cobalt-3day.png)

### Executive Oak Woodgrain & Bottom Screen Anchoring
Anchor SmartCenter to either the **top** or **bottom** edge of any monitor (with optional **Auto-Hide**). Bottom-docked drawers slide upward with their traveling drawer face cleanly at the top:

![Executive Oak woodgrain cabinet anchored along the bottom opening upward](docs/screenshots/executive-oak-bottom.png)

---

## Features

- **Authentic Filing Cabinet Interface**: Sculpted 3D bevels, brushed steel or woodgrain finishes (*Classic Slate 1997*, *Millennium Cobalt*, *Warm Office Putty*, *Lotus Forest Teal*, *Executive Oak*), selectable handle styles (*Sculpted Bar*, *Chrome Filing Pull*, *Classic Flat Bevel*), traveling drawer front plates, full-height drawer mode (flush to the screen edge), sloped hanging file folder tabs, and ridged `[◄ |||] [||| ►]` carousel scroll arrows.
- **Native Desktop Docking (`SHAppBarMessage`)**: Reserves desktop work-area space cleanly along the top or bottom edge of your chosen monitor — or spans continuously across **all monitors** — recovers automatically if Explorer restarts, defers politely to fullscreen apps, and guarantees work-area cleanup on exit.
- **Shortcuts & Live Auto-Populated File Folders**: Drag and drop programs, documents, folders, or `.lnk`/`.url` shortcuts straight from Windows Explorer with real shell icons (List or Large Icons view), or link a **File Folder** directly to any directory on disk with live `ReadDirectoryChangesW` updates and optional wildcard filters.
- **Reminders & Physical Drag-Out Floating Notes**: Stacked canary-yellow checklist cards with 3D checkboxes, vertical drag-and-drop & menu/keyboard reordering, multiple folders per Reminders drawer, inline editing (`Enter` to save, `Escape` to cancel), and pastel note colors. Drag any reminder physically out of its drawer onto the desktop to pin it above other windows (`WS_EX_TOPMOST`); drag it back onto the drawer to re-dock it anytime.
- **Calendar Drawer**: White tear-off desk page card with clickable pop-out Month picker, cream legal-pad day planner with live red current-time marker, sunrise/moon hour shifting, 1–7 day multi-column expansion, and **recurring events** (Daily, Weekly on weekday, Every weekday Mon–Fri, Monthly on 1st/2nd/3rd/4th/Last weekday, Annually, and Custom every 1–33 Days/Weeks/Months/Years with optional end dates and single-occurrence deletion).
- **Address Book Drawer**: Vertical A–Z + `#` Rolodex index tab strip, live Unicode search, ruled contact list + `Add Name...`, and pop-out Business/Home Contact Cards with one-click copy and `mailto:` actions.
- **Persistent SQLite Storage & Automatic Daily Backups**: Single local SQLite 3 database (WAL mode) with automatic rolling daily snapshots via the SQLite Online Backup API, custom backup folder support, automatic File Explorer reveal on manual backup, and integrity-checked Restore from Backup.

---

## Technology

- **C++20**, pure **Win32 API** (no GUI framework)
- **Direct2D**, **DirectWrite**, and **WIC** with **Per-Monitor DPI v2** awareness
- **Microsoft WIL** (Windows Implementation Library) & **SQLite 3** amalgamation
- **CMake**, **Ninja**, and **MSVC x64** with statically linked CRT (`/MT`)

---

## Building from Source

1. Provision the toolchain on Windows 11 x64 (run once from an Administrator PowerShell prompt):
   ```powershell
   powershell -ExecutionPolicy Bypass -File .\scripts\bootstrap.ps1
   ```
2. Build Release x64 and run the native C++ test suite:
   ```powershell
   powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -RunTests
   ```
3. Executable output: `build\Release\SmartCenter.exe`

### Development & Testing Flags
- `--data-dir <path>`: Use an isolated data directory (protects user data and disables startup registry writes).
- `--dev`: Development mode (allows multiple instances, blocks startup registry writes).
- `--no-appbar`: Skip `SHAppBarMessage` desktop space reservation.
- `--no-anim`: Instant drawer open/close for deterministic visual captures.
- `--open-demo`: Open starter drawers immediately on launch.
- `--exit-after-ms <ms>`: Exit cleanly after the specified duration.
