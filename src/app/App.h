#pragma once
#include "app/AppConfig.h"
#include "core/Models.h"
#include "core/Storage.h"
#include "ui/CabinetWindow.h"
#include "ui/DrawerWindow.h"
#include "ui/FloatingNoteWindow.h"
#include <memory>
#include <unordered_map>
#include <vector>

namespace sc {

class App {
public:
    explicit App(const AppConfig& config);
    ~App();

    bool Initialize();
    int Run();
    void Shutdown();

    // Accessors
    Storage& DB() { return storage_; }
    const CabinetSettings& Settings() const { return settings_; }
    const std::vector<DrawerModel>& Drawers() const { return drawers_; }
    const AppConfig& Config() const { return config_; }
    CabinetWindow* Cabinet() { return cabinet_.get(); }

    // Drawer management
    bool IsDrawerOpen(int64_t drawerId) const;
    bool HasAnyOpenDrawer() const;
    void OpenDrawer(int64_t drawerId, bool animate = true);
    void CloseDrawer(int64_t drawerId, bool animate = true);
    void ToggleDrawerOpen(int64_t drawerId);
    void CloseAllDrawers();
    void OnDrawerFinishedClosing(int64_t drawerId);
    void OnDrawerWidthChanged(int64_t drawerId);
    int GetDrawerDisplayWidthDip(int64_t drawerId) const;
    void RepositionAllOpenDrawers();
    void ToggleDrawerWider(int64_t drawerId);
    void ToggleDrawerFullHeight(int64_t drawerId);

    // Menus & customization dialogs
    void ShowDrawerContextMenu(int64_t drawerId, POINT screenPt);
    void OpenCabinetPropertiesDialog();
    void PromptCreateDrawer();
    void EditDrawerProperties(int64_t drawerId);
    void ConfirmDeleteDrawer(int64_t drawerId);
    void MoveDrawerOrder(int64_t drawerId, int delta);

    void PromptCreateFolder(int64_t drawerId, bool forceFileFolder);
    void EditFolderProperties(int64_t drawerId, int64_t folderId);
    void ConfirmDeleteFolder(int64_t drawerId, int64_t folderId);
    void MoveFolderOrder(int64_t drawerId, int64_t folderId, int delta);

    // Tear-off floating reminders coordination
    void TearOffReminderToDesktop(int64_t reminderId, POINT cursorScreen, POINT grabOffsetPx, bool startImmediateDrag);
    void DockReminderBackToDrawer(int64_t reminderId);
    void OnReminderUpdated(const ReminderItem& item);
    void DeleteReminderById(int64_t reminderId);
    void HighlightReminderDockTarget(POINT screenPt);
    void ClearReminderDockHighlight();
    bool TryDockFloatingReminderAtPoint(int64_t reminderId, POINT screenPt);

    // Backups & Lifecycle
    void RunManualBackup();
    void OpenBackupsFolder();
    void RunRestoreBackupDialog();
    void ShowAbout();
    void RequestExit();
    void ProcessDeferredCleanups();
    void OnFullScreenStateChanged(bool fullScreenActive);
    bool IsModalOrMenuActive() const { return modalDepth_ > 0; }
    void PushModalBlock() { ++modalDepth_; }
    void PopModalBlock() { if (modalDepth_ > 0) --modalDepth_; }

private:
    void ReloadAllFromDatabase();
    void RestoreOpenDrawersAndFloatingNotes();
    void RefreshRemindersViewsForFolder(int64_t folderId);
    void ScheduleDeferredCleanup();
    bool ShouldAnimate() const { return settings_.animateDrawers && !config_.noAnim; }

    AppConfig config_;
    Storage storage_;
    CabinetSettings settings_;
    std::vector<DrawerModel> drawers_;

    std::unique_ptr<CabinetWindow> cabinet_;
    std::unordered_map<int64_t, std::unique_ptr<DrawerWindow>> openDrawers_;
    std::unordered_map<int64_t, std::unique_ptr<FloatingNoteWindow>> floatingNotes_;
    std::vector<std::unique_ptr<DrawerWindow>> retiredDrawers_;
    std::vector<std::unique_ptr<FloatingNoteWindow>> retiredNotes_;
    int modalDepth_ = 0;
    bool shuttingDown_ = false;
};

} // namespace sc
