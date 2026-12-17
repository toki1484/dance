#pragma once
#include "game/game.hpp"
#include <charconv>
#include <istream>
#include <map>
#include <ostream>
#include <sstream>
#include <string_view>

using LocalRecords = std::map<uint64_t, std::array<int, 3>>;
using BuiltInRecords = std::array<std::array<int, 10>, 3>;

struct Scores {
    int offset = 0;
    BuiltInRecords records{};
    Placement placement;
    int difficulty = 1;
    LocalRecords local;
};

namespace storage {
// Parse each saved line independently. A bad setting or one damaged custom
// track must not prevent recovery of unrelated high scores farther down.
inline bool parseScores(std::istream& in, Scores& data) {
    bool valid = true;
    int row = 0;
    auto number = [&](std::string_view s, auto& n) {
        auto end = s.data() + s.size();
        auto result = std::from_chars(s.data(), end, n);
        return result.ec == std::errc{} && result.ptr == end;
    };
    auto score = [&](const std::string& s, int& best, int limit) {
        int n;
        if (number(s, n) && n >= 0 && n <= limit)
            best = std::max(best, n);
        else
            valid = false;
    };
    std::string line;
    while (std::getline(in, line)) {
        if (line.size() > 1024) {
            line.clear();
            valid = false;
        }
        std::istringstream fields(line);
        std::string key;
        fields >> key;
        // Prior to difficulty selection the file stopped after row 10
        // (ten NORMAL records) or row 11 (depth and size).
        if (key == "LOCAL_V1") {
            uint64_t id;
            std::string token;
            if (row != 33)
                valid = false;
            row = 33;
            if (!(fields >> token) || !number(token, id)) {
                valid = false;
                continue;
            }
            for (int level = 0; level < 3; ++level) {
                if (fields >> token)
                    score(token, data.local[id][level], 20000000);
                else
                    valid = false;
            }
            if (fields >> token)
                valid = false;
            continue;
        }
        if (row >= 33) {
            valid = false;
            continue;
        }
        if (key == "DIFFICULTY_V1" && row < 12) {
            valid = false;
            row = 12;
        }
        // Older imports also accepted a space-separated row of ten scores.
        bool packed = row < 2;
        if (packed) {
            std::istringstream probe(line);
            int n;
            for (int j = row; j < 11 && packed; ++j)
                packed = bool(probe >> n);
        }
        do {
            int n;
            std::string token;
            if (row == 0) {
                if (number(key, n)) {
                    data.offset = std::clamp(n, -200, 200);
                    valid &= data.offset == n;
                } else
                    valid = false;
            } else if (row == 11) {
                int size;
                if (number(key, n) && fields >> token && number(token, size) && n >= 0 && n < 3 &&
                    size >= 0 && size < 3)
                    data.placement = {n, size};
                else
                    valid = false;
            } else if (row == 12) {
                if (key == "DIFFICULTY_V1" && fields >> token && number(token, n) && n >= 0 && n < 3)
                    data.difficulty = n;
                else
                    valid = false;
            } else {
                int level = row <= 10 ? 1 : row <= 22 ? 0 : 2;
                int slot = row <= 10 ? row - 1 : (row - 13) % 10;
                score(key, data.records[level][slot], 1000000);
            }
            ++row;
        } while (packed && row < 33 && fields >> key);
        if (fields >> key)
            valid = false;
    }
    return valid && in.eof() && !in.bad() && (row == 11 || row == 12 || row == 33);
}
} // namespace storage

inline Scores readScores(std::istream& in) {
    Scores data;
    storage::parseScores(in, data);
    return data;
}

inline void writeScores(std::ostream& out, int offset, const BuiltInRecords& records, Placement placement,
                        int difficulty, const LocalRecords& local) {
    auto writeRow = [&](const auto& row) {
        for (int best : row)
            out << best << '\n';
    };
    out << offset << '\n';
    writeRow(records[1]);
    out << placement.depth << ' ' << placement.size << '\n';
    out << "DIFFICULTY_V1 " << difficulty << '\n';
    writeRow(records[0]);
    writeRow(records[2]);
    for (const auto& [key, best] : local)
        out << "LOCAL_V1 " << key << ' ' << best[0] << ' ' << best[1] << ' ' << best[2] << '\n';
}

inline void writeScores(std::ostream& out, const Scores& data) {
    writeScores(out, data.offset, data.records, data.placement, data.difficulty, data.local);
}
