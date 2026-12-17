#include "storage/persistence.hpp"
#include <cassert>
#include <sstream>

static Scores load(const std::string& text) {
    std::istringstream input(text);
    return readScores(input);
}

static std::string encode(const Scores& data) {
    std::ostringstream output;
    writeScores(output, data);
    return output.str();
}

static void checkRoundTrip(const Scores& original) {
    auto saved = load(encode(original));
    assert(saved.offset == original.offset);
    assert(saved.placement.depth == original.placement.depth);
    assert(saved.placement.size == original.placement.size);
    assert(saved.difficulty == original.difficulty);
    assert(saved.records == original.records);
    assert(saved.local == original.local);
}

namespace fs = std::filesystem;
using storage::LoadState;

static std::string contents(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    assert(in);
    return {std::istreambuf_iterator<char>(in), {}};
}

static bool save(storage::ScoreStore& store, Scores& data) {
    return store.save(data.offset, data.records, data.placement, data.difficulty, data.local);
}

static void checkFiles(const Scores& original, const std::string& legacy) {
    auto folder =
        fs::temp_directory_path() /
        ("orbit-scores-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(folder));
    const auto file = folder / "scores.txt", bak = folder / "scores.txt.bak";
    {
        storage::InstanceLock owner(folder), second(folder);
        assert(owner && !second && second.busy());
    }
    {
        storage::InstanceLock again(folder);
        assert(again);
    }
    storage::InstanceLock refused(folder / "absent");
    assert(!refused && !refused.busy());

    storage::ScoreStore store;
    auto data = store.load(file);
    assert(store.state() == LoadState::Missing);
    std::ofstream(file, std::ios::binary) << legacy.substr(0, legacy.find("2 1\n"));
    assert(store.load(file).records[1] == original.records[1] && store.state() == LoadState::Loaded);
    std::ofstream(file, std::ios::binary) << legacy;
    data = store.load(file);
    assert(store.state() == LoadState::Loaded && data.records[1] == original.records[1]);
    data = original;
    assert(save(store, data) && contents(bak) == legacy);
    auto pristine = contents(file);
    // Rotate a known good backup. A later valid score must survive damage
    // to a setting even when the backup is older than the primary.
    data.records[2][3] += 300;
    assert(save(store, data) && contents(bak) == pristine);
    auto latest = contents(file);
    auto checkArchive = [&](const std::string& broken) {
        bool protectedBytes = false;
        for (auto& entry : fs::directory_iterator(folder))
            if (entry.path().filename().string().find("scores.txt.corrupt-") == 0 &&
                contents(entry.path()) == broken)
                protectedBytes = true;
        assert(protectedBytes);
    };
    for (int damaged : {0, 3, 11, 12, 14, 27, 33}) {
        auto broken = latest;
        size_t start = 0;
        for (int i = 0; i < damaged; ++i)
            start = broken.find('\n', start) + 1;
        broken.replace(start, broken.find('\n', start) - start, "bad row\r");
        std::ofstream(file, std::ios::binary) << broken;
        auto recovered = store.load(file);
        assert(store.state() == LoadState::Recovered && contents(file) == broken);
        assert(recovered.records == data.records && recovered.local == data.local);
        assert(recovered.offset == data.offset && recovered.placement.depth == data.placement.depth);
        assert(recovered.placement.size == data.placement.size && recovered.difficulty == data.difficulty);
        assert(save(store, recovered) && contents(file) == latest);
        assert(contents(bak) == pristine);
        checkArchive(broken);
    }
    // A complete old-format prefix, clean EOF between LOCAL_V1 entries,
    // and a syntactically valid but lower best are all recoverable.
    Scores changed = original;
    changed.offset = 35;
    changed.placement = {0, 2};
    changed.difficulty = 0;
    changed.records[1][6] += 1000;
    auto full = encode(changed);
    std::ofstream(file, std::ios::binary) << full;
    assert(store.load(file).difficulty == 0 && store.state() == LoadState::Loaded);
    auto checkRecovery = [&](const std::string& partial) {
        std::ofstream(file, std::ios::binary) << partial;
        auto recovered = store.load(file);
        assert(store.state() == LoadState::Recovered && contents(file) == partial);
        assert(recovered.local == changed.local && recovered.records == changed.records);
        assert(recovered.offset == changed.offset);
        if (partial.find("0 2\n") != partial.npos)
            assert(recovered.placement.depth == 0 && recovered.placement.size == 2);
        if (partial.find("DIFFICULTY_V1") != partial.npos)
            assert(recovered.difficulty == 0);
        assert(save(store, recovered) && contents(bak) == pristine);
        checkArchive(partial);
    };
    for (auto cut :
         {full.find("0 2\n"), full.find("DIFFICULTY_V1"), full.find("LOCAL_V1"), full.rfind("LOCAL_V1")})
        checkRecovery(full.substr(0, cut));
    auto lower = changed;
    --lower.records[0][1];
    checkRecovery(encode(lower));
    lower = changed;
    --lower.local.at(418)[1];
    checkRecovery(encode(lower));
    std::ofstream(file, std::ios::binary) << latest.substr(0, latest.find("LOCAL_V1") + 12);
    assert(store.load(file).local == original.local && store.state() == LoadState::Recovered);
    fs::remove(file);
    assert(store.load(file).local == original.local && store.state() == LoadState::Recovered);

    // A directory at the target is an I/O error, never an empty save.
    fs::create_directory(file);
    auto blocked = store.load(file);
    assert(store.state() == LoadState::ReadError && !save(store, blocked) && fs::is_directory(file));
    assert(contents(bak) == pristine);
    fs::remove(file);
    std::ofstream(file, std::ios::binary) << "45" << latest.substr(latest.find('\n'));
    blocked.difficulty = 0;
    blocked.records[1][4] += 500;
    assert(save(store, blocked));
    assert(blocked.offset == 45 && blocked.difficulty == 0);
    assert(blocked.records[2][3] == data.records[2][3]);
    auto updated = contents(file);

    // Simulate short writes, serialization exceptions and replacement errors.
    assert(!storage::atomicWrite(file, [](std::ostream& out) {
        out << "partial";
        out.setstate(std::ios::badbit);
    }));
    assert(!storage::atomicWrite(file, [](std::ostream&) { throw std::runtime_error("write failed"); }));
    assert(!storage::atomicWrite(folder / "absent/file", [](std::ostream& out) { out << 7; }));
    assert(contents(file) == updated);
#ifdef _WIN32
    // A reader that denies delete sharing prevents an atomic replacement.
    HANDLE reader =
        CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    assert(reader != INVALID_HANDLE_VALUE);
    assert(!save(store, blocked));
    CloseHandle(reader);
    assert(contents(file) == updated && save(store, blocked));
#endif
    for (auto& entry : fs::directory_iterator(folder))
        assert(entry.path().filename().string().find(".tmp-") == std::string::npos);
    fs::remove_all(folder);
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
    legacy.local[UINT64_MAX] = {}; // Even a zero-score key must survive truncation.
    for (int level : {0, 1, 2}) {
        legacy.difficulty = level;
        checkRoundTrip(legacy);
    }

    checkFiles(legacy, old);
    std::string data = encode(legacy);
    // Recover the unaffected rows during a first upgrade with no backup.
    auto broken = data;
    broken.replace(0, broken.find('\n'), "bad offset");
    auto placement = broken.find("2 1\nDIFFICULTY_V1");
    assert(placement != std::string::npos);
    broken.replace(placement, 3, "bad placement");
    auto first = broken.find("LOCAL_V1 ");
    broken.replace(first, broken.find('\n', first) - first, "LOCAL_V1 418 broken 400 9700");
    auto restored = load(broken);
    assert(restored.local == legacy.local && restored.records == legacy.records);
    assert(restored.difficulty == 2 && restored.offset == 0 && restored.placement.depth == 1);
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
