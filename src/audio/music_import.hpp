#pragma once
#include "music_library.hpp"
#include "audio_mf.hpp"
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#endif
#include <future>
#include <chrono>

namespace localmusic {
#ifdef _WIN32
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

#endif

// Only the render thread touches Library. A worker owns its path and shares
// a cancellation flag. Reselecting the same path starts a new generation.
class Importer {
    std::future<std::unique_ptr<Track>> job;
    std::shared_ptr<Cancellation> current;

    static void failed(Library& lib, std::ostream& log, const char* category) {
        lib.queued = false;
        lib.failed = true;
        log << "Audio import: " << category << std::endl;
    }

  public:
    ~Importer() { cancel(); }
    void cancel() noexcept {
        if (current)
            current->cancel();
    }
    struct Launch {
        auto operator()(fs::path path, std::shared_ptr<Cancellation> stop) const {
            return std::async(std::launch::async, [path = std::move(path), stop] {
                stop->check();
#ifdef _WIN32
                auto pcm = supported(path) ? decode(path, *stop) : decodeMediaFoundation(path, *stop);
#else
                auto pcm = decode(path, *stop);
#endif
                return std::make_unique<Track>(std::move(pcm), *stop);
            });
        }
    };

    template <class Start = Launch> void update(Library& lib, std::ostream& log, Start start = {}) {
        if (job.valid()) {
            if (job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            if (current->stopped()) {
                // Discard stale values and exceptions even on an A -> B -> A selection.
                job = {};
            } else {
                try {
                    lib.track = job.get();
                } catch (const AudioError& e) {
                    failed(lib, log, e.what());
                } catch (const std::invalid_argument&) {
                    failed(lib, log, "Invalid duration or no playable notes");
                } catch (const std::system_error&) {
                    failed(lib, log, "Cannot access local file");
                } catch (const std::bad_alloc&) {
                    failed(lib, log, "Insufficient memory");
                } catch (...) {
                    failed(lib, log, "Cannot import recording");
                }
            }
            current.reset();
        }
        if (!lib.active || lib.track || lib.failed)
            return;
        try {
            current = std::make_shared<Cancellation>();
            lib.pending = current;
            job = start(lib.files.at(lib.index), current);
        } catch (...) {
            current.reset();
            failed(lib, log, "Cannot start worker");
        }
    }
};
} // namespace localmusic
