#include "app.hpp"

extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
        SetProcessDPIAware();
    try {
        std::wstring exe(32768, L'\0');
        exe.resize(GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size())));
        fs::current_path(fs::path(exe).parent_path());
        const auto local = _wgetenv(L"LOCALAPPDATA");
        auto folder = (local ? fs::path(local) : fs::temp_directory_path()) / L"OrbitPop2";
        fs::create_directories(folder);
        storage::InstanceLock lock(folder);
        if (!lock) {
            MessageBoxW(nullptr,
                        lock.busy()
                            ? L"すでに Orbit Pop が起動しています。"
                            : L"保存フォルダーに書き込めません。アクセス権と空き容量を確認してください。",
                        title, MB_ICONWARNING);
            return 1;
        }
        std::ofstream log(folder / "session.log");
        Host host;
        host.open(instance, static_cast<HMONITOR>(mn1::previewMonitor()));
        App app(host, log, folder, readLaunch());
        app.loop();
        return 0;
    } catch (const fs::filesystem_error&) {
        MessageBoxW(nullptr, L"インストール先と保存先のアクセス権を確認してください。", title, MB_ICONERROR);
        return 1;
    } catch (const std::exception&) {
        MessageBoxW(nullptr,
                    L"実行を続けられません。ZIP の展開先、OpenGL 3.3 "
                    L"対応のドライバーと空きメモリを確認してください。",
                    title, MB_ICONERROR);
        return 1;
    }
}
