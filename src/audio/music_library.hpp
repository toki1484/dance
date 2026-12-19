#pragma once
#include "storage/local_path.hpp"
#include "audio_decode.hpp"
#include "local_chart.hpp"
#include "storage/scores.hpp"
#include <filesystem>
#include <fstream>
#include <memory>

namespace localmusic {
namespace fs = std::filesystem;

inline bool accepts(const fs::path& path) {
    if (supported(path))
        return true;
#ifdef _WIN32
    auto ext = path.extension().wstring();
    return !_wcsicmp(ext.c_str(), L".m4a") || !_wcsicmp(ext.c_str(), L".aac") ||
           !_wcsicmp(ext.c_str(), L".wma");
#else
    return false;
#endif
}

// The song, chart times and high score identifier come from the same decode.
// Keep one copy of the recording for all three charts and retries.
struct Track {
    Analysis analysis;
    uint64_t key = 14695981039346656037ull;
    double duration = 0;
    std::shared_ptr<const std::vector<int16_t>> audio;
    explicit Track(std::vector<int16_t> pcm, const Cancellation& stop = {}) : analysis(analyze(pcm, stop)) {
        duration = double(pcm.size() / 2) / rate;
        for (size_t i = 0; i < pcm.size(); ++i) {
            if ((i & 0xffff) == 0)
                stop.check();
            key = (key ^ uint16_t(pcm[i])) * 1099511628211ull;
        }
        const double unit = rate * 60. / analysis.bpm;
        const auto lead = size_t(std::lround(4 * unit));
        // Preserve the complete recording, then allow a final judgement and
        // extra device time for the largest positive calibration offset.
        stop.check();
        auto data = std::make_shared<std::vector<int16_t>>();
        const size_t total = 2 * lead + pcm.size() + 3 * rate;
        if (pcm.capacity() >= total) {
            // Both decoders reserve this margin. Reuse their allocation.
            pcm.insert(pcm.begin(), 2 * lead, int16_t{});
            pcm.resize(total);
            *data = std::move(pcm);
        } else {
            // Direct callers can supply an unreserved vector. Never let
            // geometric growth allocate twice the required output size.
            data->resize(total);
            std::copy(pcm.begin(), pcm.end(), data->begin() + 2 * lead);
        }
        stop.check();
        for (int i = 0; i < 4; ++i) {
            size_t at = size_t(std::lround(i * unit));
            for (int k = 0; k < rate / 18; ++k) {
                double t = double(k) / rate;
                auto tick = int16_t(6800 * sin(circleRad * (i ? 880 : 1320) * t) * exp(-96 * t));
                (*data)[2 * (at + k)] = (*data)[2 * (at + k) + 1] = tick;
            }
        }
        audio = std::move(data);
        for (auto& notes : analysis.charts) {
            if (notes.empty())
                throw std::invalid_argument("No playable notes");
            for (auto& n : notes)
                n.beat += 4;
        }
    }
    void start(Game& game) const {
        Game play;
        play.id = game.id; // keep the current built-in selection when switching back
        play.difficulty = game.difficulty;
        play.localBpm = analysis.bpm;
        play.highlights = analysis.highlights;
        play.localStyle = int(key % 10);
        play.variant = 1 + int((key / 10) % 15);
        play.musicEnd = 4 + duration * play.localBpm / 60;
        play.prepareGates();
        play.finishBeat = play.musicEnd + play.localBpm / 60;
        play.notes = analysis.charts.at(play.difficulty);
        game = std::move(play);
    }
};

// The automatic Music/ scan never copies or moves a file. Only explicit
// imports outside it are remembered as UTF-8 paths, one per line.
struct Library {
    std::vector<fs::path> files;
    size_t automatic = 0;
    int index = 0;
    bool active = false, failed = false, queued = false;
    LocalRecords records;
    std::unique_ptr<Track> track;
    std::weak_ptr<Cancellation> pending;
    int count() const { return int(files.size()); }
    int best(int level) const {
        if (track) {
            auto record = records.find(track->key);
            if (record != records.end())
                return record->second[level];
        }
        return 0;
    }
    int add(const fs::path& file) {
        if (!accepts(file))
            return -1;
        std::error_code ec;
        auto path = fs::absolute(file, ec).lexically_normal();
        if (ec || !path.is_absolute() || (path.has_root_name() && path.root_name().native().size() > 2))
            return -1;
        auto it = std::find_if(files.begin(), files.end(), [&](const fs::path& p) {
#ifdef _WIN32
            return !_wcsicmp(path.c_str(), p.c_str());
#else
            return path == p;
#endif
        });
        if (it != files.end())
            return int(it - files.begin());
        files.push_back(std::move(path));
        return count() - 1;
    }
    void restore(const fs::path& directory, std::istream& saved) {
        std::error_code ec;
        if (storage::isLocal(directory, true)) {
            for (fs::directory_iterator it(directory, ec), end; it != end; it.increment(ec))
                if (accepts(it->path()) && storage::isLocal(it->path()))
                    files.push_back(fs::absolute(it->path()).lexically_normal());
        }
        std::sort(files.begin(), files.end());
        automatic = files.size();
        std::string line;
        while (std::getline(saved, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty() || line.size() > 131072 || line.find('\0') != std::string::npos)
                continue;
            try {
                auto file = fs::u8path(line);
                if (file.is_absolute())
                    add(file);
            } catch (const fs::filesystem_error&) {
                // Ignore a malformed path without losing other references.
            }
        }
    }
    void write(std::ostream& out) const {
        for (size_t i = automatic; i < files.size(); ++i)
            out << files[i].u8string() << '\n';
    }
    void select(int i) {
        if (auto current = pending.lock())
            current->cancel();
        active = i >= 0 && i < count();
        if (active)
            index = i;
        queued = failed = false;
        track.reset();
    }
    void forget() {
        if (!active || size_t(index) < automatic)
            return;
        files.erase(files.begin() + index);
        index = std::min(index, std::max(0, count() - 1));
        select(files.empty() ? -1 : index);
    }
};
} // namespace localmusic
