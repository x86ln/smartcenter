#pragma once
#include "ui/FolderView.h"
#include "ui/D2DContext.h"
#include "core/DirWatcher.h"
#include <vector>

namespace sc {

// Renders both manual Shortcut folders (drag-and-drop apps/files/folders/URLs)
// and live Auto-Populated File Folders (linked to a real directory on disk).
class ShortcutsView : public IFolderView {
public:
    ShortcutsView(App& app, DrawerWindow& drawer);
    ~ShortcutsView() override;

    void SetFolder(const FolderModel& folder) override;
    void Reload() override;

    void Paint(ID2D1RenderTarget* rt, const D2D1_RECT_F& boundsDip, UINT dpi, const ThemePalette& theme) override;
    void OnMouseMove(float xDip, float yDip, WPARAM keys) override;
    void OnLButtonDown(float xDip, float yDip, WPARAM keys) override;
    void OnLButtonUp(float xDip, float yDip, WPARAM keys) override;
    void OnLButtonDblClk(float xDip, float yDip) override;
    void OnRButtonUp(float xDip, float yDip, POINT screenPt) override;
    void OnMouseWheel(int delta, float xDip, float yDip) override;
    void OnMouseLeave() override;
    bool OnKeyDown(WPARAM vk) override;

    void OnFilesDropped(const std::vector<std::wstring>& paths) override;
    void OnDirectoryChanged() override;
    void InvalidateDeviceResources() override;

private:
    struct DisplayEntry {
        int64_t shortcutId = 0; // 0 for FileFolder live entries
        std::wstring title;
        std::wstring targetPath;
        std::wstring arguments;
        std::wstring workingDir;
        bool isDirectory = false;
        D2D1_RECT_F hitRect{};
    };

    void LoadFromDirectory();
    int HitTestIndex(float xDip, float yDip) const;
    void LaunchEntry(int idx);
    void ClampScroll();

    App& app_;
    DrawerWindow& drawer_;
    FolderModel folder_;
    std::vector<DisplayEntry> entries_;
    DirWatcher watcher_;
    TargetIconCache iconCache_;

    D2D1_RECT_F lastBounds_{};
    float scrollY_ = 0.0f;
    float contentHeight_ = 0.0f;
    int selectedIdx_ = -1;
    int hoveredIdx_ = -1;
};

} // namespace sc
