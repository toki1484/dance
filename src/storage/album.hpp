#pragma once
#include "storage/persistence.hpp"
#include <bitset>
#include <optional>

inline constexpr unsigned loveMedal = 1, beatMedal = 2, starMedal = 4;

// Medals belong to a recording across all difficulties. Keep local audio
// keys in a separate namespace, including key zero and the full uint64 range.
struct Album {
    bool sound = true;

    unsigned medals(int song, std::optional<uint64_t> local = {}) const {
        if (local) {
            auto it = tracks.find(*local);
            return it == tracks.end() ? 0 : it->second;
        }
        return validSong(song) ? builtIn[song] : 0;
    }

    unsigned earn(int song, std::optional<uint64_t> local, unsigned bits) {
        if ((!local && !validSong(song)) || !bits || (bits & ~all))
            return 0;
        unsigned& current = local ? tracks[*local] : builtIn[song];
        unsigned added = bits & ~current;
        current |= bits;
        return added;
    }

    int total() const {
        int result = 0;
        for (auto bits : builtIn)
            result += int(std::bitset<3>(bits).count());
        return result;
    }

    bool recovered() const { return restored; }

    bool load(const std::filesystem::path& file) {
        if (file.empty())
            return false;
        Album primary, backup;
        primary.path = file;
        bool good = primary.read(file);
        bool fallback = backup.read(primary.backupPath());
        if (!primary.header)
            primary.sound = backup.sound;
        primary.initialSound = primary.sound;
        bool lost = primary.merge(backup);
        if (lost && good && primary.header && !primary.restored)
            good = preserve(file);
        primary.restored |= lost || backup.restored || (!primary.header && backup.header);
        primary.writable = good && fallback;
        *this = std::move(primary);
        return writable;
    }

    bool save() {
        if (path.empty())
            return false;
        if (!writable) {
            Album retry;
            if (!retry.load(path))
                return false;
            merge(retry);
            if (sound == initialSound)
                sound = retry.sound;
            restored |= retry.restored;
            writable = true;
        }
        auto write = [&](std::ostream& out) {
            out << "ALBUM_V1 " << int(sound) << '\n';
            size_t count = tracks.size();
            for (size_t i = 0; i < builtIn.size(); ++i)
                if (builtIn[i]) {
                    out << "SONG " << i << ' ' << builtIn[i] << '\n';
                    ++count;
                }
            for (auto [key, bits] : tracks)
                out << "LOCAL " << key << ' ' << bits << '\n';
            out << "END " << count << '\n';
        };
        // Refresh the mirror only after a complete primary has been installed.
        return storage::atomicWrite(path, write) && storage::atomicWrite(backupPath(), write);
    }

  private:
    static constexpr unsigned all = loveMedal | beatMedal | starMedal;
    std::array<unsigned, 10> builtIn{};
    std::map<uint64_t, unsigned> tracks;
    std::filesystem::path path;
    bool header = false, restored = false, writable = false, initialSound = true;
    bool validSong(int i) const { return i >= 0 && size_t(i) < builtIn.size(); }
    std::filesystem::path backupPath() const {
        auto p = path;
        p += ".bak";
        return p;
    }

    bool merge(const Album& other) {
        unsigned added = 0;
        for (size_t i = 0; i < builtIn.size(); ++i)
            added |= earn(int(i), {}, other.builtIn[i]);
        for (auto [key, bits] : other.tracks)
            added |= earn(0, key, bits);
        return added != 0;
    }

    static bool preserve(const std::filesystem::path& source) {
        std::error_code ec;
        auto copy = source;
        copy += ".corrupt-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        return std::filesystem::copy_file(source, copy, ec);
    }

    // Salvage independent rows and keep damaged bytes before allowing any
    // replacement. The final count also detects a clean cut between records.
    bool read(const std::filesystem::path& source) {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (!fs::exists(source, ec))
            return !ec;
        if (!fs::is_regular_file(source, ec) || fs::file_size(source, ec) > 16 * 1024 * 1024 || ec)
            return false;
        std::ifstream in(source, std::ios::binary);
        if (!in)
            return false;
        size_t count = 0;
        bool first = true, end = false, valid = true;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (first) {
                first = false;
                // A truncated V1 header can be repaired. Never replace a newer format.
                if (line.rfind("ALBUM_V", 0) == 0 && line.size() > 7 &&
                    line.substr(0, line.find(' ')) != "ALBUM_V1")
                    return false;
                header = line == "ALBUM_V1 0" || line == "ALBUM_V1 1";
                if (header) {
                    sound = line.back() == '1';
                    continue;
                }
            }
            if (end || line.size() > 64) {
                valid = false;
                continue;
            }
            if (line == "END " + std::to_string(count)) {
                end = true;
                continue;
            }
            std::istringstream row(line);
            std::string tag, token, extra;
            int bits;
            if (!(row >> tag >> token >> bits) || row >> extra || bits <= 0 || bits > int(all)) {
                valid = false;
                continue;
            }
            uint64_t id;
            auto limit = token.data() + token.size();
            auto parsed = std::from_chars(token.data(), limit, id);
            if (parsed.ec != std::errc{} || parsed.ptr != limit ||
                (tag != "LOCAL" && (tag != "SONG" || id >= builtIn.size()))) {
                valid = false;
                continue;
            }
            unsigned& value = tag == "LOCAL" ? tracks[id] : builtIn[size_t(id)];
            valid &= value == 0;
            value |= unsigned(bits);
            ++count;
        }
        if (in.bad() || !in.eof())
            return false;
        if (valid && header && end)
            return true;
        in.close();
        restored = true;
        return preserve(source);
    }
};
