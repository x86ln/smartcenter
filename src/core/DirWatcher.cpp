#include "core/DirWatcher.h"
#include <vector>

namespace sc {

DirWatcher::~DirWatcher() {
    Stop();
}

bool DirWatcher::Start(const std::wstring& directoryPath, HWND targetHwnd, UINT notifyMessage) {
    Stop();
    if (directoryPath.empty() || !targetHwnd) return false;

    dirHandle_ = CreateFileW(
        directoryPath.c_str(),
        FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
        nullptr);
    if (dirHandle_ == INVALID_HANDLE_VALUE) {
        return false;
    }

    stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvent_) {
        CloseHandle(dirHandle_);
        dirHandle_ = INVALID_HANDLE_VALUE;
        return false;
    }

    dirPath_ = directoryPath;
    targetHwnd_ = targetHwnd;
    notifyMsg_ = notifyMessage;
    stopping_.store(false);
    worker_ = std::thread(&DirWatcher::ThreadProc, this);
    return true;
}

void DirWatcher::Stop() {
    stopping_.store(true);
    if (stopEvent_) {
        SetEvent(stopEvent_);
    }
    if (dirHandle_ != INVALID_HANDLE_VALUE) {
        CancelIoEx(dirHandle_, nullptr);
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    if (stopEvent_) {
        CloseHandle(stopEvent_);
        stopEvent_ = nullptr;
    }
    if (dirHandle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(dirHandle_);
        dirHandle_ = INVALID_HANDLE_VALUE;
    }
    dirPath_.clear();
}

void DirWatcher::ThreadProc() {
    std::vector<BYTE> buffer(16384);
    HANDLE ioEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ioEvent) return;

    while (!stopping_.load()) {
        ResetEvent(ioEvent);
        OVERLAPPED ov{};
        ov.hEvent = ioEvent;
        DWORD bytesReturned = 0;

        BOOL ok = ReadDirectoryChangesW(
            dirHandle_,
            buffer.data(),
            static_cast<DWORD>(buffer.size()),
            FALSE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE,
            &bytesReturned,
            &ov,
            nullptr);

        if (!ok) {
            break;
        }

        HANDLE handles[2] = { stopEvent_, ioEvent };
        DWORD wait = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
        if (wait == WAIT_OBJECT_0 || stopping_.load()) {
            // Cancel pending async I/O and wait synchronously for kernel completion
            // before stack OVERLAPPED, heap buffer, or ioEvent go out of scope!
            CancelIoEx(dirHandle_, &ov);
            GetOverlappedResult(dirHandle_, &ov, &bytesReturned, TRUE);
            break;
        }
        if (wait == WAIT_OBJECT_0 + 1) {
            if (GetOverlappedResult(dirHandle_, &ov, &bytesReturned, FALSE) && !stopping_.load()) {
                if (IsWindow(targetHwnd_)) {
                    PostMessageW(targetHwnd_, notifyMsg_, 0, 0);
                }
            }
            // Brief debounce so bulk file copies don't spam refreshes
            if (WaitForSingleObject(stopEvent_, 200) == WAIT_OBJECT_0) {
                break;
            }
        } else {
            CancelIoEx(dirHandle_, &ov);
            GetOverlappedResult(dirHandle_, &ov, &bytesReturned, TRUE);
            break;
        }
    }

    CloseHandle(ioEvent);
}

} // namespace sc
