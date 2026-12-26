# SmartCenter

An independent native Windows 11 (x64) recreation of the classic 1997 **Lotus SmartCenter** filing-cabinet desktop organizer.

No Electron. No accounts. No telemetry. No internet dependency. Small, quiet, dependable, and entirely yours.

## Features
- **Filing Cabinet Drawer Bar**: Docked horizontally to the top or bottom of your monitor using Windows `SHAppBarMessage` (with optional Auto-Hide and multi-monitor support).
- **Authentic 1997 Visual Language**: Sculpted 3D bevels, brushed/woodgrain finishes (5 classic themes), tactile drawer pull handles, open-drawer caps with `[≡]` menu controls, traveling drawer front plates, sloped hanging file folder tabs, and ridged `[◄ |||] [||| ►]` carousel scroll arrows.
- **Shortcuts & Auto-Populated File Folders**: Drag and drop programs, documents, folders, or shortcuts directly from Windows Explorer, or link a folder to any real directory on disk for live automatic updates (`ReadDirectoryChangesW`).
- **Reminders & Tear-Off Floating Sticky Notes**: Stacked yellow reminder note cards with 3D checkboxes and inline editing. Drag any note card physically out of the Reminders drawer onto your desktop to pin it above other windows (`WS_EX_TOPMOST`); drag it back into the drawer anytime to re-dock it.
- **Calendar Drawer**: Desk tear-off calendar card with clickable pop-out Month picker, cream legal-pad day schedule with red current-time marker, sunrise/moon hour shifting, and classic ridged bars (`||||||`) to expand from 1 to 7 days side-by-side.
- **Address Book Drawer**: Vertical A–Z + `#` Rolodex index tab strip, quick search, and pop-out Business/Home contact cards with one-click copy and `mailto:` links.
- **Persistent SQLite Storage & Automatic Local Backups**: Stored locally in `%APPDATA%\SmartCenter\smartcenter.db` with automatic daily rolling backups and one-click restore.

## Building from Source

1. Provision the toolchain (run once from an Administrator PowerShell prompt):
   ```powershell
   powershell -ExecutionPolicy Bypass -File .\scripts\bootstrap.ps1
   ```
2. Build Release and run unit tests:
   ```powershell
   powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -RunTests
   ```
3. Executable output: `build\Release\SmartCenter.exe`

## Development & Testing Flags
- `--data-dir <path>`: Use an isolated data directory (protects user data and disables startup registry writes).
- `--dev`: Development mode (allows multiple instances, blocks startup registry modifications).
- `--no-appbar`: Skip system `SHAppBarMessage` desktop space reservation.
- `--no-anim`: Instant drawer open/close for deterministic visual captures.
- `--open-demo`: Open default drawers immediately on launch.
- `--exit-after-ms <ms>`: Exit cleanly after the specified duration.
