#pragma once
#include <windows.h>
#include <atomic>
#include <string>
#include <thread>

namespace sc {

// Watches a single filesystem directory on a background thread and posts
// a custom message to targetHwnd whenever files are added/removed/renamed.
class DirWatcher {
public:
    DirWatcher() = default;
    ~DirWatcher();

    DirWatcher(const DirWatcher&) = delete;
    DirWatcher& operator=(const DirWatcher&) = delete;

    bool Start(const std::wstring& directoryPath, HWND targetHwnd, UINT notifyMessage);
    void Stop();
    std::wstring WatchedPath() const { return dirPath_; }

private:
    void ThreadProc();

    std::wstring dirPath_;
    HWND targetHwnd_ = nullptr;
    UINT notifyMsg_ = 0;
    HANDLE dirHandle_ = INVALID_HANDLE_VALUE;
    HANDLE stopEvent_ = nullptr;
    std::atomic<bool> stopping_{false};
    std::thread worker_;
};

} // namespace sc
