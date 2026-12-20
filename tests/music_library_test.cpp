#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "audio/music_import.hpp"
#include <thread>
#include <cassert>
#include <chrono>
#include <sstream>

namespace fs = std::filesystem;
using localmusic::Library;
using localmusic::Track;

struct TestDirectory {
    fs::path root =
        fs::temp_directory_path() /
        ("orbit-songs-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestDirectory() {
        if (!fs::create_directory(root))
            throw std::runtime_error("Cannot create library test directory");
    }
    ~TestDirectory() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

static void checkLibrary() {
    TestDirectory dir;
    auto music = dir.root / "Music";
    fs::create_directories(music / "folder.wav");
    auto song = music / fs::u8path(u8"最初の曲.WAV");
    auto external = dir.root / fs::u8path(u8"リズム 01.FlAc");
    std::ofstream(song) << "automatic";
    std::ofstream(external) << "original";
    std::ofstream(music / "cover.jpg") << "unrelated";

#ifndef _WIN32
    fs::create_symlink(external, music / "link.flac");
    fs::create_directory_symlink(music, dir.root / "alias");
    assert(!storage::isLocal(dir.root / "alias" / song.filename()));
#endif
    Library lib;
    std::istringstream empty;
    lib.restore(music, empty);
    assert(lib.count() == 1 && lib.automatic == 1 && lib.files[0] == song);
    int added = lib.add(external);
    int duplicate = lib.add(music / ".." / external.filename());
    assert(added == 1 && duplicate == added && lib.count() == 2);
    std::ostringstream saved;
    lib.write(saved);
    assert(saved.str() == external.u8string() + "\n");

    // Accept Windows line endings, skip relative and unrelated paths, and
    // merge repeated references with both imported and auto-discovered songs.
    std::istringstream paths("relative.wav\n" + (music / "cover.jpg").u8string() + "\n" + song.u8string() +
                             "\n" + external.u8string() + "\r\n" + saved.str());
    Library restored;
    restored.restore(music, paths);
    assert(restored.files == lib.files && restored.automatic == 1);
    restored.select(0);
    restored.forget();
    assert(restored.count() == 2);
    restored.select(1);
    restored.forget();
    std::ostringstream after;
    restored.write(after);
    assert(restored.count() == 1 && restored.index == 0 && after.str().empty());
    std::string contents;
    std::ifstream(external) >> contents;
    assert(contents == "original");
}

static void checkTrack() {
    // Sustain a quiet tone between attacks so higher difficulties can include holds.
    constexpr int frames = 96 * rate;
    std::vector<int16_t> pcm(2 * frames);
    for (int i = 0; i < frames; i += rate / 2) {
        for (int k = 0; k < rate / 2; ++k) {
            double level = 1800 + 16000 * std::exp(-48. * k / rate);
            int16_t sample = int16_t(level * std::sin(circleRad * 220 * k / rate));
            pcm[2 * (i + k)] = sample;
            pcm[2 * (i + k) + 1] = sample / 2;
        }
    }
    pcm[pcm.size() - 2] = 123;
    pcm.back() = -321;
    Library library;
    library.track = std::make_unique<Track>(pcm);
    const Track& track = *library.track;
    const auto& audio = *track.audio;
    // Decoded recordings carry spare capacity. Prepending count-in and
    // appending silence should preserve that allocation, even on long songs.
    auto reserved = pcm;
    reserved.reserve(reserved.size() + localmusic::playbackMargin);
    auto storage = reserved.data();
    Track reused(std::move(reserved));
    assert(reused.audio->data() == storage);
    assert(*reused.audio == audio && reused.key == track.key);
    auto at = [&](int beat) { return 2 * std::lround(beat * rate * 60. / track.analysis.bpm); };
    assert(audio.size() >= at(4) + pcm.size() + 2 * rate);
    for (int i = 0; i < 4; ++i)
        assert(
            std::any_of(audio.begin() + at(i), audio.begin() + at(i + 1), [](int16_t s) { return s != 0; }));
    assert(std::equal(pcm.begin(), pcm.end(), audio.begin() + at(4)));
    assert(std::all_of(audio.begin() + at(4) + pcm.size(), audio.end(), [](int16_t s) { return s == 0; }));

    Game g;
    g.start(7);
    for (int level = 0; level < 3; ++level) {
        g.difficulty = level;
        track.start(g);
        assert(g.id == 7 && g.difficulty == level && g.tempo() == track.analysis.bpm);
        assert(g.localStyle == int(track.key % 10));
        assert(g.highlights == track.analysis.highlights && g.variant == 1 + int((track.key / 10) % 15));
        assert(g.beat == 0 && g.hp == 100 && g.score == 0 &&
               g.notes.size() == track.analysis.charts[level].size());
        assert(!g.notes.empty() && g.notes.front().beat == 4 && g.notes.back().beat > endBeat);
        assert(std::abs(g.seconds(g.musicEnd - 4) - 96) < 1e-6 && g.musicEnd > endBeat);
        assert(std::abs(g.seconds(g.finishBeat - g.musicEnd) - 1) < 1e-6);

        int gates = 0;
        float lean = 0;
        auto advance = [&](double beat) {
            while (int next = g.dodgeBeat()) {
                if (next > beat)
                    break;
                const auto wall = g.dodgeKind();
                float down = wall == Game::Wall::Duck ? 18.f : 0.f;
                if (wall == Game::Wall::Side) {
                    assert(next == 12 + 16 * gates);
                    lean = gates % 2 ? 18.f : -18.f;
                    ++gates;
                } else if (const auto* move = g.weave()) {
                    assert(level == 2 && wall == Game::Wall::Weave);
                    lean = move->side * 18.f;
                    down = move->low() ? 18.f : 0.f;
                } else
                    lean = 0;
                g.tick(next, lean, true, 0, down);
                assert(g.headGrade == 0 && g.lastWall == wall && g.dodgeBeat() != next);
                assert(g.bonus == gates && g.returns == gates - int(wall == Game::Wall::Side));
            }
            g.tick(beat, lean);
        };
        bool hold = false, chord = false;
        for (const auto& note : g.notes) {
            assert(note.beat >= 4 && note.beat >= g.beat && note.end() <= g.musicEnd);
            hold |= note.duration > 0;
            chord |= note.beat == g.beat;
            advance(note.beat);
            g.press(note.lane);
        }
        assert(hold == (level > 0) && chord == (level == 2));
        advance(g.musicEnd);
        int total = int(g.notes.size());
        assert(!g.over() && gates == 12 && total >= 10 && g.hp == 100 && g.counts[0] == total);
        const int ducks = level == 2 ? 0 : 6, rises = level == 1 ? 6 : 0, weaves = level == 2 ? 24 : 0;
        assert(g.ducksCleared == ducks && g.rises == rises && g.weavesCleared == weaves);
        const int walls = 2 * gates + ducks + rises + weaves;
        assert(g.returns == gates && g.headCounts[0] == walls && g.combo == total + walls);
        assert(g.links > 0 && g.links <= gates);
        assert(g.score == total * 1000 + gates * 2000 + (ducks + rises + weaves) * 500 + g.links * 1000);
        g.tick(g.finishBeat, 0);
        assert(g.over() && library.best(level) == 0);
        library.records[track.key][level] = g.score;
        assert(library.best(level) == g.score);
    }

    for (int level : {0, 1, 2}) {
        g.difficulty = level;
        track.start(g);
        g.tick(g.notes.at(9).beat + .14 / g.seconds(1), 0);
        // HARD exhausts HP before the first head cue. On NORMAL that
        // cue is the tenth miss. EASY reaches both the first side and duck.
        assert(g.hp == 0 && g.beat < g.musicEnd);
        assert(g.counts[3] == (level == 1 ? 9 : 10) && g.headCounts[3] == 2 - level);
        assert(g.failed() == (level != 0) && g.over() == g.failed());
        if (level == 0) {
            g.tick(endBeat, 0);
            assert(!g.over() && g.counts[3] > 10);
            g.tick(g.musicEnd, 0);
            assert(!g.over() && g.counts[3] == int(g.notes.size()));
            constexpr int misses = 12 + 6; // Missed sides and ducks have no return cue.
            assert(g.headCounts[3] == misses && g.live.total == int(g.notes.size()) + misses);
            g.tick(g.finishBeat, 0);
            assert(g.over() && !g.failed() && g.hp == 0);
        }
    }
    g.start(g.id);
    assert(g.tempo() == songs[7].bpm && g.localBpm == 0 && g.finishBeat == endBeat);
    assert(g.highlights.empty() && !g.localStyle && g.variant == 0);
    assert(!g.over() && g.hp == 100 && g.notes.size() == chart(7).size());
}

static void checkWorker() {
    using namespace localmusic;
    Library lib;
    lib.files = {"private-user/path-to-song.wav", "other.flac"};
    lib.select(0);
    std::ostringstream logs;
    Importer importer;
    int launches = 0;
    using Job = std::future<std::unique_ptr<Track>>;
    auto cannotLaunch = [&](const fs::path&, auto) -> Job {
        ++launches;
        throw std::runtime_error("private-user");
    };
    lib.queued = true;
    importer.update(lib, logs, cannotLaunch);
    importer.update(lib, logs, cannotLaunch);
    assert(launches == 1 && lib.failed && !lib.queued);
    lib.select(0);

    std::promise<std::unique_ptr<Track>> obsolete;
    auto suspended = [&](const fs::path&, auto) { return obsolete.get_future(); };
    importer.update(lib, logs, suspended);
    auto token = lib.pending.lock();
    assert(token && !token->stopped());
    lib.select(1);
    assert(token->stopped());
    lib.select(0); // reselecting the same name still requires a fresh decode
    obsolete.set_exception(std::make_exception_ptr(std::runtime_error("stale private-user")));
    std::promise<std::unique_ptr<Track>> missing;
    auto retry = [&](const fs::path&, auto) { return missing.get_future(); };
    importer.update(lib, logs, retry);
    assert(!lib.failed && lib.pending.lock() != token);
    missing.set_exception(std::make_exception_ptr(fs::filesystem_error(
        "missing", lib.files[0], std::make_error_code(std::errc::no_such_file_or_directory))));
    importer.update(lib, logs, retry);
    assert(lib.failed && !lib.track);
    assert(logs.str().find("private-user") == std::string::npos);
    assert(logs.str().find("Cannot access local file") != std::string::npos);

    lib.select(1);
    auto slow = [](const fs::path&, auto stop) {
        return std::async(std::launch::async, [stop]() -> std::unique_ptr<Track> {
            for (int n = 0; n < 2000; ++n) {
                stop->check();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            return nullptr;
        });
    };
    importer.update(lib, logs, slow);
    auto running = lib.pending.lock();
    importer.cancel();
    assert(running && running->stopped());
}

int main() {
    checkWorker();
    checkLibrary();
    checkTrack();
}
