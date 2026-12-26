#pragma once
#include "core/Models.h"
#include "ui/Theme.h"
#include <windows.h>
#include <d2d1.h>
#include <string>
#include <vector>

namespace sc {

class App;
class DrawerWindow;

class IFolderView {
public:
    virtual ~IFolderView() = default;

    virtual void SetFolder(const FolderModel& folder) = 0;
    virtual void Reload() = 0;

    virtual void Paint(ID2D1RenderTarget* rt, const D2D1_RECT_F& boundsDip, UINT dpi, const ThemePalette& theme) = 0;

    virtual void OnMouseMove(float xDip, float yDip, WPARAM keys) { (void)xDip; (void)yDip; (void)keys; }
    virtual void OnLButtonDown(float xDip, float yDip, WPARAM keys) { (void)xDip; (void)yDip; (void)keys; }
    virtual void OnLButtonUp(float xDip, float yDip, WPARAM keys) { (void)xDip; (void)yDip; (void)keys; }
    virtual void OnLButtonDblClk(float xDip, float yDip) { (void)xDip; (void)yDip; }
    virtual void OnRButtonUp(float xDip, float yDip, POINT screenPt) { (void)xDip; (void)yDip; (void)screenPt; }
    virtual void OnMouseWheel(int delta, float xDip, float yDip) { (void)delta; (void)xDip; (void)yDip; }
    virtual void OnMouseLeave() {}
    virtual void OnCaptureChanged() {}
    virtual void OnDpiChanged(UINT dpi) { (void)dpi; }
    virtual void OnMinuteTick() {}

    virtual bool OnKeyDown(WPARAM vk) { (void)vk; return false; }
    virtual bool OnChar(wchar_t ch) { (void)ch; return false; }
    virtual bool OnCommand(WPARAM wp, LPARAM lp) { (void)wp; (void)lp; return false; }

    virtual void OnFilesDropped(const std::vector<std::wstring>& paths) { (void)paths; }
    virtual void OnDirectoryChanged() {}
    virtual void OnDeactivate() {}
    virtual void InvalidateDeviceResources() {}

    virtual int PreferredWidthDip() const { return 0; } // 0 = use drawer's stored width
};

} // namespace sc
