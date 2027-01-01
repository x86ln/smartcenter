#include "app/App.h"
#include "ui/D2DContext.h"
#include "ui/Dialogs.h"
#include "ui/RemindersView.h"
#include "core/WinUtil.h"
#include <algorithm>
#include <filesystem>

namespace sc {

AppConfig ParseCommandLine(int argc, wchar_t** argv) {
    AppConfig cfg;
    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if (arg == L"--data-dir" && i + 1 < argc) {
            cfg.dataDir = argv[++i];
            cfg.devMode = true; // Custom data-dir always protects user registry/startup settings
        } else if (arg == L"--no-appbar") {
            cfg.noAppBar = true;
        } else if (arg == L"--no-anim") {
            cfg.noAnim = true;
        } else if (arg == L"--dev") {
            cfg.devMode = true;
        } else if (arg == L"--open-demo") {
            cfg.openDemoDrawers = true;
        } else if (arg == L"--exit-after-ms" && i + 1 < argc) {
            try { cfg.exitAfterMs = std::stoi(argv[++i]); } catch (...) {}
        }
    }
    return cfg;
}

App::App(const AppConfig& config) : config_(config) {}

App::~App() {
    Shutdown();
}

bool App::Initialize() {
    if (!D2DContext::Instance().Initialize()) {
        return false;
    }
    if (!storage_.Open(config_.dataDir)) {
        return false;
    }

    settings_ = storage_.LoadSettings();
    drawers_ = storage_.LoadDrawers();

    if (settings_.autoBackup) {
        storage_.RunAutoBackupIfDue(settings_.backupRetentionDays);
    }

    cabinet_ = std::make_unique<CabinetWindow>(*this);
    if (!cabinet_->Create(config_.noAppBar)) {
        return false;
    }

    RestoreOpenDrawersAndFloatingNotes();

    if (config_.openDemoDrawers) {
        // Open up to 3 classic drawers side-by-side for visual verification!
        for (size_t i = 0; i < std::min<size_t>(3, drawers_.size()); ++i) {
            OpenDrawer(drawers_[i].id, false);
        }
    }

    return true;
}

int App::Run() {
    UINT_PTR exitTimer = 0;
    if (config_.exitAfterMs > 0 && cabinet_ && cabinet_->Hwnd()) {
        exitTimer = SetTimer(nullptr, 0, static_cast<UINT>(config_.exitAfterMs), nullptr);
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (exitTimer && msg.message == WM_TIMER && msg.wParam == exitTimer) {
            KillTimer(nullptr, exitTimer);
            exitTimer = 0;
            RequestExit();
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (exitTimer) {
        KillTimer(nullptr, exitTimer);
    }
    Shutdown();
    return static_cast<int>(msg.wParam);
}

void App::Shutdown() {
    if (shuttingDown_) return;
    shuttingDown_ = true;

    for (auto& [id, note] : floatingNotes_) {
        if (note) note->Destroy();
    }
    floatingNotes_.clear();
    retiredNotes_.clear();

    for (auto& [id, drw] : openDrawers_) {
        if (drw) drw->DestroyImmediate();
    }
    openDrawers_.clear();
    retiredDrawers_.clear();

    if (cabinet_) {
        cabinet_->Destroy();
        cabinet_.reset();
    }

    storage_.Close();
    D2DContext::Instance().Shutdown();
}

void App::RequestExit() {
    PostQuitMessage(0);
}

void App::RestoreOpenDrawersAndFloatingNotes() {
    for (const auto& d : drawers_) {
        if (d.isOpen) {
            OpenDrawer(d.id, false);
        }
    }
    auto floating = storage_.LoadFloatingReminders();
    for (const auto& r : floating) {
        auto win = std::make_unique<FloatingNoteWindow>(*this, r);
        if (win->Create(false)) {
            floatingNotes_.emplace(r.id, std::move(win));
        }
    }
}

void App::ReloadAllFromDatabase() {
    for (auto& [id, note] : floatingNotes_) {
        if (note) note->Destroy();
    }
    floatingNotes_.clear();
    for (auto& [id, drw] : openDrawers_) {
        if (drw) drw->DestroyImmediate();
    }
    openDrawers_.clear();

    settings_ = storage_.LoadSettings();
    drawers_ = storage_.LoadDrawers();
    if (cabinet_) cabinet_->ApplySettingsAndLayout();
    RestoreOpenDrawersAndFloatingNotes();
}

bool App::IsDrawerOpen(int64_t drawerId) const {
    auto it = openDrawers_.find(drawerId);
    return it != openDrawers_.end() && it->second && !it->second->IsClosing();
}

bool App::HasAnyOpenDrawer() const {
    for (const auto& [id, drw] : openDrawers_) {
        if (drw && !drw->IsClosing()) return true;
    }
    return false;
}

void App::OpenDrawer(int64_t drawerId, bool animate) {
    if (IsDrawerOpen(drawerId) || !cabinet_) return;

    DrawerModel* dm = nullptr;
    for (auto& d : drawers_) {
        if (d.id == drawerId) { dm = &d; break; }
    }
    if (!dm) return;

    cabinet_->EnsureDrawerVisible(drawerId);
    RECT slotPx{};
    if (!cabinet_->GetDrawerSlotScreenRect(drawerId, slotPx)) return;

    auto win = std::make_unique<DrawerWindow>(*this, *dm);
    if (win->Open(slotPx, settings_.dockEdge, animate && ShouldAnimate())) {
        openDrawers_[drawerId] = std::move(win);
        dm->isOpen = true;
        storage_.UpdateDrawer(*dm);
        cabinet_->RelayoutSlots();
    }
}

void App::CloseDrawer(int64_t drawerId, bool animate) {
    auto it = openDrawers_.find(drawerId);
    if (it == openDrawers_.end() || !it->second) return;

    for (auto& d : drawers_) {
        if (d.id == drawerId) {
            d.isOpen = false;
            storage_.UpdateDrawer(d);
            break;
        }
    }
    it->second->Close(animate && ShouldAnimate());
    if (cabinet_) cabinet_->Invalidate();
}

void App::ToggleDrawerOpen(int64_t drawerId) {
    if (IsDrawerOpen(drawerId)) CloseDrawer(drawerId, true);
    else OpenDrawer(drawerId, true);
}

void App::CloseAllDrawers() {
    std::vector<int64_t> ids;
    for (const auto& [id, drw] : openDrawers_) ids.push_back(id);
    for (int64_t id : ids) CloseDrawer(id, false);
}

void App::ScheduleDeferredCleanup() {
    if (cabinet_ && cabinet_->Hwnd() && IsWindow(cabinet_->Hwnd())) {
        PostMessageW(cabinet_->Hwnd(), CabinetWindow::kMsgDeferredCleanup, 0, 0);
    }
}

void App::ProcessDeferredCleanups() {
    retiredDrawers_.clear();
    retiredNotes_.clear();
}

void App::OnFullScreenStateChanged(bool fullScreenActive) {
    HWND zOrder = fullScreenActive ? HWND_BOTTOM : HWND_TOPMOST;
    for (auto& [id, drw] : openDrawers_) {
        if (drw && drw->Hwnd() && IsWindow(drw->Hwnd()) && IsWindowVisible(drw->Hwnd())) {
            SetWindowPos(drw->Hwnd(), zOrder, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
}

void App::OnDrawerFinishedClosing(int64_t drawerId) {
    auto it = openDrawers_.find(drawerId);
    if (it != openDrawers_.end()) {
        retiredDrawers_.push_back(std::move(it->second));
        openDrawers_.erase(it);
        ScheduleDeferredCleanup();
    }
    if (cabinet_) cabinet_->RelayoutSlots();
}

void App::OnDrawerWidthChanged(int64_t drawerId) {
    auto it = openDrawers_.find(drawerId);
    if (it != openDrawers_.end() && it->second) {
        for (auto& d : drawers_) {
            if (d.id == drawerId) { d = it->second->Model(); break; }
        }
    }
    if (cabinet_) cabinet_->RelayoutSlots();
}

int App::GetDrawerDisplayWidthDip(int64_t drawerId) const {
    auto it = openDrawers_.find(drawerId);
    if (it != openDrawers_.end() && it->second && !it->second->IsClosing()) {
        return it->second->TargetWidthDip();
    }
    return std::clamp(settings_.drawerWidthDip, 120, 260);
}

void App::RepositionAllOpenDrawers() {
    if (!cabinet_) return;
    std::vector<int64_t> toHide;
    for (auto& [id, drw] : openDrawers_) {
        if (!drw) continue;
        RECT slotPx{};
        if (cabinet_->GetDrawerSlotScreenRect(id, slotPx)) {
            ShowWindow(drw->Hwnd(), SW_SHOWNOACTIVATE);
            drw->RepositionToSlot(slotPx, settings_.dockEdge);
        } else {
            // Drawer was scrolled out of the horizontal carousel viewport
            ShowWindow(drw->Hwnd(), SW_HIDE);
        }
    }
}

void App::ToggleDrawerWider(int64_t drawerId) {
    auto it = openDrawers_.find(drawerId);
    if (it != openDrawers_.end() && it->second) {
        it->second->ToggleWiderWidth();
        for (auto& d : drawers_) {
            if (d.id == drawerId) { d = it->second->Model(); break; }
        }
    }
}

void App::ToggleDrawerFullHeight(int64_t drawerId) {
    for (auto& d : drawers_) {
        if (d.id == drawerId) {
            d.fullHeight = !d.fullHeight;
            storage_.UpdateDrawer(d);
            auto it = openDrawers_.find(drawerId);
            if (it != openDrawers_.end() && it->second) {
                it->second->UpdateDrawerModel(d);
            }
            break;
        }
    }
}

void App::ShowDrawerContextMenu(int64_t drawerId, POINT screenPt) {
    if (!cabinet_) return;
    bool open = IsDrawerOpen(drawerId);
    bool isFullH = false;
    for (const auto& d : drawers_) {
        if (d.id == drawerId) { isFullH = d.fullHeight; break; }
    }

    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 2001, L"Drawer Properties...");
    AppendMenuW(menu, MF_STRING | (isFullH ? MF_CHECKED : 0), 2008, L"Open Full Height (to Screen Edge)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 2002, L"New Folder...");
    AppendMenuW(menu, MF_STRING, 2003, L"Add File Folder...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 2004, L"Move Drawer Left");
    AppendMenuW(menu, MF_STRING, 2005, L"Move Drawer Right");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 2006, open ? L"Close Drawer" : L"Open Drawer");
    AppendMenuW(menu, MF_STRING, 2007, L"Delete Drawer...");

    HWND owner = cabinet_->Hwnd();
    PushModalBlock();
    SetForegroundWindow(owner);
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, owner, nullptr);
    PostMessageW(owner, WM_NULL, 0, 0);
    DestroyMenu(menu);
    PopModalBlock();

    switch (cmd) {
    case 2001: EditDrawerProperties(drawerId); break;
    case 2008: ToggleDrawerFullHeight(drawerId); break;
    case 2002: PromptCreateFolder(drawerId, false); break;
    case 2003: PromptCreateFolder(drawerId, true); break;
    case 2004: MoveDrawerOrder(drawerId, -1); break;
    case 2005: MoveDrawerOrder(drawerId, +1); break;
    case 2006: ToggleDrawerOpen(drawerId); break;
    case 2007: ConfirmDeleteDrawer(drawerId); break;
    default: break;
    }
}

void App::OpenCabinetPropertiesDialog() {
    if (!cabinet_) return;
    CabinetSettings copy = settings_;
    bool prevDefaultFull = settings_.defaultFullHeight;
    if (ShowCabinetPropertiesDialog(cabinet_->Hwnd(), copy, config_.devMode, storage_.BackupDir())) {
        if (!config_.devMode && copy.startWithWindows != IsStartupWithWindowsEnabled()) {
            SetStartupWithWindowsEnabled(copy.startWithWindows, config_.devMode);
        }
        settings_ = copy;
        storage_.SaveSettings(settings_);
        if (settings_.defaultFullHeight != prevDefaultFull) {
            for (auto& d : drawers_) {
                d.fullHeight = settings_.defaultFullHeight;
                storage_.UpdateDrawer(d);
                auto it = openDrawers_.find(d.id);
                if (it != openDrawers_.end() && it->second) {
                    it->second->UpdateDrawerModel(d);
                }
            }
        }
        cabinet_->ApplySettingsAndLayout();
        for (auto& [id, drw] : openDrawers_) {
            if (drw) drw->Invalidate();
        }
    }
}

void App::PromptCreateDrawer() {
    if (!cabinet_) return;
    DrawerModel dm;
    dm.name = L"New Drawer";
    dm.iconId = L"folder";
    dm.sortOrder = static_cast<int>(drawers_.size());
    dm.widthDip = 216;
    dm.heightDip = settings_.defaultDrawerHeightDip;
    dm.fullHeight = settings_.defaultFullHeight;

    StarterFolderChoice starter{};
    if (ShowDrawerDialog(cabinet_->Hwnd(), dm, true, &starter)) {
        dm.id = storage_.CreateDrawer(dm);
        if (dm.id > 0) {
            if (starter.createFolder) {
                FolderModel f;
                f.drawerId = dm.id;
                f.type = starter.folderType;
                f.tabColor = GetFolderTabColors()[drawers_.size() % GetFolderTabColors().size()].rgb;
                f.sortOrder = 0;
                switch (starter.folderType) {
                case FolderType::Reminders:
                    f.name = starter.folderName.empty() ? L"Reminders" : starter.folderName;
                    f.iconId = L"reminders";
                    break;
                case FolderType::Calendar:
                    f.name = starter.folderName.empty() ? L"Calendar" : starter.folderName;
                    f.iconId = L"calendar";
                    break;
                case FolderType::Addresses:
                    f.name = starter.folderName.empty() ? L"Addresses" : starter.folderName;
                    f.iconId = L"addresses";
                    break;
                case FolderType::FileFolder:
                    f.name = starter.folderName.empty() ? L"Files" : starter.folderName;
                    f.iconId = L"folder";
                    f.directoryPath = starter.directoryPath;
                    break;
                case FolderType::Shortcuts:
                default:
                    f.name = starter.folderName.empty() ? L"My Shortcuts" : starter.folderName;
                    f.iconId = L"apps";
                    break;
                }
                dm.activeFolderId = storage_.CreateFolder(f);
                storage_.UpdateDrawer(dm);
            }

            drawers_ = storage_.LoadDrawers();
            cabinet_->EnsureDrawerVisible(dm.id);
            OpenDrawer(dm.id, true);
        }
    }
}

void App::EditDrawerProperties(int64_t drawerId) {
    if (!cabinet_) return;
    for (auto& d : drawers_) {
        if (d.id == drawerId) {
            DrawerModel copy = d;
            if (ShowDrawerDialog(cabinet_->Hwnd(), copy, false, nullptr)) {
                d = copy;
                storage_.UpdateDrawer(d);
                auto it = openDrawers_.find(drawerId);
                if (it != openDrawers_.end() && it->second) {
                    it->second->UpdateDrawerModel(d);
                }
                cabinet_->Invalidate();
            }
            break;
        }
    }
}

void App::ConfirmDeleteDrawer(int64_t drawerId) {
    if (!cabinet_) return;
    std::wstring name;
    for (const auto& d : drawers_) {
        if (d.id == drawerId) { name = d.name; break; }
    }
    std::wstring msg = L"Delete drawer \"" + name + L"\" and all folders inside it?\n\n(Your actual files on disk will NOT be deleted.)";
    if (MessageBoxW(cabinet_->Hwnd(), msg.c_str(), L"Delete Drawer", MB_ICONWARNING | MB_YESNO) == IDYES) {
        CloseDrawer(drawerId, false);
        // Also close any floating notes belonging to folders in this drawer
        auto folders = storage_.LoadFolders(drawerId);
        for (const auto& f : folders) {
            auto rems = storage_.LoadReminders(f.id);
            for (const auto& r : rems) {
                auto it = floatingNotes_.find(r.id);
                if (it != floatingNotes_.end()) {
                    it->second->Destroy();
                    floatingNotes_.erase(it);
                }
            }
        }
        storage_.DeleteDrawer(drawerId);
        drawers_ = storage_.LoadDrawers();
        cabinet_->ApplySettingsAndLayout();
    }
}

void App::MoveDrawerOrder(int64_t drawerId, int delta) {
    int idx = -1;
    for (int i = 0; i < static_cast<int>(drawers_.size()); ++i) {
        if (drawers_[static_cast<size_t>(i)].id == drawerId) { idx = i; break; }
    }
    if (idx < 0) return;
    int target = idx + delta;
    if (target < 0 || target >= static_cast<int>(drawers_.size())) return;
    std::swap(drawers_[static_cast<size_t>(idx)], drawers_[static_cast<size_t>(target)]);
    std::vector<int64_t> ids;
    for (const auto& d : drawers_) ids.push_back(d.id);
    storage_.ReorderDrawers(ids);
    drawers_ = storage_.LoadDrawers();
    if (cabinet_) cabinet_->ApplySettingsAndLayout();
}

void App::PromptCreateFolder(int64_t drawerId, bool forceFileFolder) {
    if (!cabinet_) return;
    auto existing = storage_.LoadFolders(drawerId);
    FolderModel f;
    f.drawerId = drawerId;
    if (forceFileFolder) {
        f.type = FolderType::FileFolder;
    } else if (!existing.empty()) {
        // Smart default: match the drawer's existing folder type (e.g., adding a folder to Reminders defaults to Reminders!)
        f.type = existing.front().type;
    } else {
        // Fall back to matching drawer icon hint
        f.type = FolderType::Shortcuts;
        for (const auto& d : drawers_) {
            if (d.id == drawerId) {
                if (d.iconId == L"reminders") f.type = FolderType::Reminders;
                else if (d.iconId == L"calendar") f.type = FolderType::Calendar;
                else if (d.iconId == L"addresses") f.type = FolderType::Addresses;
                break;
            }
        }
    }
    f.tabColor = GetFolderTabColors()[existing.size() % GetFolderTabColors().size()].rgb;
    f.sortOrder = static_cast<int>(existing.size());

    if (ShowFolderDialog(cabinet_->Hwnd(), f, true, forceFileFolder, true)) {
        f.id = storage_.CreateFolder(f);
        if (f.id > 0) {
            for (auto& d : drawers_) {
                if (d.id == drawerId) {
                    d.activeFolderId = f.id;
                    storage_.UpdateDrawer(d);
                    break;
                }
            }
            if (!IsDrawerOpen(drawerId)) {
                OpenDrawer(drawerId, true);
            } else {
                auto it = openDrawers_.find(drawerId);
                if (it != openDrawers_.end() && it->second) {
                    it->second->ReloadFoldersAndContent();
                    it->second->SetActiveFolder(f.id);
                }
            }
        }
    }
}

void App::EditFolderProperties(int64_t drawerId, int64_t folderId) {
    if (!cabinet_) return;
    auto opt = storage_.GetFolder(folderId);
    if (!opt) return;
    FolderModel f = *opt;
    bool canChangeType = (storage_.GetFolderItemCount(folderId) == 0);
    if (ShowFolderDialog(cabinet_->Hwnd(), f, false, false, canChangeType)) {
        storage_.UpdateFolder(f);
        auto it = openDrawers_.find(drawerId);
        if (it != openDrawers_.end() && it->second) {
            it->second->ReloadFoldersAndContent();
        }
    }
}

void App::ConfirmDeleteFolder(int64_t drawerId, int64_t folderId) {
    if (!cabinet_) return;
    auto opt = storage_.GetFolder(folderId);
    if (!opt) return;
    std::wstring msg = L"Delete folder \"" + opt->name + L"\"?\n\n(Your actual files on disk will NOT be deleted.)";
    if (MessageBoxW(cabinet_->Hwnd(), msg.c_str(), L"Delete Folder", MB_ICONWARNING | MB_YESNO) == IDYES) {
        auto rems = storage_.LoadReminders(folderId);
        for (const auto& r : rems) {
            auto it = floatingNotes_.find(r.id);
            if (it != floatingNotes_.end()) {
                it->second->Destroy();
                floatingNotes_.erase(it);
            }
        }
        storage_.DeleteFolder(folderId);
        auto it = openDrawers_.find(drawerId);
        if (it != openDrawers_.end() && it->second) {
            it->second->ReloadFoldersAndContent();
        }
    }
}

void App::MoveFolderOrder(int64_t drawerId, int64_t folderId, int delta) {
    auto folders = storage_.LoadFolders(drawerId);
    int idx = -1;
    for (int i = 0; i < static_cast<int>(folders.size()); ++i) {
        if (folders[static_cast<size_t>(i)].id == folderId) { idx = i; break; }
    }
    if (idx < 0) return;
    int target = idx + delta;
    if (target < 0 || target >= static_cast<int>(folders.size())) return;
    std::swap(folders[static_cast<size_t>(idx)], folders[static_cast<size_t>(target)]);
    std::vector<int64_t> ids;
    for (const auto& f : folders) ids.push_back(f.id);
    storage_.ReorderFolders(drawerId, ids);
    auto it = openDrawers_.find(drawerId);
    if (it != openDrawers_.end() && it->second) {
        it->second->ReloadFoldersAndContent();
    }
}

void App::TearOffReminderToDesktop(int64_t reminderId, POINT cursorScreen, POINT grabOffsetPx, bool startImmediateDrag) {
    auto opt = storage_.GetReminder(reminderId);
    if (!opt) return;
    ReminderItem item = *opt;
    item.isFloating = true;
    item.floatX = cursorScreen.x - grabOffsetPx.x;
    item.floatY = cursorScreen.y - grabOffsetPx.y;
    if (item.floatW < 150) item.floatW = 216;
    if (item.floatH < 54) item.floatH = 88;
    storage_.UpdateReminder(item);

    // If already floating, bring to cursor / focus
    auto existing = floatingNotes_.find(reminderId);
    if (existing != floatingNotes_.end() && existing->second) {
        existing->second->Destroy();
        floatingNotes_.erase(existing);
    }

    auto win = std::make_unique<FloatingNoteWindow>(*this, item);
    if (win->Create(startImmediateDrag, grabOffsetPx)) {
        floatingNotes_.emplace(reminderId, std::move(win));
    }
    RefreshRemindersViewsForFolder(item.folderId);
}

void App::DockReminderBackToDrawer(int64_t reminderId) {
    int64_t folderId = 0;
    auto opt = storage_.GetReminder(reminderId);
    if (opt) {
        ReminderItem item = *opt;
        folderId = item.folderId;
        item.isFloating = false;
        storage_.UpdateReminder(item);
    }
    auto it = floatingNotes_.find(reminderId);
    if (it != floatingNotes_.end()) {
        if (it->second && it->second->Hwnd() && IsWindow(it->second->Hwnd())) {
            ShowWindow(it->second->Hwnd(), SW_HIDE);
        }
        retiredNotes_.push_back(std::move(it->second));
        floatingNotes_.erase(it);
        ScheduleDeferredCleanup();
    }
    if (folderId > 0) RefreshRemindersViewsForFolder(folderId);
}

void App::OnReminderUpdated(const ReminderItem& item) {
    storage_.UpdateReminder(item);
    auto it = floatingNotes_.find(item.id);
    if (it != floatingNotes_.end() && it->second) {
        it->second->UpdateFromModel(item);
    }
    RefreshRemindersViewsForFolder(item.folderId);
}

void App::DeleteReminderById(int64_t reminderId) {
    int64_t folderId = 0;
    if (auto opt = storage_.GetReminder(reminderId)) folderId = opt->folderId;
    auto it = floatingNotes_.find(reminderId);
    if (it != floatingNotes_.end()) {
        if (it->second && it->second->Hwnd() && IsWindow(it->second->Hwnd())) {
            ShowWindow(it->second->Hwnd(), SW_HIDE);
        }
        retiredNotes_.push_back(std::move(it->second));
        floatingNotes_.erase(it);
        ScheduleDeferredCleanup();
    }
    storage_.DeleteReminder(reminderId);
    if (folderId > 0) RefreshRemindersViewsForFolder(folderId);
}

void App::RefreshRemindersViewsForFolder(int64_t folderId) {
    for (auto& [id, drw] : openDrawers_) {
        if (!drw) continue;
        if (auto* rv = drw->GetActiveRemindersView()) {
            if (rv->FolderId() == folderId) {
                rv->Reload();
            }
        }
    }
}

void App::HighlightReminderDockTarget(POINT screenPt) {
    for (auto& [id, drw] : openDrawers_) {
        if (!drw || !drw->Hwnd() || !IsWindowVisible(drw->Hwnd())) continue;
        if (auto* rv = drw->GetActiveRemindersView()) {
            RECT rc{};
            GetWindowRect(drw->Hwnd(), &rc);
            rv->SetDockHighlight(PtInRect(&rc, screenPt) != FALSE);
        }
    }
}

void App::ClearReminderDockHighlight() {
    for (auto& [id, drw] : openDrawers_) {
        if (!drw) continue;
        if (auto* rv = drw->GetActiveRemindersView()) {
            rv->SetDockHighlight(false);
        }
    }
}

bool App::TryDockFloatingReminderAtPoint(int64_t reminderId, POINT screenPt) {
    for (auto& [id, drw] : openDrawers_) {
        if (!drw || !drw->Hwnd() || !IsWindowVisible(drw->Hwnd())) continue;
        if (auto* rv = drw->GetActiveRemindersView()) {
            RECT rc{};
            GetWindowRect(drw->Hwnd(), &rc);
            if (PtInRect(&rc, screenPt)) {
                int64_t oldFolderId = 0;
                if (auto opt = storage_.GetReminder(reminderId)) {
                    ReminderItem item = *opt;
                    oldFolderId = item.folderId;
                    item.folderId = rv->FolderId();
                    item.isFloating = false;
                    storage_.UpdateReminder(item);
                }
                DockReminderBackToDrawer(reminderId);
                if (oldFolderId > 0 && oldFolderId != rv->FolderId()) {
                    RefreshRemindersViewsForFolder(oldFolderId);
                }
                return true;
            }
        }
    }
    return false;
}

void App::RunManualBackup() {
    if (!cabinet_) return;
    std::wstring path;
    if (storage_.CreateBackupNow(&path)) {
        // Open File Explorer straight to the backup folder with the new backup file highlighted
        // (especially helpful because %APPDATA% is hidden by default in Windows Explorer!)
        RevealInExplorer(path);
        std::wstring msg = L"Local backup created successfully:\n\n" + path +
                           L"\n\nFile Explorer has been opened to your backups folder.";
        MessageBoxW(cabinet_->Hwnd(), msg.c_str(), L"SmartCenter Backup", MB_ICONINFORMATION | MB_OK);
    } else {
        MessageBoxW(cabinet_->Hwnd(), L"Could not create backup file.", L"SmartCenter Backup", MB_ICONERROR | MB_OK);
    }
}

void App::OpenBackupsFolder() {
    if (!cabinet_) return;
    std::wstring dir = storage_.BackupDir();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    LaunchTarget(cabinet_->Hwnd(), dir);
}

void App::RunRestoreBackupDialog() {
    if (!cabinet_) return;
    auto list = storage_.ListBackups();
    std::wstring selected;
    if (ShowRestoreBackupDialog(cabinet_->Hwnd(), list, selected)) {
        if (storage_.RestoreFromBackup(selected)) {
            ReloadAllFromDatabase();
            MessageBoxW(cabinet_->Hwnd(), L"Backup restored successfully!", L"SmartCenter Restore", MB_ICONINFORMATION | MB_OK);
        } else {
            MessageBoxW(cabinet_->Hwnd(), L"Failed to restore the selected backup.", L"SmartCenter Restore", MB_ICONERROR | MB_OK);
        }
    }
}

void App::ShowAbout() {
    if (cabinet_) ShowAboutDialog(cabinet_->Hwnd(), storage_.DataDir());
}

} // namespace sc
