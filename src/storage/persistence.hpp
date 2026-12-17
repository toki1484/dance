#pragma once
#include "storage/scores.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace storage {
namespace fs = std::filesystem;

// Keep this object alive from before opening the log until the last save.
// Ownership belongs to the open handle, so a crash cannot leave a stale lock.
class InstanceLock {
#ifdef _WIN32
    HANDLE handle = INVALID_HANDLE_VALUE;
#else
    int handle = -1;
#endif
    bool occupied = false;

  public:
    explicit InstanceLock(const fs::path& folder) {
        auto path = folder / "session.lock";
#ifdef _WIN32
        handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            occupied = GetLastError() == ERROR_SHARING_VIOLATION;
#else
        handle = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (handle >= 0 && flock(handle, LOCK_EX | LOCK_NB) != 0) {
            occupied = errno == EWOULDBLOCK;
            close(handle);
            handle = -1;
        }
#endif
    }
    InstanceLock(const InstanceLock&) = delete;
    InstanceLock& operator=(const InstanceLock&) = delete;
    explicit operator bool() const {
#ifdef _WIN32
        return handle != INVALID_HANDLE_VALUE;
#else
        return handle >= 0;
#endif
    }
    bool busy() const { return occupied; }
    ~InstanceLock() {
        if (*this) {
#ifdef _WIN32
            CloseHandle(handle);
#else
            close(handle);
#endif
        }
    }
};

// Install a complete file from the same directory. Callers own the directory
// lock. Failed writes, closes and replacements never truncate the destination.
template <class Write> bool atomicWrite(const fs::path& file, Write write) {
    auto temp = file;
    temp += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    std::error_code ec;
    try {
        std::ofstream out(temp, std::ios::binary);
        if (!out)
            return false;
        write(out);
        out.close();
        if (out) {
#ifdef _WIN32
            if (MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                return true;
#else
            fs::rename(temp, file, ec);
            if (!ec)
                return true;
#endif
        }
    } catch (const std::exception&) {
        // A writer can also fail while encoding a path or formatting a record.
    }
    fs::remove(temp, ec);
    return false;
}

enum class LoadState { Missing, Loaded, Recovered, ReadError };

class ScoreStore {
    fs::path file;
    LoadState status = LoadState::ReadError;
    int initialOffset = 0, initialDifficulty = 1;
    Placement initialPlacement;
    fs::path backup() const {
        auto path = file;
        path += ".bak";
        return path;
    }

    static LoadState read(const fs::path& path, Scores& data) {
        std::error_code ec;
        if (!fs::exists(path, ec))
            return ec ? LoadState::ReadError : LoadState::Missing;
        if (!fs::is_regular_file(path, ec) || fs::file_size(path, ec) > 16 * 1024 * 1024 || ec)
            return LoadState::ReadError;
        std::ifstream in(path, std::ios::binary);
        if (!in)
            return LoadState::ReadError;
        bool valid = parseScores(in, data);
        if (in.bad() || !in.eof())
            return LoadState::ReadError;
        return valid ? LoadState::Loaded : LoadState::Recovered;
    }

    // A clean cut can look like a complete older format. Personal bests
    // never decrease and removing a song does not delete its score key.
    static bool lostRecords(const Scores& current, const Scores& previous) {
        auto lower = [](const auto& now, const auto& before) {
            for (size_t i = 0; i < now.size(); ++i)
                if (now[i] < before[i])
                    return true;
            return false;
        };
        for (size_t i = 0; i < current.records.size(); ++i)
            if (lower(current.records[i], previous.records[i]))
                return true;
        for (const auto& [key, best] : previous.local) {
            auto it = current.local.find(key);
            if (it == current.local.end() || lower(it->second, best))
                return true;
        }
        return false;
    }

    Scores restore() {
        Scores data, last;
        status = read(file, data);
        bool validBackup = read(backup(), last) == LoadState::Loaded;
        if (status == LoadState::Loaded) {
            if (!validBackup || !lostRecords(data, last))
                return data;
            status = LoadState::Recovered;
        }
        if (status == LoadState::Recovered) {
            // Preserve the exact damaged file before making recovery writable.
            auto copy = file;
            copy += ".corrupt-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
            std::error_code ec;
            if (!fs::copy_file(file, copy, ec))
                status = LoadState::ReadError;
            if (validBackup) {
                // Overlay readable settings and keep the largest score per key.
                if (read(file, last) == LoadState::ReadError)
                    status = LoadState::ReadError;
                return last;
            }
        } else if (validBackup) {
            if (status == LoadState::Missing)
                status = LoadState::Recovered;
            return last;
        }
        return data;
    }

  public:
    LoadState state() const { return status; }
    Scores load(const fs::path& path) {
        file = path;
        auto data = restore();
        initialOffset = data.offset;
        initialDifficulty = data.difficulty;
        initialPlacement = data.placement;
        return data;
    }

    bool save(int& offset, BuiltInRecords& records, Placement& placement, int& difficulty,
              LocalRecords& local) {
        if (file.empty())
            return false;
        if (status == LoadState::ReadError) {
            // A transient sharing violation may have cleared since startup.
            auto old = restore();
            if (status == LoadState::ReadError)
                return false;
            if (offset == initialOffset)
                offset = old.offset;
            if (difficulty == initialDifficulty)
                difficulty = old.difficulty;
            if (placement.depth == initialPlacement.depth)
                placement.depth = old.placement.depth;
            if (placement.size == initialPlacement.size)
                placement.size = old.placement.size;
            for (size_t i = 0; i < records.size(); ++i)
                for (size_t j = 0; j < records[i].size(); ++j)
                    records[i][j] = std::max(records[i][j], old.records[i][j]);
            for (const auto& [key, row] : old.local)
                for (size_t i = 0; i < row.size(); ++i)
                    local[key][i] = std::max(local[key][i], row[i]);
        }
        auto write = [&](std::ostream& out) {
            writeScores(out, offset, records, placement, difficulty, local);
        };
        // Rotate only known-good files, never a corrupt file over its backup.
        if (status == LoadState::Loaded && !atomicWrite(backup(), [&](std::ostream& out) {
                auto expected = fs::file_size(file);
                std::ifstream in(file, std::ios::binary);
                out << in.rdbuf();
                if (!out || out.tellp() != std::streampos(expected))
                    out.setstate(std::ios::badbit);
            }))
            return false;
        if (!atomicWrite(file, write))
            return false;
        status = LoadState::Loaded;
        std::error_code ec;
        return fs::exists(backup(), ec) || (!ec && atomicWrite(backup(), write));
    }
};
} // namespace storage
