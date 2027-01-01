#pragma once

// ============================================================================
// saeot (새옷) Single-Source-of-Truth Version Macros
// ============================================================================
// The authoritative version lives in the repository root `VERSION` file.
// CMake (CMakeLists.txt) and MSBuild (src/ui/SaeotWinUI.vcxproj) read `VERSION`
// automatically and inject these unquoted tokens into BOTH C/C++ translation
// units and Win32 Resource Compiler (.rc) scripts.
// ============================================================================

#define SAEOT_PP_STR_A_IMPL(x) #x
#define SAEOT_PP_STR_A(x)      SAEOT_PP_STR_A_IMPL(x)
#define SAEOT_PP_WIDEN_IMPL(x) L##x
#define SAEOT_PP_WIDEN(x)      SAEOT_PP_WIDEN_IMPL(x)
#define SAEOT_PP_STR_W(x)      SAEOT_PP_WIDEN(SAEOT_PP_STR_A(x))

#ifndef SAEOT_VER_MAJOR
#error "SAEOT_VER_MAJOR is not defined; build via CMakeLists.txt or SaeotWinUI.vcxproj so the root VERSION file is injected."
#endif
#ifndef SAEOT_VER_MINOR
#define SAEOT_VER_MINOR 0
#endif
#ifndef SAEOT_VER_PATCH
#define SAEOT_VER_PATCH 0
#endif
#ifndef SAEOT_VER_FULL_TOK
#define SAEOT_VER_FULL_TOK 0.0.0
#endif
#ifndef SAEOT_VER_QUAD_TOK
#define SAEOT_VER_QUAD_TOK 0.0.0.0
#endif
#ifndef SAEOT_BUILD_CHANNEL_TOK
#define SAEOT_BUILD_CHANNEL_TOK release
#endif
#ifndef SAEOT_IS_BETA_BUILD
#define SAEOT_IS_BETA_BUILD 0
#endif

// Win32 VERSIONINFO (.rc) numeric & string fields
#define SAEOT_RC_FILEVERSION     SAEOT_VER_MAJOR,SAEOT_VER_MINOR,SAEOT_VER_PATCH,0
#define SAEOT_RC_PRODUCTVERSION  SAEOT_VER_MAJOR,SAEOT_VER_MINOR,SAEOT_VER_PATCH,0
#define SAEOT_RC_FILEVERSION_STR SAEOT_PP_STR_A(SAEOT_VER_QUAD_TOK)
#define SAEOT_RC_PRODUCTVER_STR  SAEOT_PP_STR_A(SAEOT_VER_FULL_TOK)

// Copyright metadata (single source of truth across RC, CLI, and UI)
#define SAEOT_COPYRIGHT_YEAR_A   "2026-2027"
#define SAEOT_COPYRIGHT_YEAR_W   L"2026-2027"
#define SAEOT_COPYRIGHT_A        "Copyright (c) 2026-2027 sky923 (saeot)"
#define SAEOT_COPYRIGHT_W        L"Copyright (c) 2026-2027 sky923 (saeot)"
#define SAEOT_COPYRIGHT_DISP_W   L"Copyright \x00A9 2026-2027 sky923 (saeot)"
#define SAEOT_RC_COPYRIGHT_STR   SAEOT_COPYRIGHT_A

// C / C++ version string constants
#ifndef SAEOT_FULL_VERSION_A
#define SAEOT_FULL_VERSION_A     SAEOT_PP_STR_A(SAEOT_VER_FULL_TOK)
#endif
#ifndef SAEOT_FULL_VERSION_W
#define SAEOT_FULL_VERSION_W     SAEOT_PP_STR_W(SAEOT_VER_FULL_TOK)
#endif
#ifndef SAEOT_BUILD_CHANNEL_A
#define SAEOT_BUILD_CHANNEL_A    SAEOT_PP_STR_A(SAEOT_BUILD_CHANNEL_TOK)
#endif
#ifndef SAEOT_BUILD_CHANNEL_W
#define SAEOT_BUILD_CHANNEL_W    SAEOT_PP_STR_W(SAEOT_BUILD_CHANNEL_TOK)
#endif
