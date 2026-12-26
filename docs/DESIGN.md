# SmartCenter — Architectural & Visual Design Specification

## Reference Material
- Primary reference: *Exploring SmartSuite 97* (`docs/reference/explore.pdf`), Chapter 3 (pp. 3-2 to 3-4), Chapter 6 (*Using SmartCenter*, pp. 6-1 to 6-10), and Chapter 9 (pp. 9-8 to 9-10).
- Color reference: Lotus SmartCenter 9.8 desktop capture showing top cabinet strip, open drawers with bottom-traveling drawer faces, stacked jewel-toned hanging file folders, and yellow ruled Calendar pad.

## Core Principles
1. **Faithful 1997 Filing Cabinet Aesthetic**: Sculpted 3D bevels, recessed drawer cavities, bottom-traveling drawer handle fronts, sloped hanging file folder tabs, tactile square checkboxes, tear-off yellow reminder cards, desk flip-calendar block, and vertical A–Z Rolodex index tabs.
2. **Native, Quiet, Dependable**: Pure C++20 + Win32 + Direct2D + DirectWrite + WIC + WIL + SQLite3. Statically linked MSVC runtime (`/MT`). Zero telemetry, zero network requirements, zero Electron/webviews.
3. **Desktop Safety**: Per-Monitor DPI v2 aware; `SHAppBarMessage` desktop reservation managed by an RAII guard with cleanup on destroy, normal exit, and fatal signals; development runs (`--dev` / `--data-dir`) never alter user data or Windows startup registry entries.

## Visual Architecture

### Cabinet Bar (`CabinetWindow`)
- Docked horizontally along the top (default) or bottom edge of the selected monitor.
- Height: 28 DIPs (DPI-scaled).
- Left command button: Classic jet-black/charcoal 3D raised button with 3-bar emblem and customizable label (`SmartCenter` default; opens Cabinet menu: `Cabinet Properties...`, `New Drawer...`, `Backup Data Now`, `About SmartCenter...`, `Exit`).
- Uniform drawer fronts (`176 DIPs` default width) with metallic/textured gradient bevels, left label with 1px drop shadow, subtle sculpted handle pull, and crisp 16×16 drawer icon on the right.
- When a drawer is open, its bar slot transforms into a recessed grey drawer header cap featuring a `[≡]` menu button on the left and width/close micro-buttons on the right, while the drawer's actual front plate travels to the far end of the open drawer (bottom when top-docked, top when bottom-docked).
- Far right: Authentic pair of ridged carousel scroll arrows `[◄ |||]` and `[||| ►]` for sliding drawers horizontally when more drawers exist than fit on screen.
- Five selectable 90s cabinet finishes (`Classic Slate`, `Millennium Cobalt`, `Warm Putty`, `Forest Sage`, `Burled Oak`) and three handle styles (`Sculpted Bar`, `Chrome Pull`, `Classic Bevel`).

### Open Drawers (`DrawerWindow`)
- Multiple drawers may remain open simultaneously, positioned flush against the cabinet bar.
- Smooth ~120ms vertical slide animation (disableable in settings or via `--no-anim`).
- Inside each drawer: 4 DIPs beveled cabinet walls, stacked sloped hanging file folders above and below the active folder's content area, and a resizable bottom/side edge.
- Five folder types supported in any drawer:
  1. **Shortcuts (`shortcuts`)**: Manual shortcuts to apps, documents, folders, and URLs via Explorer drag-and-drop (`IDropTarget` + `WM_DROPFILES`), real shell icons, Large Icons or List view, double-click (or single-click option) launch.
  2. **File Folder (`file_folder`)**: Automatically populated from a live Windows directory with `ReadDirectoryChangesW` live updates and optional filename filter.
  3. **Reminders (`reminders`)**: Dark recessed cabinet well holding stacked yellow note cards (1px border, 2px drop shadow, 3D checkbox, inline add/edit). Dragging any card outside the drawer physically tears it off into a persistent `WS_EX_TOPMOST` floating sticky note window (`FloatingNoteWindow`) that can be dragged anywhere, edited, checked off, recolored, or dragged back into the drawer.
  4. **Calendar (`calendar`)**: Teal desk header with sunrise (earlier hours) button, clickable white tear-off desk calendar page block (Day / red Date / Month) opening a pop-out Month picker, cream legal-pad day schedule with hour/half-hour lines, red current-time indicator, clickable appointment slots, moon (later hours) button, and ridged vertical bars (`||||||`) expanding the view from 1 to 7 days side-by-side.
  5. **Addresses (`addresses`)**: Vertical A–Z + `#` beveled Rolodex tab strip along the left edge, ruled contact list + `Add Name...` action, search filter, and clicking a contact opens the classic pop-out Address Card with `Business` / `Home` bottom tabs, Edit pencil, Close `×`, Copy Address, Phone, and Email actions.

## Persistence & Backups (`Storage`)
- SQLite 3 database in WAL mode (`%APPDATA%\SmartCenter\smartcenter.db`, overridable via `--data-dir`).
- Automatic daily rolling backups via SQLite Online Backup API into `<data-dir>\backups\` (retaining the 14 most recent backups), plus manual Backup Now and Restore from Backup in Cabinet Properties.
