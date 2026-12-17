#include "audio/synth.hpp"
#include <chrono>
#include <iostream>
#include <set>
#include <stdexcept>

int main() {
    std::set<uint64_t> unique;
    auto checkMusic = [&](int id, int level) {
        auto start = std::chrono::steady_clock::now();
        auto samples = compose(id, level);
        auto elapsed =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start)
                .count();
        Game game;
        game.start(id, level);
        auto sampleAt = [&](double beat) { return size_t(std::lround(game.seconds(beat) * rate)); };
        if (samples.size() < sampleAt(endBeat))
            throw std::runtime_error("missing ending");
        if (std::any_of(samples.begin() + sampleAt(endBeat), samples.end(), [](int x) { return x != 0; }))
            throw std::runtime_error("abrupt ending");
        uint64_t hash = 14695981039346656037ull;
        double energy = 0;
        for (int x : samples) {
            hash = (hash ^ uint16_t(x)) * 1099511628211ull;
            energy += double(x) * x;
        }
        if (!unique.insert(hash).second)
            throw std::runtime_error("duplicate song or arrangement");
        double rms = std::sqrt(energy / samples.size()) / 32768.;
        if (rms < .08 || rms > .48)
            throw std::runtime_error("bad loudness");
        for (int i = 0; i < 4; i++) {
            auto index = sampleAt(i);
            if (samples.at(index + 1) == 0 || samples.at(index + rate / 4) != 0)
                throw std::runtime_error("bad count-in timing");
        }
        for (const auto& n : game.notes) {
            auto index = sampleAt(n.beat);
            int peak = 0;
            for (int i = 0; i < rate / 50; i++)
                peak = std::max(peak, std::abs(int(samples.at(index + i))));
            if (peak < 4000)
                throw std::runtime_error("quiet note");
            game.tick(index * double(songs[id].bpm) / (60 * rate), 0);
            game.press(n.lane);
        }
        if (game.counts[0] != int(game.notes.size()))
            throw std::runtime_error("grid mismatch");
        std::cout << songs[id].title << " " << difficulties[level] << "   " << game.seconds(endBeat)
                  << " s   " << game.counts[0] << " notes   " << 20 * std::log10(rms) << " dBFS RMS   "
                  << elapsed << " ms render\n";
    };
    for (int id = 0; id < int(std::size(songs)); ++id)
        for (int level = 0; level < int(std::size(difficulties)); ++level)
            checkMusic(id, level);
}
