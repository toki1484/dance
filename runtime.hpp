#pragma once
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <ostream>
#include <string>

#include "launch.hpp"
#include "third_party/MN1Kit/runtime/include/display.hpp"

inline Launch readLaunch() {
    Launch launch;
    int count = 0;
    if (auto args = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int i = 1; i < count; ++i)
            launch.option(args[i]);
        LocalFree(args);
    }
    return launch;
}

// Orbit Pop and the bundled calibration app must use the same binding.
// Keep the requested preference for reconnects even if a fallback was needed.
inline std::unique_ptr<mn1::Session> openStereo(std::ostream& log, const char* app,
                                                mn1::Backend preferred, mn1::Backend& active) {
    auto start = [&](mn1::Backend api) {
        auto session = std::make_unique<mn1::Session>(log, app, api);
        active = api;
        return session;
    };
    log << "MN1 stereo array, preferred binding: " << backendName(preferred) << std::endl;
    try {
        return start(preferred);
    } catch (const hi::mn1::WrongTarget&) {
        throw;
    } catch (const std::exception& e) {
        if (auto xr = dynamic_cast<const hi::XrFailure*>(&e)) {
            if (xr->code == XR_ERROR_RUNTIME_UNAVAILABLE ||
                xr->code == XR_ERROR_FORM_FACTOR_UNAVAILABLE ||
                xr->code == XR_ERROR_FORM_FACTOR_UNSUPPORTED)
                throw;
        }
        auto backup = alternate(preferred);
        log << "Initial graphics path failed: " << e.what() << "; trying " << backendName(backup) << std::endl;
        return start(backup);
    }
}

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
