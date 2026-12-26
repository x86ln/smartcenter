cmake_minimum_required(VERSION 3.25)
project(SmartCenter VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Statically link the MSVC runtime (/MT or /MTd) so SmartCenter.exe is completely self-contained
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Embedded debug info avoids mspdbsrv.exe IPC locks
if(MSVC)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "Embedded")
endif()

# ---------------------------------------------------------------------------
# Third-party SQLite amalgamation (static library)
# ---------------------------------------------------------------------------
add_library(sqlite3 STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite/sqlite3.c"
)
target_include_directories(sqlite3 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite")
target_compile_definitions(sqlite3 PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_ENABLE_FTS5
    SQLITE_OMIT_LOAD_EXTENSION
)
if(MSVC)
    target_compile_options(sqlite3 PRIVATE /W0)
endif()

# ---------------------------------------------------------------------------
# SmartCenter Core Library (shared between SmartCenter.exe and unit tests)
# ---------------------------------------------------------------------------
add_library(smartcenter_core STATIC
    src/core/WinUtil.cpp
    src/core/Storage.cpp
    src/core/DirWatcher.cpp
    src/ui/Theme.cpp
)
target_include_directories(smartcenter_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wil/include"
)
target_link_libraries(smartcenter_core PUBLIC
    sqlite3
    user32
    gdi32
    shell32
    shlwapi
    shcore
    ole32
    uuid
    advapi32
)
target_compile_definitions(smartcenter_core PUBLIC
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
)
if(MSVC)
    target_compile_options(smartcenter_core PRIVATE /W4 /permissive- /utf-8 /EHsc)
endif()

# ---------------------------------------------------------------------------
# SmartCenter Native Win32 Application
# ---------------------------------------------------------------------------
add_executable(SmartCenter WIN32
    src/main.cpp
    src/app/App.cpp
    src/ui/D2DContext.cpp
    src/ui/RetroDraw.cpp
    src/ui/AppBar.cpp
    src/ui/CabinetWindow.cpp
    src/ui/DrawerWindow.cpp
    src/ui/ShortcutsView.cpp
    src/ui/RemindersView.cpp
    src/ui/FloatingNoteWindow.cpp
    src/ui/CalendarView.cpp
    src/ui/AddressesView.cpp
    src/ui/Dialogs.cpp
    resources/SmartCenter.rc
    resources/SmartCenter.manifest
)
target_link_libraries(SmartCenter PRIVATE
    smartcenter_core
    d2d1
    dwrite
    windowscodecs
    comctl32
)
if(MSVC)
    target_compile_options(SmartCenter PRIVATE /W4 /permissive- /utf-8 /EHsc)
    # Manifest is already listed in sources; let CMake/mt embed it cleanly
endif()

# ---------------------------------------------------------------------------
# Automated Native Unit Tests
# ---------------------------------------------------------------------------
enable_testing()
add_executable(smartcenter_tests
    tests/storage_tests.cpp
)
target_link_libraries(smartcenter_tests PRIVATE smartcenter_core)
if(MSVC)
    target_compile_options(smartcenter_tests PRIVATE /W4 /permissive- /utf-8 /EHsc)
endif()
add_test(NAME StorageAndCoreTests COMMAND smartcenter_tests)
