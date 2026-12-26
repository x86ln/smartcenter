#include "ui/ShortcutsView.h"
#include "ui/DrawerWindow.h"
#include "app/App.h"
#include "ui/RetroDraw.h"
#include "ui/Dialogs.h"
#include "core/WinUtil.h"
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <shlwapi.h>

namespace fs = std::filesystem;

namespace sc {

ShortcutsView::ShortcutsView(App& app, DrawerWindow& drawer)
    : app_(app), drawer_(drawer) {}

ShortcutsView::~ShortcutsView() {
    watcher_.Stop();
}

void ShortcutsView::SetFolder(const FolderModel& folder) {
    folder_ = folder;
    scrollY_ = 0.0f;
    selectedIdx_ = -1;
    hoveredIdx_ = -1;
    Reload();
}

void ShortcutsView::Reload() {
    entries_.clear();
    watcher_.Stop();

    if (folder_.type == FolderType::FileFolder) {
        LoadFromDirectory();
        if (!folder_.directoryPath.empty() && drawer_.Hwnd()) {
            watcher_.Start(folder_.directoryPath, drawer_.Hwnd(), DrawerWindow::kMsgDirChanged);
        }
    } else {
        auto items = app_.DB().LoadShortcuts(folder_.id);
        for (const auto& it : items) {
            DisplayEntry e;
            e.shortcutId = it.id;
            e.title = it.title;
            e.targetPath = it.targetPath;
            e.arguments = it.arguments;
            e.workingDir = it.workingDir;
            std::error_code ec;
            e.isDirectory = fs::is_directory(it.targetPath, ec);
            entries_.push_back(std::move(e));
        }
    }
    ClampScroll();
    drawer_.Invalidate();
}

void ShortcutsView::LoadFromDirectory() {
    if (folder_.directoryPath.empty()) return;
    std::error_code ec;
    if (!fs::exists(folder_.directoryPath, ec) || !fs::is_directory(folder_.directoryPath, ec)) {
        return;
    }
    std::wstring filter = folder_.fileFilter.empty() ? L"*" : folder_.fileFilter;

    std::vector<DisplayEntry> dirs;
    std::vector<DisplayEntry> files;
    for (const auto& de : fs::directory_iterator(folder_.directoryPath, fs::directory_options::skip_permission_denied, ec)) {
        DWORD attrs = GetFileAttributesW(de.path().c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) {
            continue;
        }
        std::wstring fname = de.path().filename().wstring();
        bool isDir = de.is_directory(ec);
        if (!isDir && filter != L"*" && filter != L"*.*") {
            if (!PathMatchSpecW(fname.c_str(), filter.c_str())) {
                continue;
            }
        }
        DisplayEntry e;
        e.shortcutId = 0;
        e.title = fname;
        e.targetPath = de.path().wstring();
        e.isDirectory = isDir;
        if (isDir) dirs.push_back(std::move(e));
        else files.push_back(std::move(e));
    }

    auto ciSort = [](const DisplayEntry& a, const DisplayEntry& b) {
        return _wcsicmp(a.title.c_str(), b.title.c_str()) < 0;
    };
    std::sort(dirs.begin(), dirs.end(), ciSort);
    std::sort(files.begin(), files.end(), ciSort);

    entries_.reserve(dirs.size() + files.size());
    for (auto& d : dirs) entries_.push_back(std::move(d));
    for (auto& f : files) entries_.push_back(std::move(f));
}

void ShortcutsView::ClampScroll() {
    float viewH = std::max(1.0f, lastBounds_.bottom - lastBounds_.top);
    float maxScroll = std::max(0.0f, contentHeight_ - viewH);
    scrollY_ = std::clamp(scrollY_, 0.0f, maxScroll);
}

void ShortcutsView::InvalidateDeviceResources() {
    iconCache_.Clear();
}

void ShortcutsView::Paint(ID2D1RenderTarget* rt, const D2D1_RECT_F& boundsDip, UINT dpi, const ThemePalette& theme) {
    (void)dpi;
    lastBounds_ = boundsDip;

    // Classic crisp white folder interior with recessed 3D border (matches explore.pdf pp. 6-2, 6-5!)
    retro::FillSolid(rt, boundsDip, ColorFromRgb(0xFFFFFF));
    retro::DrawThinBevel(rt, boundsDip, ColorFromRgb(0x767A82), ColorFromRgb(0xF0F2F5));

    D2D1_RECT_F inner = D2D1::RectF(boundsDip.left + 2.0f, boundsDip.top + 2.0f,
                                    boundsDip.right - 2.0f, boundsDip.bottom - 2.0f);
    float innerW = std::max(20.0f, inner.right - inner.left);
    float innerH = std::max(20.0f, inner.bottom - inner.top);

    bool largeMode = (folder_.viewMode == IconViewMode::LargeIcons);
    float sbWidth = 12.0f;

    // Precompute total height to see if classic scrollbar is needed
    int cols = 1;
    float itemH = 24.0f;
    if (largeMode) {
        cols = std::max(1, static_cast<int>(std::floor((innerW - 8.0f) / 84.0f)));
        itemH = 66.0f;
    }
    int rows = entries_.empty() ? 0 : (static_cast<int>(entries_.size()) + cols - 1) / cols;
    contentHeight_ = rows * itemH + 8.0f;
    bool needScroll = contentHeight_ > innerH;
    if (needScroll && largeMode) {
        cols = std::max(1, static_cast<int>(std::floor((innerW - sbWidth - 8.0f) / 84.0f)));
        rows = entries_.empty() ? 0 : (static_cast<int>(entries_.size()) + cols - 1) / cols;
        contentHeight_ = rows * itemH + 8.0f;
    }
    ClampScroll();

    float contentRight = needScroll ? (inner.right - sbWidth) : inner.right;
    D2D1_RECT_F clipR = D2D1::RectF(inner.left, inner.top, contentRight, inner.bottom);

    rt->PushAxisAlignedClip(clipR, D2D1_ANTIALIAS_MODE_ALIASED);

    if (entries_.empty()) {
        std::wstring hint = (folder_.type == FolderType::FileFolder)
            ? L"This linked folder is currently empty.\n\nFiles saved into:\n" + folder_.directoryPath + L"\nwill appear here automatically."
            : L"Drag any program, file, folder, or shortcut from your desktop and drop it right here.\n\nRight-click to add a shortcut manually.";
        wil::com_ptr<ID2D1SolidColorBrush> hintB;
        rt->CreateSolidColorBrush(ColorFromRgb(0x6E737D), hintB.put());
        if (hintB) {
            D2D1_RECT_F hr = D2D1::RectF(clipR.left + 10.0f, clipR.top + 14.0f, clipR.right - 10.0f, clipR.bottom - 10.0f);
            rt->DrawTextW(hint.c_str(), static_cast<UINT32>(hint.size()),
                          D2DContext::Instance().FontNote(), hr, hintB.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    } else if (!largeMode) {
        // List View (authentic explore.pdf p. 6-2 & p. 6-4!)
        float y = inner.top + 4.0f - scrollY_;
        for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
            auto& e = entries_[static_cast<size_t>(i)];
            D2D1_RECT_F rowR = D2D1::RectF(inner.left + 2.0f, y, contentRight - 2.0f, y + itemH);
            e.hitRect = rowR;

            if (rowR.bottom >= clipR.top && rowR.top <= clipR.bottom) {
                bool sel = (i == selectedIdx_);
                bool hov = (i == hoveredIdx_);
                if (sel) {
                    retro::FillSolid(rt, rowR, ColorFromRgb(theme.selectionBg));
                } else if (hov) {
                    retro::FillSolid(rt, rowR, ColorFromRgb(0xE8EFFA));
                }

                // Real Windows shell icon (16x16)
                ID2D1Bitmap* bmp = iconCache_.GetIcon(rt, e.targetPath, false);
                D2D1_RECT_F iconR = D2D1::RectF(rowR.left + 4.0f, std::floor(rowR.top + (itemH - 16.0f) * 0.5f),
                                                rowR.left + 20.0f, std::floor(rowR.top + (itemH + 16.0f) * 0.5f));
                if (bmp) {
                    rt->DrawBitmap(bmp, iconR);
                } else {
                    retro::DrawRetroIcon(rt, iconR, e.isDirectory ? L"folder" : L"docs");
                }

                wil::com_ptr<ID2D1SolidColorBrush> txtB;
                rt->CreateSolidColorBrush(ColorFromRgb(sel ? theme.selectionText : 0x16181C), txtB.put());
                if (txtB) {
                    D2D1_RECT_F tr = D2D1::RectF(iconR.right + 6.0f, rowR.top, rowR.right - 4.0f, rowR.bottom);
                    rt->DrawTextW(e.title.c_str(), static_cast<UINT32>(e.title.size()),
                                  D2DContext::Instance().FontUi(), tr, txtB.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            }
            y += itemH;
        }
    } else {
        // Large Icons View (authentic explore.pdf p. 6-5 & Wikimedia SmartCenter PNG!)
        float cellW = (contentRight - inner.left - 8.0f) / static_cast<float>(cols);
        for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
            auto& e = entries_[static_cast<size_t>(i)];
            int col = i % cols;
            int row = i / cols;
            float cx = inner.left + 4.0f + col * cellW;
            float cy = inner.top + 4.0f + row * itemH - scrollY_;
            D2D1_RECT_F cellR = D2D1::RectF(cx, cy, cx + cellW - 2.0f, cy + itemH - 2.0f);
            e.hitRect = cellR;

            if (cellR.bottom >= clipR.top && cellR.top <= clipR.bottom) {
                bool sel = (i == selectedIdx_);
                bool hov = (i == hoveredIdx_);
                if (sel) {
                    retro::FillSolid(rt, cellR, ColorFromRgb(theme.selectionBg));
                } else if (hov) {
                    retro::FillSolid(rt, cellR, ColorFromRgb(0xE8EFFA));
                }

                float iconX = std::floor((cellR.left + cellR.right - 32.0f) * 0.5f);
                D2D1_RECT_F iconR = D2D1::RectF(iconX, cellR.top + 4.0f, iconX + 32.0f, cellR.top + 36.0f);
                ID2D1Bitmap* bmp = iconCache_.GetIcon(rt, e.targetPath, true);
                if (bmp) {
                    rt->DrawBitmap(bmp, iconR);
                } else {
                    retro::DrawRetroIcon(rt, iconR, e.isDirectory ? L"folder" : L"docs");
                }

                wil::com_ptr<ID2D1SolidColorBrush> txtB;
                rt->CreateSolidColorBrush(ColorFromRgb(sel ? theme.selectionText : 0x16181C), txtB.put());
                if (txtB) {
                    D2D1_RECT_F tr = D2D1::RectF(cellR.left + 2.0f, iconR.bottom + 2.0f, cellR.right - 2.0f, cellR.bottom - 1.0f);
                    auto* fmt = D2DContext::Instance().FontSmall();
                    // Center small label under icon
                    wil::com_ptr<IDWriteTextLayout> layout;
                    if (SUCCEEDED(D2DContext::Instance().DWriteFactory()->CreateTextLayout(
                            e.title.c_str(), static_cast<UINT32>(e.title.size()),
                            D2DContext::Instance().FontSmall(), tr.right - tr.left, tr.bottom - tr.top, layout.put()))) {
                        layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
                        rt->DrawTextLayout(D2D1::Point2F(tr.left, tr.top), layout.get(), txtB.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    }
                    (void)fmt;
                }
            }
        }
    }

    rt->PopAxisAlignedClip();

    // Classic Win95 vertical scrollbar track + thumb when content overflows
    if (needScroll) {
        D2D1_RECT_F sbTrack = D2D1::RectF(contentRight, inner.top, inner.right, inner.bottom);
        retro::FillSolid(rt, sbTrack, ColorFromRgb(0xE4E2DC));
        float trackH = innerH;
        float thumbH = std::max(22.0f, trackH * (innerH / contentHeight_));
        float maxScroll = std::max(1.0f, contentHeight_ - innerH);
        float thumbY = sbTrack.top + (scrollY_ / maxScroll) * (trackH - thumbH);
        D2D1_RECT_F thumbR = D2D1::RectF(sbTrack.left + 1.0f, thumbY, sbTrack.right - 1.0f, thumbY + thumbH);
        retro::DrawClassicButton(rt, thumbR, theme, false, false);
    }
}

int ShortcutsView::HitTestIndex(float xDip, float yDip) const {
    if (xDip < lastBounds_.left || xDip > lastBounds_.right || yDip < lastBounds_.top || yDip > lastBounds_.bottom) {
        return -1;
    }
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
        const auto& r = entries_[static_cast<size_t>(i)].hitRect;
        if (xDip >= r.left && xDip <= r.right && yDip >= r.top && yDip <= r.bottom) {
            return i;
        }
    }
    return -1;
}

void ShortcutsView::LaunchEntry(int idx) {
    if (idx < 0 || idx >= static_cast<int>(entries_.size())) return;
    const auto& e = entries_[static_cast<size_t>(idx)];
    LaunchTarget(drawer_.Hwnd(), e.targetPath, e.arguments, e.workingDir);
}

void ShortcutsView::OnMouseMove(float xDip, float yDip, WPARAM keys) {
    (void)keys;
    int idx = HitTestIndex(xDip, yDip);
    if (idx != hoveredIdx_) {
        hoveredIdx_ = idx;
        drawer_.Invalidate();
    }
}

void ShortcutsView::OnMouseLeave() {
    if (hoveredIdx_ != -1) {
        hoveredIdx_ = -1;
        drawer_.Invalidate();
    }
}

void ShortcutsView::OnLButtonDown(float xDip, float yDip, WPARAM keys) {
    (void)keys;
    int idx = HitTestIndex(xDip, yDip);
    selectedIdx_ = idx;
    drawer_.Invalidate();
    if (idx >= 0 && app_.Settings().singleClickLaunch) {
        LaunchEntry(idx);
    }
}

void ShortcutsView::OnLButtonUp(float xDip, float yDip, WPARAM keys) {
    (void)xDip; (void)yDip; (void)keys;
}

void ShortcutsView::OnLButtonDblClk(float xDip, float yDip) {
    if (app_.Settings().singleClickLaunch) return; // Already launched on first click
    int idx = HitTestIndex(xDip, yDip);
    if (idx >= 0) {
        selectedIdx_ = idx;
        LaunchEntry(idx);
    }
}

void ShortcutsView::OnMouseWheel(int delta, float xDip, float yDip) {
    (void)xDip; (void)yDip;
    scrollY_ -= (static_cast<float>(delta) / 120.0f) * 44.0f;
    ClampScroll();
    drawer_.Invalidate();
}

bool ShortcutsView::OnKeyDown(WPARAM vk) {
    if (vk == VK_RETURN && selectedIdx_ >= 0) {
        LaunchEntry(selectedIdx_);
        return true;
    }
    if (vk == VK_DELETE && selectedIdx_ >= 0 && selectedIdx_ < static_cast<int>(entries_.size()) &&
        folder_.type == FolderType::Shortcuts) {
        int64_t id = entries_[static_cast<size_t>(selectedIdx_)].shortcutId;
        if (id > 0) {
            app_.DB().DeleteShortcut(id);
            Reload();
            if (selectedIdx_ >= static_cast<int>(entries_.size())) {
                selectedIdx_ = static_cast<int>(entries_.size()) - 1;
            }
        }
        return true;
    }
    return false;
}

void ShortcutsView::OnRButtonUp(float xDip, float yDip, POINT screenPt) {
    int idx = HitTestIndex(xDip, yDip);
    bool hasItem = (idx >= 0 && idx < static_cast<int>(entries_.size()));
    DisplayEntry snapped{};
    if (hasItem) {
        selectedIdx_ = idx;
        snapped = entries_[static_cast<size_t>(idx)]; // Snapshot by value before TrackPopupMenu!
        drawer_.Invalidate();
    }

    HMENU menu = CreatePopupMenu();
    if (hasItem) {
        AppendMenuW(menu, MF_STRING, 6001, L"Open");
        AppendMenuW(menu, MF_STRING, 6002, L"Open File Location");
        if (folder_.type == FolderType::Shortcuts) {
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, 6003, L"Edit Shortcut...");
            AppendMenuW(menu, MF_STRING, 6004, L"Remove Shortcut");
        }
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }
    if (folder_.type == FolderType::Shortcuts) {
        AppendMenuW(menu, MF_STRING, 6005, L"Add Shortcut...");
    } else {
        AppendMenuW(menu, MF_STRING, 6006, L"Open Folder in Explorer");
        AppendMenuW(menu, MF_STRING, 6007, L"Refresh");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (folder_.viewMode == IconViewMode::List ? MF_CHECKED : 0), 6008, L"List View");
    AppendMenuW(menu, MF_STRING | (folder_.viewMode == IconViewMode::LargeIcons ? MF_CHECKED : 0), 6009, L"Large Icons View");

    app_.PushModalBlock();
    SetForegroundWindow(drawer_.Hwnd());
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, drawer_.Hwnd(), nullptr);
    PostMessageW(drawer_.Hwnd(), WM_NULL, 0, 0);
    DestroyMenu(menu);
    app_.PopModalBlock();

    switch (cmd) {
    case 6001:
        if (hasItem) LaunchTarget(drawer_.Hwnd(), snapped.targetPath, snapped.arguments, snapped.workingDir);
        break;
    case 6002:
        if (hasItem) RevealInExplorer(snapped.targetPath);
        break;
    case 6003:
        if (hasItem && snapped.shortcutId > 0) {
            auto all = app_.DB().LoadShortcuts(folder_.id);
            for (auto& it : all) {
                if (it.id == snapped.shortcutId) {
                    if (ShowShortcutDialog(drawer_.Hwnd(), it, false)) {
                        app_.DB().UpdateShortcut(it);
                        Reload();
                    }
                    break;
                }
            }
        }
        break;
    case 6004:
        if (hasItem && snapped.shortcutId > 0) {
            app_.DB().DeleteShortcut(snapped.shortcutId);
            Reload();
        }
        break;
    case 6005: {
        ShortcutItem item;
        item.folderId = folder_.id;
        item.sortOrder = static_cast<int>(entries_.size());
        if (ShowShortcutDialog(drawer_.Hwnd(), item, true)) {
            app_.DB().CreateShortcut(item);
            Reload();
        }
        break;
    }
    case 6006:
        LaunchTarget(drawer_.Hwnd(), folder_.directoryPath);
        break;
    case 6007:
        Reload();
        break;
    case 6008:
        folder_.viewMode = IconViewMode::List;
        app_.DB().UpdateFolder(folder_);
        drawer_.UpdateFolderModel(folder_);
        drawer_.Invalidate();
        break;
    case 6009:
        folder_.viewMode = IconViewMode::LargeIcons;
        app_.DB().UpdateFolder(folder_);
        drawer_.UpdateFolderModel(folder_);
        drawer_.Invalidate();
        break;
    default:
        break;
    }
}

void ShortcutsView::OnFilesDropped(const std::vector<std::wstring>& paths) {
    if (paths.empty()) return;
    if (folder_.type == FolderType::Shortcuts) {
        int order = static_cast<int>(entries_.size());
        for (const auto& p : paths) {
            ResolvedShortcut rs = ResolveDroppedPath(p);
            ShortcutItem si;
            si.folderId = folder_.id;
            si.title = rs.title;
            si.targetPath = rs.targetPath;
            si.arguments = rs.arguments;
            si.workingDir = rs.workingDir;
            si.iconPath = rs.iconPath;
            si.iconIndex = rs.iconIndex;
            si.sortOrder = order++;
            app_.DB().CreateShortcut(si);
        }
        Reload();
    } else if (folder_.type == FolderType::FileFolder && !folder_.directoryPath.empty()) {
        // Safely copy dropped files into the linked directory (never overwrite silently or copy a folder into itself!)
        std::error_code ec;
        fs::path destRoot = fs::weakly_canonical(folder_.directoryPath, ec);
        for (const auto& p : paths) {
            fs::path src = fs::weakly_canonical(p, ec);
            if (src.empty() || src == destRoot) continue;
            // Guard against recursive self-copy if destRoot is inside src
            std::wstring srcStr = src.wstring();
            std::wstring dstStr = destRoot.wstring();
            if (dstStr.size() > srcStr.size() &&
                _wcsnicmp(dstStr.c_str(), srcStr.c_str(), srcStr.size()) == 0 &&
                (dstStr[srcStr.size()] == L'\\' || dstStr[srcStr.size()] == L'/')) {
                continue;
            }
            fs::path dst = destRoot / src.filename();
            if (fs::exists(dst, ec)) continue; // Never silently clobber existing user files
            fs::copy(src, dst, fs::copy_options::recursive, ec);
        }
        Reload();
    }
}

void ShortcutsView::OnDirectoryChanged() {
    if (folder_.type == FolderType::FileFolder) {
        Reload();
    }
}

} // namespace sc
