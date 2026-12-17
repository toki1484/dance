#pragma once
#include "game.hpp"
#include <iomanip>
#include <map>
#include <istream>
#include <ostream>

using LocalRecords = std::map<uint64_t, std::array<int, 3>>;

struct Scores {
    int offset = 0;
    std::array<std::array<int, 10>, 3> records{};
    Placement placement;
    int difficulty = 1;
    LocalRecords local;
};

inline Scores readScores(std::istream& in) {
    Scores data;
    int offset;
    if (!(in >> offset))
        return data;
    data.offset = std::clamp(offset, -200, 200);
    auto readRow = [&](auto& row) {
        for (int& best : row) {
            int points;
            if (!(in >> points))
                return false;
            if (points >= 0 && points <= 1000000)
                best = points;
        }
        return true;
    };

    // Original unversioned files end after ten scores or the placement pair.
    // Keep that prefix intact so a partial extension cannot hide old records.
    int depth, size;
    if (!readRow(data.records[1]) || !(in >> depth >> size))
        return data;
    if (depth >= 0 && depth < 3 && size >= 0 && size < 3)
        data.placement = {depth, size};

    std::string version;
    int difficulty;
    if (!(in >> std::setw(32) >> version >> difficulty) || version != "DIFFICULTY_V1")
        return data;
    if (difficulty >= 0 && difficulty < 3)
        data.difficulty = difficulty;
    if (!readRow(data.records[0]) || !readRow(data.records[2]))
        return data;
    uint64_t key;
    std::array<int, 3> best{};
    while (in >> std::setw(32) >> version && version == "LOCAL_V1" &&
           in >> key >> best[0] >> best[1] >> best[2])
        if (std::all_of(best.begin(), best.end(), [](int n) { return n >= 0 && n <= 20000000; }))
            data.local[key] = best;
    return data;
}

inline void writeScores(std::ostream& out, const Scores& data) {
    auto writeRow = [&](const auto& row) {
        for (int best : row)
            out << best << '\n';
    };
    out << data.offset << '\n';
    writeRow(data.records[1]);
    out << data.placement.depth << ' ' << data.placement.size << '\n';
    out << "DIFFICULTY_V1 " << data.difficulty << '\n';
    writeRow(data.records[0]);
    writeRow(data.records[2]);
    for (const auto& [key, best] : data.local)
        out << "LOCAL_V1 " << key << ' ' << best[0] << ' ' << best[1] << ' ' << best[2] << '\n';
}
