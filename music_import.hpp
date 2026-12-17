#pragma once
#include "music_library.hpp"
#include "audio_mf.hpp"
#include <windows.h>
#include <commdlg.h>
#include <future>
#include <chrono>

namespace localmusic {
inline std::vector<fs::path> browse(HWND owner) {
    std::vector<wchar_t> names(65536);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = owner;
    ofn.lpstrFile = names.data();
    ofn.nMaxFile = DWORD(names.size());
    ofn.lpstrTitle = L"遊びたい曲を選択";
    ofn.lpstrFilter = L"音楽ファイル\0*.mp3;*.wav;*.flac;*.ogg;*.m4a;*.aac;*.wma\0\0";
    ofn.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST |
                OFN_ALLOWMULTISELECT | OFN_HIDEREADONLY | OFN_DONTADDTORECENT;
    if (!GetOpenFileNameW(&ofn)) {
        if (CommDlgExtendedError())
            MessageBoxW(owner, L"音楽ファイルを選べませんでした。曲をウィンドウにドロップしてください。",
                        L"Orbit Pop", MB_ICONWARNING);
        return {};
    }
    fs::path first(names.data());
    const wchar_t* p = names.data() + wcslen(names.data()) + 1;
    if (!*p)
        return {first};
    std::vector<fs::path> files;
    for (; *p; p += wcslen(p) + 1)
        files.push_back(first / p);
    return files;
}

// One bounded worker. Scrolling through a page only schedules the latest
// selection after the current decode, and never blocks the OpenXR render loop.
class Importer {
    std::future<std::unique_ptr<Track>> job;
    fs::path loading;

  public:
    void update(Library& lib, std::ostream& log) {
        if (job.valid()) {
            if (job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            bool selected = lib.active && loading == lib.files[lib.index];
            try {
                auto loaded = job.get();
                if (selected)
                    lib.track = std::move(loaded);
            } catch (const std::exception& e) {
                log << "Audio import: " << e.what() << std::endl;
                if (selected) {
                    lib.queued = false;
                    lib.failed = true;
                }
            }
        }
        if (!lib.active || lib.track || lib.failed)
            return;
        loading = lib.files[lib.index];
        job = std::async(std::launch::async, [path = loading] {
            auto pcm = supported(path) ? decode(path) : decodeMediaFoundation(path);
            return std::make_unique<Track>(std::move(pcm));
        });
    }
};
} // namespace localmusic
