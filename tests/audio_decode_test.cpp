#include "audio/audio_decode.hpp"
#include "audio/audio_timeline.hpp"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
using namespace localmusic;

struct TestDirectory {
    fs::path root =
        fs::temp_directory_path() /
        ("orbit-audio-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestDirectory() {
        if (!fs::create_directory(root))
            throw std::runtime_error("Cannot make audio test directory");
    }
    ~TestDirectory() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

static void wav(const fs::path& path, unsigned rate, unsigned channels, unsigned frames) {
    std::ofstream out(path, std::ios::binary);
    auto le = [&](unsigned value, int length) {
        for (int i = 0; i < length; i++)
            out.put(char(value >> (i * 8)));
    };
    unsigned bytes = channels * 2 * frames;
    out.write("RIFF", 4);
    le(bytes + 36, 4);
    out.write("WAVEfmt ", 8);
    le(16, 4);
    le(1, 2);
    le(channels, 2);
    le(rate, 4);
    le(rate * channels * 2, 4);
    le(channels * 2, 2);
    le(16, 2);
    out.write("data", 4);
    le(bytes, 4);
    if (frames > 100000) {
        out.seekp(bytes - 1, std::ios::cur);
        out.put(0);
    } else {
        for (unsigned i = 0; i < frames; ++i) {
            le(1200, 2);
            if (channels == 2)
                le(-900, 2);
        }
    }
    out.close();
    assert(out);
}

static void reject(const fs::path& path) {
    try {
        decode(path);
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error("Invalid audio was accepted");
}

static void checkTimeline() {
    constexpr int second = 10000000, count = 44100 * 2;
    Timeline clock;
    std::vector<int16_t> pcm;
    clock.position(pcm, second, false); // one second of leading silence
    assert(pcm.size() == count && pcm.back() == 0);
    pcm.resize(2 * count, 1234);
    clock.position(pcm, 2 * second, true);
    clock.position(pcm, 3 * second, false); // missing packet interval
    assert(pcm.size() == 3 * count && pcm[2 * count - 1] == 1234 && pcm[2 * count] == 0);
    pcm.resize(4 * count, 4567);
    clock.position(pcm, 4 * second, true);
    clock.finish(pcm, 5 * second); // explicit trailing stream gap
    assert(pcm.size() == 5 * count && pcm.back() == 0);
    auto invalid = [](auto run) {
        try {
            run();
        } catch (const AudioError&) {
            return;
        }
        throw std::runtime_error("Accepted invalid audio timeline");
    };
    invalid([&] { clock.position(pcm, 2 * second, false); });
    invalid([&] { clock.position(pcm, int64_t(1201) * second, false); });
    Timeline early;
    invalid([&] { early.finish(pcm, 9 * second); }); // unexpected premature end
    std::vector<int16_t> preRoll;
    early.position(preRoll, -second / 50, false);
    assert(preRoll.empty());
}

int main(int argc, char** argv) {
    checkTimeline();
    TestDirectory dir;
    auto song = dir.root / fs::u8path(u8"音楽テスト.WaV");
    wav(song, 44100, 2, 44100);
    assert(supported(song));
    Cancellation cancelled;
    cancelled.cancel();
    try {
        decode(song, cancelled);
        throw std::runtime_error("Decode ignored cancellation");
    } catch (const Cancelled&) {
    }
    auto pcm = decode(song);
    assert(pcm.capacity() >= pcm.size() + playbackMargin);
    assert(pcm.size() == 44100 * 2);
    for (size_t i = 0; i < pcm.size(); i += 2)
        assert(pcm[i] == 1200 && pcm[i + 1] == -900);

    wav(song, 22050, 1, 22050);
    auto upsampled = decode(song);
    assert(upsampled.size() == 44100 * 2);
    for (size_t i = 0; i < upsampled.size(); i += 2)
        assert(upsampled[i] == upsampled[i + 1]);

    fs::resize_file(song, 1024);
    reject(song);
    wav(song, 8000, 1, 8000 * 1200 + 1);
    reject(song);
    assert(!supported("song.mp3.exe"));
    reject(dir.root / "missing.mp3");
    reject("https://example.invalid/song.wav");
    for (auto name : {"song.wav", "song.MP3", "song.FlAc", "song.Ogg"}) {
        auto invalid = dir.root / name;
        assert(supported(invalid));
        std::ofstream(invalid) << "This is not a song";
        reject(invalid);
    }

    // Optional codec integration fixtures: 2 seconds of non-silent mono audio
    // at 48 kHz encoded into each supported format by an independent encoder.
    for (int i = 1; i < argc; ++i) {
        auto mono = decode(argv[i]);
        assert(mono.capacity() >= mono.size() + playbackMargin);
        assert(mono.size() == 2 * 44100 * 2);
        assert(*std::max_element(mono.begin(), mono.end()) > 100);
        for (size_t j = 0; j < mono.size(); j += 2)
            assert(mono[j] == mono[j + 1]);
        auto truncated = dir.root / fs::path(argv[i]).filename();
        fs::copy_file(argv[i], truncated, fs::copy_options::overwrite_existing);
        fs::resize_file(truncated, fs::file_size(truncated) / 2);
        reject(truncated);
    }
}
