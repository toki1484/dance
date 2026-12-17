#pragma once
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <ostream>
#include <string>

struct Launch {
    bool pc = false, system = false, diagnostic = false, d3d = false;
    Launch() {
        int count = 0;
        auto args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (!args)
            return;
        for (int i = 1; i < count; ++i) {
            std::wstring arg(args[i]);
            pc |= arg == L"--pc";
            system |= arg == L"--system-runtime";
            diagnostic |= arg == L"--check-3d";
            d3d |= arg == L"--d3d11";
        }
        LocalFree(args);
    }
};

// Select the installed SR runtime before the first OpenXR call. Never modify
// system settings or replace a developer's explicit runtime selection.
inline void preferSonyRuntime(std::ostream& log, bool system) {
    namespace fs = std::filesystem;
    if (system) {
        log << "Runtime selection: system requested\n";
        return;
    }
    if (GetEnvironmentVariableW(L"XR_RUNTIME_JSON", nullptr, 0)) {
        log << "Runtime selection: preserved XR_RUNTIME_JSON\n";
        return;
    }
    std::error_code err;
    wchar_t path[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILES, nullptr, SHGFP_TYPE_CURRENT, path)))
        return;
    auto sony = fs::path(path) / L"Sony/SpatialRealityDisplay/config/srd-openxr-runtime.json";
    sony.make_preferred();
    if (!fs::is_regular_file(sony, err)) {
        log << "Runtime selection: using current runtime (standard SR manifest not found)\n";
        return;
    }
    wchar_t runtime[32768]{};
    DWORD bytes = sizeof(runtime);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\OpenXR\\1", L"ActiveRuntime",
                     RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, runtime, &bytes) == ERROR_SUCCESS &&
        fs::is_regular_file(runtime, err)) {
        std::wstring name(runtime);
        std::transform(name.begin(), name.end(), name.begin(), [](wchar_t c) { return std::towlower(c); });
        if (name.find(L"sony") != name.npos || name.find(L"srd") != name.npos ||
            name.find(L"spatialrealitydisplay") != name.npos) {
            log << "Runtime selection: SR runtime already active\n";
            return;
        }
    }
    if (SetEnvironmentVariableW(L"XR_RUNTIME_JSON", sony.c_str()))
        log << "Runtime selection: requested Sony Spatial Reality Display (this process only)\n";
    else
        log << "Runtime selection: could not set process override, using current runtime\n";
}
