#include "scores.hpp"
#include <cassert>
#include <sstream>

static Scores load(const std::string& text) {
    std::istringstream input(text);
    return readScores(input);
}

static void checkRoundTrip(const Scores& original) {
    std::ostringstream output;
    writeScores(output, original);
    auto saved = load(output.str());
    assert(saved.offset == original.offset);
    assert(saved.placement.depth == original.placement.depth);
    assert(saved.placement.size == original.placement.size);
    assert(saved.difficulty == original.difficulty);
    assert(saved.records == original.records);
    assert(saved.local == original.local);
}

int main() {
    auto fresh = load("");
    assert(fresh.difficulty == 1 && fresh.offset == 0);
    assert(fresh.placement.depth == 1 && fresh.placement.size == 0);
    checkRoundTrip(fresh);

    std::string old = "-45\n100 200 300 400 500 600 700 800 900 1000\n";
    auto early = load(old);
    assert(early.placement.depth == 1 && early.placement.size == 0);
    old += "2 1\n";
    auto legacy = load(old);
    assert(legacy.difficulty == 1 && legacy.offset == -45);
    assert(legacy.placement.depth == 2 && legacy.placement.size == 1);
    for (int i = 0; i < 10; ++i) {
        assert(legacy.records[0][i] == 0 && legacy.records[2][i] == 0);
        assert(legacy.records[1][i] == 100 * (i + 1));
    }
    assert(early.records == legacy.records);
    checkRoundTrip(legacy);

    // The same song can have three different personal bests.
    for (int i = 0; i < 10; ++i) {
        legacy.records[0][i] = 1500 + i;
        legacy.records[2][i] = 10000 + i;
    }
    legacy.local[0xefa123007001ffabULL] = {12400, 1200600, 2470100};
    legacy.local[418] = {0, 400, 9700};
    for (int level : {0, 1, 2}) {
        legacy.difficulty = level;
        checkRoundTrip(legacy);
    }

    auto bad = load("800 -99 500 2000000 0 0 0 0 0 0 0 -1 3 DIFFICULTY_V1 999 700 0 bad");
    assert(bad.offset == 200 && bad.difficulty == 1);
    assert(bad.placement.depth == 1 && bad.placement.size == 0);
    assert(bad.records[1][0] == 0 && bad.records[1][1] == 500 && bad.records[1][2] == 0);
    assert(bad.records[0][0] == 700 && bad.records[2][0] == 0);
    for (auto tail : {"unknown 2", "DIFFICULTY_V1 -1", "DIFFICULTY_V1 9999999999999", "DIFFICULTY_V1"}) {
        auto truncated = load(old + tail);
        assert(truncated.difficulty == 1 && truncated.records == early.records);
        assert(truncated.offset == -45 && truncated.placement.depth == 2 && truncated.placement.size == 1);
    }
}
