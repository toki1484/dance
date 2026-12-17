#include "audio/local_chart.hpp"
#include "audio/synth.hpp"
#include <iostream>

namespace {
using PCM = std::vector<int16_t>;
using localmusic::Analysis;
void check(bool ok, const char* why) {
    if (!ok)
        throw std::runtime_error(why);
}
void rejected(const PCM& pcm) {
    try {
        localmusic::analyze(pcm);
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error("Accepted invalid or silent PCM");
}

// Opposite-channel pulses cancel completely if mixed to mono first.
void pulse(PCM& pcm, double time, int amplitude = 14000) {
    int offset = int(std::round(time * rate));
    for (int i = 0; i < rate / 10; ++i) {
        double t = double(i) / rate;
        int16_t value = int16_t(amplitude * std::sin(105 * circleRad * t) * std::exp(-45 * t));
        pcm.at(2 * (offset + i)) = value;
        pcm.at(2 * (offset + i) + 1) = -value;
    }
}

void playable(const Analysis& a, double duration) {
    check(a.bpm >= 72 && a.bpm <= 185, "Invalid tempo");
    for (int level = 0; level < 3; ++level) {
        const auto& notes = a.charts[level];
        check(!notes.empty(), "Empty difficulty");
        std::array<double, 4> ends{-10, -10, -10, -10};
        double last = -1;
        for (const auto& n : notes) {
            check(n.beat >= 0 && n.beat >= last && n.end() * 60 / a.bpm <= duration, "Outside song");
            check(!n.done && !n.holding && n.lane >= 0 && n.lane < 4, "Bad lane or state");
            check(n.beat >= ends[n.lane] + 1 && n.beat > ends[3 - n.lane], "XInput button conflict");
            check(level || (n.duration == 0 && n.beat != last), "EASY needs single taps");
            if (n.beat > last && last >= 0)
                check((n.beat - last) * 60 / a.bpm > .159, "Too close for a distinct press");
            ends[n.lane] = n.end();
            int buttons = 0;
            for (double end : ends)
                buttons += end >= n.beat;
            check(buttons <= 2, "More than two simultaneous controls");
            last = n.beat;
        }
        Game game;
        game.localBpm = a.bpm;
        game.musicEnd = 4 + duration * a.bpm / 60;
        game.finishBeat = game.musicEnd + a.bpm / 60;
        game.notes = notes;
        for (auto& n : game.notes)
            n.beat += 4;
        for (const auto& n : game.notes) {
            game.tick(n.beat, 0);
            game.press(n.lane);
        }
        game.tick(game.musicEnd, 0);
        check(game.hp == 100 && game.counts[0] == int(notes.size()) && !game.over(),
              "Could not play the generated chart perfectly");
    }
}

void aligned(const Analysis& a, const std::vector<double>& times) {
    const auto& notes = a.charts[1];
    check(notes.size() == times.size(), "Added or lost an isolated beat");
    for (size_t i = 0; i < notes.size(); ++i)
        check(std::abs(notes[i].beat * 60 / a.bpm - times[i]) < .025, "Pulse timing drift");
}
} // namespace

int main() {
    localmusic::Cancellation cancelled;
    cancelled.cancel();
    try {
        localmusic::analyze(PCM(2 * rate * 3), cancelled);
        throw std::runtime_error("Analysis ignored cancellation");
    } catch (const localmusic::Cancelled&) {
    }
    rejected({});
    rejected(PCM(4 * rate, 100));
    rejected(PCM(6 * rate));
    rejected(PCM(6 * rate + 1, 300));
    rejected(PCM(8 * rate, 1300)); // DC

    PCM sparse(6 * rate);
    pulse(sparse, 2.825);
    auto single = localmusic::analyze(sparse);
    playable(single, 3);
    aligned(single, {2.825});

    for (int bpm : {75, 90, 108, 120, 128, 150, 160, 180}) {
        PCM pcm(24 * rate);
        std::vector<double> times;
        for (double t = .367; t < 11; t += 60. / bpm) {
            pulse(pcm, t);
            times.push_back(t);
        }
        auto a = localmusic::analyze(pcm);
        playable(a, 12);
        aligned(a, times);
        check(std::abs(a.bpm - bpm) < 1, "Pulse tempo mismatch");
        bool pair = false, hold = false;
        double last = -1;
        for (const auto& n : a.charts[2]) {
            pair |= last == n.beat;
            hold |= n.duration > 0;
            last = n.beat;
        }
        check(pair && hold, "HARD missing pairs or holds");
    }
    // Quiet offbeats add detail on HARD without replacing the kick on EASY.
    PCM accented(16 * rate);
    for (int i = 0; i < 15; ++i) {
        pulse(accented, .155 + i * .5);
        pulse(accented, .405 + i * .5, 900);
    }
    auto accents = localmusic::analyze(accented);
    playable(accents, 8);
    for (const auto& n : accents.charts[0])
        check(std::abs(std::remainder(n.beat * 60 / accents.bpm - .155, .5)) < .025,
              "Quiet attack replaced a strong downbeat");
    check(accents.charts[2].size() > 24, "Lost syncopated attacks");
    // Tempo change, long rest, reduced amplitude and a non-grid start.
    PCM live(28 * rate);
    std::vector<double> times;
    for (int i = 0; i < 18; ++i) {
        double t = i < 8 ? .287 + i * .600 : 7.648 + (i - 8) * .415;
        times.push_back(t);
        pulse(live, t, i < 8 ? 17000 : 1800);
    }
    auto varying = localmusic::analyze(live);
    playable(varying, 14);
    aligned(varying, times);
    for (auto& chart : varying.charts)
        for (auto& n : chart)
            check(n.end() * 60 / varying.bpm < 4.7 || n.beat * 60 / varying.bpm > 7.6, "Note in rest");

    // No percussion. Right channel only, bounded by digital silence.
    PCM tone(16 * rate);
    for (int i = rate; i < 7 * rate; ++i)
        tone[2 * i + 1] = int16_t(9000 * std::sin(440. * circleRad * i / rate));
    auto sustained = localmusic::analyze(tone);
    playable(sustained, 8);
    check(sustained.charts[0].size() < sustained.charts[1].size() &&
              sustained.charts[1].size() < sustained.charts[2].size(),
          "Missing subdivisions on sustained sound");
    for (auto& chart : sustained.charts)
        for (auto& n : chart)
            check(n.beat * 60 / sustained.bpm >= .99 && n.end() * 60 / sustained.bpm < 7.08,
                  "Unanchored subdivision");

    // Re-analyze actual game music, without using its chart as input.
    for (int id : {0, 8, 9}) {
        auto mono = compose(id);
        PCM stereo;
        stereo.reserve(2 * mono.size());
        for (auto x : mono) {
            stereo.push_back(x);
            stereo.push_back(x);
        }
        auto a = localmusic::analyze(stereo);
        playable(a, double(mono.size()) / rate);
        check(std::abs(a.bpm - songs[id].bpm) <= 1, "Wrong tempo in music");
        check(a.charts[0].size() < a.charts[1].size() && a.charts[1].size() < a.charts[2].size(),
              "Unexpected difficulty ordering");
    }
    std::cout << "PCM tempo, onset timing, rests, sustained audio and XInput charts passed\n";
}
