#pragma once
#include "avatar_source.hpp"
#include <algorithm>
#include <cwchar>

// Only the last successful choice is remembered. The application never
// needs a copy of a user's model in its installation or save directory.
struct AvatarLibrary {
    using Path = std::filesystem::path;
    std::vector<Path> files{"assets/Melo.vrm", "assets/Seren.vrm", "assets/Lumi.vrm"};
    static constexpr int bundled = 3;

    static bool accepts(const Path& file) {
        auto ext = file.extension().u8string();
        for (auto& c : ext)
            if (c >= 'A' && c <= 'Z')
                c += 'a' - 'A';
        return ext == ".vrm" || (ext == ".zip" && isXynaName(file));
    }
    static bool same(const Path& a, const Path& b) {
#ifdef _WIN32
        return !_wcsicmp(a.c_str(), b.c_str());
#else
        return a == b;
#endif
    }
    int count() const { return int(files.size()); }
    int find(const Path& path) const {
        for (int i = 0; i < count(); ++i)
            if (same(std::filesystem::absolute(files[i]).lexically_normal(), path))
                return i;
        return -1;
    }
    int add(const Path& file) {
        auto path = file.lexically_normal();
        if (!path.is_absolute() || !accepts(path) || !storage::isLocal(path))
            return -1;
        int index = find(path);
        if (index >= 0)
            return index;
        files.push_back(std::move(path));
        return count() - 1;
    }
    void write(std::ostream& out, int index) const {
        out << files.at(index).generic_u8string() << '\n';
    }
    int preference(std::istream& saved) {
        std::string line;
        if (!std::getline(saved, line) || line.size() > 131072 || line.find('\0') != std::string::npos)
            return -1;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            return -1;
        try {
            Path path = std::filesystem::u8path(line).lexically_normal();
            if (path.is_absolute())
                return add(path);
            // Relative references may only name already discovered entries.
            // Built-in paths use '/' but Windows normalizes saved names to '\'.
            for (int i = 0; i < count(); ++i)
                if (same(path, files[i].lexically_normal()))
                    return i;
        } catch (const std::filesystem::filesystem_error&) {
            // A corrupt setting must not prevent launching the game.
        }
        return -1;
    }

    // The working directory is the EXE directory. Relative entries survive
    // an upgrade into another folder with the same bundled/avatars layout.
    template <class Load> int start(std::istream& saved, Load load) {
        namespace fs = std::filesystem;
        std::vector<Path> candidates;
        for (const auto& folder : {Path("avatars"), Path(".")}) {
            if (!storage::isLocal(folder, true))
                continue;
            auto first = candidates.size();
            std::error_code ec;
            for (fs::directory_iterator it(folder, ec), end; it != end; it.increment(ec)) {
                auto file = it->path().lexically_normal();
                if (!accepts(file) || !storage::isLocal(file))
                    continue;
                if (isXynaName(file))
                    candidates.push_back(file);
                else if (folder == "avatars")
                    files.push_back(file);
            }
            std::sort(candidates.begin() + first, candidates.end());
        }
        std::sort(files.begin() + bundled, files.end());
        int firstXyna = count();
        files.insert(files.end(), candidates.begin(), candidates.end());
        int discovered = count();
        int savedIndex = preference(saved);
        if (savedIndex >= 0 && load(files[savedIndex]))
            return savedIndex;
        if (count() > discovered)
            files.pop_back(); // failed external file
        for (int i = firstXyna; i < count(); ++i)
            if (i != savedIndex && load(files[i]))
                return i;
        for (int i = bundled; i < firstXyna; ++i)
            if (i != savedIndex && same(files[i].filename(), "default.vrm") && load(files[i]))
                return i;
        if (!load(files[0]))
            throw std::runtime_error("Cannot load assets/Melo.vrm");
        return 0;
    }
};
