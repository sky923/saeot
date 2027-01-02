cmake_minimum_required(VERSION 3.25)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
cmake_policy(SET CMP0141 NEW)
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")

# Single Source of Truth version file at repository root (`VERSION`).
# Editing `VERSION` automatically reconfigures CMake and propagates to all
# C++ translation units, Win32 .rc resources, CLI, UI, and packages.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" SAEOT_VERSION_FILE_RAW)
string(STRIP "${SAEOT_VERSION_FILE_RAW}" SAEOT_VERSION_FILE_RAW)
if(NOT SAEOT_VERSION_FILE_RAW MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)(-[0-9A-Za-z.-]+)?$")
    message(FATAL_ERROR "Invalid SemVer in root VERSION file: '${SAEOT_VERSION_FILE_RAW}'")
endif()
set(SAEOT_FILE_BASE_VERSION "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3}")

project(saeot VERSION ${SAEOT_FILE_BASE_VERSION} LANGUAGES C CXX)

set(SAEOT_FULL_VERSION "" CACHE STRING "Optional full SemVer override (leave empty to read from root VERSION file)")
if(SAEOT_FULL_VERSION STREQUAL "")
    set(SAEOT_EFFECTIVE_VERSION "${SAEOT_VERSION_FILE_RAW}")
else()
    set(SAEOT_EFFECTIVE_VERSION "${SAEOT_FULL_VERSION}")
endif()
if(NOT SAEOT_EFFECTIVE_VERSION MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)(-[0-9A-Za-z.-]+)?$")
    message(FATAL_ERROR "Invalid effective version: '${SAEOT_EFFECTIVE_VERSION}'")
endif()
set(SAEOT_VER_MAJOR "${CMAKE_MATCH_1}")
set(SAEOT_VER_MINOR "${CMAKE_MATCH_2}")
set(SAEOT_VER_PATCH "${CMAKE_MATCH_3}")
set(SAEOT_VER_QUAD  "${SAEOT_VER_MAJOR}.${SAEOT_VER_MINOR}.${SAEOT_VER_PATCH}.0")

set(SAEOT_BUILD_CHANNEL "" CACHE STRING "Build channel: release (master/stable) or beta (develop/unstable)")
if(SAEOT_BUILD_CHANNEL STREQUAL "")
    if(SAEOT_EFFECTIVE_VERSION MATCHES "-")
        set(SAEOT_EFFECTIVE_CHANNEL "beta")
    else()
        set(SAEOT_EFFECTIVE_CHANNEL "release")
    endif()
else()
    string(TOLOWER "${SAEOT_BUILD_CHANNEL}" SAEOT_EFFECTIVE_CHANNEL)
endif()
if(SAEOT_EFFECTIVE_CHANNEL STREQUAL "beta")
    set(SAEOT_IS_BETA_NUM 1)
else()
    set(SAEOT_EFFECTIVE_CHANNEL "release")
    set(SAEOT_IS_BETA_NUM 0)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Detect target architecture (x64, x86, arm64) cleanly across MSVC/Ninja/VS generators
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" SAEOT_PROC_LOWER)
if(SAEOT_PROC_LOWER MATCHES "arm64|aarch64" OR CMAKE_GENERATOR_PLATFORM MATCHES "^[Aa][Rr][Mm]64$")
    set(SAEOT_ARCH_ARM64 TRUE)
    set(SAEOT_ARCH_NAME "arm64")
    set(SAEOT_HOOK_NAME "saeot_hookarm64")
elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(SAEOT_ARCH_X64 TRUE)
    set(SAEOT_ARCH_NAME "x64")
    set(SAEOT_HOOK_NAME "saeot_hook64")
else()
    set(SAEOT_ARCH_X86 TRUE)
    set(SAEOT_ARCH_NAME "x86")
    set(SAEOT_HOOK_NAME "saeot_hook32")
endif()

message(STATUS "Configuring saeot (새옷) v${SAEOT_EFFECTIVE_VERSION} [${SAEOT_EFFECTIVE_CHANNEL}] for Windows 11 [${SAEOT_ARCH_NAME}]")

# Force static MSVC CRT (/MT) across all targets including FreeType and MinHook
# so injected hook DLLs have ZERO external VC++ runtime DLL dependencies!
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/W3 /EHsc /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN)
    add_compile_options($<$<CONFIG:Release>:/O2>)
endif()

# ============================================================================
# Third-Party Dependencies (Static builds, zero external DLL dependencies)
# ============================================================================
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
set(SKIP_INSTALL_ALL ON CACHE BOOL "" FORCE)

add_subdirectory(third_party/freetype EXCLUDE_FROM_ALL)
if(NOT SAEOT_ARCH_ARM64)
    # Build MinHook directly with our atomic EnableHookLL implementation (src/hook/minhook_hook_atomic.c)
    # using InterlockedExchange64 / InterlockedExchange16 while keeping the third_party/minhook
    # submodule 100% pristine for deterministic CI and local builds!
    set(SAEOT_MINHOOK_HDE_SRC
        "$<IF:$<EQUAL:${CMAKE_SIZEOF_VOID_P},8>,${CMAKE_CURRENT_SOURCE_DIR}/third_party/minhook/src/hde/hde64.c,${CMAKE_CURRENT_SOURCE_DIR}/third_party/minhook/src/hde/hde32.c>"
    )
    add_library(minhook STATIC
        third_party/minhook/src/buffer.c
        src/hook/minhook_hook_atomic.c
        third_party/minhook/src/trampoline.c
        ${SAEOT_MINHOOK_HDE_SRC}
    )
    target_include_directories(minhook PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/minhook/include
    )
    target_include_directories(minhook PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/minhook/src
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/minhook/src/hde
    )
endif()

# ============================================================================
# Common Library (IPC, Config, Persistence, i18n, Safety, Watchdog, ACL)
# ============================================================================
add_library(saeot_common STATIC
    src/common/saeot_version.h
    src/common/saeot_shared.h
    src/common/saeot_shared.cpp
    src/common/saeot_perf_ipc.h
    src/common/saeot_perf_ipc.cpp
    src/common/saeot_config.h
    src/common/saeot_config.cpp
    src/common/saeot_safety.h
    src/common/saeot_safety.cpp
    src/common/saeot_diag.h
    src/common/saeot_diag.cpp
    src/common/saeot_diag_layout.h
    src/common/saeot_gdi_scaling.h
    src/common/saeot_nfd.h
    src/common/saeot_nfd.cpp
    src/common/saeot_i18n.h
    src/common/saeot_i18n.cpp
    src/common/saeot_i18n_ja.cpp
    src/common/saeot_i18n_zh.cpp
    src/common/saeot_i18n_zh_tw.cpp
    src/common/saeot_process_probe.h
    src/common/saeot_process_probe.cpp
    src/common/saeot_psreadline_compat.h
    src/common/saeot_symbols_font.h
    src/common/saeot_symbols_font.cpp
    src/common/saeot_font_sub.h
    src/common/saeot_font_sub.cpp
    src/common/saeot_mac_input.h
    src/common/saeot_mac_input.cpp
    src/common/saeot_ide_bridge.h
    src/common/saeot_ide_bridge.cpp
    src/common/saeot_app_aa.h
    src/common/saeot_app_aa.cpp
    src/common/saeot_system_icons.h
    src/common/saeot_system_icons.cpp
    src/common/saeot_titlebar_layout.h
    src/common/saeot_tray_icon.h
    src/common/saeot_tray_icon.cpp
)
target_include_directories(saeot_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(saeot_common PUBLIC
    SAEOT_VER_MAJOR=${SAEOT_VER_MAJOR}
    SAEOT_VER_MINOR=${SAEOT_VER_MINOR}
    SAEOT_VER_PATCH=${SAEOT_VER_PATCH}
    SAEOT_VER_FULL_TOK=${SAEOT_EFFECTIVE_VERSION}
    SAEOT_VER_QUAD_TOK=${SAEOT_VER_QUAD}
    SAEOT_BUILD_CHANNEL_TOK=${SAEOT_EFFECTIVE_CHANNEL}
    SAEOT_IS_BETA_BUILD=${SAEOT_IS_BETA_NUM}
)
target_link_libraries(saeot_common PUBLIC advapi32 shell32 user32 gdi32)

# ============================================================================
# Updater & Task-Broker Library (GitHub Releases, SHA-256, Task Scheduler COM)
# Kept separate from saeot_common so saeot_hook DLLs never import winhttp/bcrypt/ole32!
# ============================================================================
add_library(saeot_updater STATIC
    src/common/saeot_updater.h
    src/common/saeot_updater.cpp
    src/common/saeot_perf_monitor.h
    src/common/saeot_perf_monitor.cpp
    src/common/saeot_snake_game.h
    src/common/saeot_snake_game.cpp
    src/common/saeot_task_broker.h
    src/common/saeot_task_broker.cpp
)
target_include_directories(saeot_updater PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(saeot_updater PUBLIC saeot_common winhttp bcrypt ole32 oleaut32 taskschd)

# ============================================================================
# Core macOS FreeType Engine Library
# ============================================================================
add_library(saeot_engine STATIC
    src/engine/macos_blending.h
    src/engine/macos_blending.cpp
    src/engine/macos_color_emoji.h
    src/engine/macos_color_emoji.cpp
    src/engine/macos_freetype_engine.h
    src/engine/macos_freetype_engine.cpp
)
target_include_directories(saeot_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(saeot_engine PUBLIC saeot_common freetype)

# ============================================================================
# Injected Hook DLL (saeot_hook64 / saeot_hook32 / saeot_hookarm64)
# ============================================================================
set(SAEOT_HOOK_SOURCES
    src/hook/saeot_hook_api.h
    src/hook/hook_state.h
    src/hook/hook_state.cpp
    src/hook/gdi_hook.h
    src/hook/gdi_hook.cpp
    src/hook/conhost_layout.h
    src/hook/dwrite_hook.h
    src/hook/dwrite_hook.cpp
    src/hook/chromium_pua_hook.h
    src/hook/chromium_pua_hook.cpp
    src/hook/d2d_gdiplus_hook.h
    src/hook/d2d_gdiplus_hook.cpp
    src/hook/freetype_hook.h
    src/hook/freetype_hook.cpp
    src/hook/titlebar_hook.h
    src/hook/titlebar_hook.cpp
    src/hook/tsf_subword_hook.h
    src/hook/tsf_subword_hook.cpp
    src/hook/process_hook.h
    src/hook/process_hook.cpp
    src/hook/psreadline_hook.h
    src/hook/psreadline_hook.cpp
    src/hook/dllmain.cpp
    src/hook/saeot_hook.rc
)
if(SAEOT_ARCH_ARM64)
    list(APPEND SAEOT_HOOK_SOURCES src/hook/arm64_reloc.h src/hook/arm64_hook.cpp)
endif()

add_library(${SAEOT_HOOK_NAME} SHARED ${SAEOT_HOOK_SOURCES})
target_compile_definitions(${SAEOT_HOOK_NAME} PRIVATE
    SAEOT_HOOK_RC_NAME="${SAEOT_HOOK_NAME}"
    SAEOT_HOOK_RC_FILE="${SAEOT_HOOK_NAME}.dll"
)
if(SAEOT_ARCH_ARM64)
    target_link_libraries(${SAEOT_HOOK_NAME} PRIVATE saeot_engine saeot_common gdi32 user32 advapi32)
else()
    target_link_libraries(${SAEOT_HOOK_NAME} PRIVATE saeot_engine saeot_common minhook gdi32 user32 advapi32)
    if(MSVC)
        # Mark x64/x86 hook DLLs Hardware-enforced Stack Protection (Intel CET / AMD Shadow Stack)
        # compatible so modern Windows 11 24H2+ / Microsoft 365 v26xx CET-enabled hosts load them cleanly!
        target_link_options(${SAEOT_HOOK_NAME} PRIVATE /CETCOMPAT)
    endif()
endif()

# ============================================================================
# Shared System Setup / Install / Uninstall Core Library
# Linked by both saeot_setup.exe bootstrapper and WinUI 3 saeot_tray.exe (--setup-wizard)
# ============================================================================
add_library(saeot_setup_core STATIC
    src/setup/setup_core.h
    src/setup/setup_core.cpp
)
target_include_directories(saeot_setup_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(saeot_setup_core PUBLIC saeot_updater saeot_common cabinet ole32 shell32 user32 advapi32)

# ============================================================================
# Architecture-Specific Executables
# ============================================================================
# All 3 architectures (x64, x86, arm64) build standalone saeot_svc, saeot_cli,
# saeot_setup (WinUI 3 self-extracting bootstrapper), and saeot_tests.
# WinUI 3 C++/WinRT saeot_tray.exe is built by src/ui/SaeotWinUI.vcxproj (linked
# directly against the /MT static libraries built here).
# x86 additionally builds saeot_helper32 for WoW64 injection from x64/arm64 hosts.
add_executable(saeot_svc WIN32
    src/service/injector.h
    src/service/injector.cpp
    src/service/mac_input_engine.h
    src/service/mac_input_engine.cpp
    src/service/process_monitor.h
    src/service/process_monitor.cpp
    src/service/main.cpp
    src/service/saeot_svc.rc
)
target_link_libraries(saeot_svc PRIVATE saeot_common user32 advapi32 ole32 oleaut32 uiautomationcore)
if(MSVC)
    target_link_options(saeot_svc PRIVATE /MANIFEST:NO)
endif()

add_executable(saeot_cli
    src/cli/main.cpp
    src/cli/saeot_cli.rc
)
target_link_libraries(saeot_cli PRIVATE saeot_setup_core saeot_updater saeot_common user32 advapi32)
if(MSVC)
    target_link_options(saeot_cli PRIVATE "/MANIFESTUAC:level='requireAdministrator' uiAccess='false'")
endif()

add_executable(saeot_setup WIN32
    src/setup/main.cpp
    src/setup/saeot_setup.rc
)
target_link_libraries(saeot_setup PRIVATE saeot_setup_core saeot_updater saeot_common cabinet dwmapi ole32 shell32 user32 gdi32 advapi32)
if(MSVC)
    target_link_options(saeot_setup PRIVATE /MANIFEST:NO)
endif()

add_executable(saeot_tests
    tests/saeot_tests.cpp
)
target_link_libraries(saeot_tests PRIVATE saeot_engine saeot_setup_core saeot_updater saeot_common user32 gdi32 d2d1 dwrite uxtheme usp10 ole32 windowscodecs)
add_dependencies(saeot_tests ${SAEOT_HOOK_NAME})

if(SAEOT_ARCH_X86)
    add_executable(saeot_helper32 WIN32
        src/service/injector.h
        src/service/injector.cpp
        src/service/helper32_main.cpp
        src/service/saeot_helper32.rc
    )
    target_link_libraries(saeot_helper32 PRIVATE saeot_common user32 shell32 advapi32)
    if(MSVC)
        target_link_options(saeot_helper32 PRIVATE /MANIFEST:NO)
    endif()
endif()
