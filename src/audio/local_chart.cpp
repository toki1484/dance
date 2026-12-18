#include "local_chart.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace localmusic {
namespace {
constexpr int hz = 100, hop = rate / hz;
static_assert(hop * hz == rate);
struct Frame {
    std::array<float, 3> band{};
    float level = 0, rise = 0;
    int color = 0;
};

// One-pole crossovers near 18, 190 and 2100 Hz. Sum each channel's
// energy independently so antiphase and one-sided recordings survive.
struct Filters {
    float dc, bass = 0, mid = 0;
    void add(float x, std::array<float, 3>& power) {
        dc += .00256f * (x - dc);
        x -= dc;
        bass += .0267f * (x - bass);
        mid += .2586f * (x - mid);
        power[0] += bass * bass;
        power[1] += (mid - bass) * (mid - bass);
        power[2] += (x - mid) * (x - mid);
    }
};

std::vector<Frame> envelope(const std::vector<int16_t>& pcm, const Cancellation& cancel) {
    int count = int(pcm.size() / 2);
    std::vector<Frame> frames((count + hop - 1) / hop);
    Filters left{float(pcm[0])}, right{float(pcm[1])};
    for (int i = 0; i < int(frames.size()); ++i) {
        if (i % 64 == 0)
            cancel.check();
        auto& f = frames[i];
        int first = i * hop, stop = std::min(first + hop, count);
        for (int j = first; j < stop; ++j) {
            left.add(pcm[2 * j], f.band);
            right.add(pcm[2 * j + 1], f.band);
        }
        float strongest = 0;
        for (int band = 0; band < 3; ++band) {
            float value = std::sqrt(f.band[band] / (2 * (stop - first)));
            f.band[band] = value;
            f.level += value;
            // Positive, compressed energy changes retain quiet percussion
            // over a louder sustained instrument in a different band.
            float base = 0;
            for (int j = 1; j <= 4 && j <= i; ++j)
                base += .25f * frames[i - j].band[band];
            float rise = std::max(0.f, value - 1.12f * base) / std::sqrt(1.f + value + base);
            f.rise += rise;
            if (rise > strongest) {
                strongest = rise;
                f.color = band;
            }
        }
    }
    return frames;
}

// Estimate energetic phrases from the same stereo envelope as the chart.
// A beat carries sustained level and transient activity. Use a median across
// adjacent beats to keep an isolated loud hit from setting the chorus level.
std::vector<float> highlights(const std::vector<Frame>& frames, double sourceBeats, double period, float gate,
                              const Cancellation& stop) {
    const int count = int(std::ceil(sourceBeats));
    std::vector<float> beats(count), result(count + 1);
    for (int i = 0; i < count; ++i) {
        if (i % 32 == 0)
            stop.check();
        const int end = std::min(int(frames.size()), int(std::lround((i + 1) * period)));
        for (int j = int(std::lround(i * period)); j < end; ++j) {
            const auto& f = frames[j];
            if (f.level >= gate)
                beats[i] += f.level + 16.f * f.rise;
        }
    }

    std::vector<float> level(count), active;
    for (int i = 0; i < count; ++i) {
        float a = i ? beats[i - 1] : 0, b = i + 1 < count ? beats[i + 1] : 0;
        level[i] = std::clamp(beats[i], std::min(a, b), std::max(a, b));
        if (level[i] > 0)
            active.push_back(level[i]);
    }
    if (active.size() < 3)
        return result;
    stop.check();
    std::sort(active.begin(), active.end());
    float low = active[active.size() / 6];
    float high = active[active.size() * 19 / 20];
    // Catch a short, loud hook even if it covers less than 5% of a long mix.
    for (int i = 3; i < count; ++i)
        high = std::max(high, std::min({level[i], level[i - 1], level[i - 2], level[i - 3]}));
    float threshold = std::max(.62f * high, low + .56f * (high - low));

    // A sustained rise can happen several times. For nearly level mixes,
    // use the last third of each 24-bar passage, aligned to whole bars.
    bool flat = low > .89f * high;
    if (flat)
        threshold = high * .76f;
    for (int i = 0; i < count;) {
        stop.check();
        if (level[i] < threshold) {
            ++i;
            continue;
        }
        int begin = i;
        while (i < count && level[i] >= threshold)
            ++i;
        if (i - begin < (count < 8 ? 2 : 4))
            continue;
        for (int first = begin; first < i; first += 96) {
            int last = std::min(first + 96, i);
            int onset = first;
            if (flat && last - first >= 8)
                onset += (last - first) / 6 * 4;
            for (int k = onset; k < last; ++k)
                if (beats[k] > high * .15f)
                    result[k] = std::clamp(level[k] / high, .75f, 1.f);
        }
    }
    return result;
}

struct Cue {
    int at;
    double strength;
    int color;
};

std::vector<Cue> attacks(const std::vector<Frame>& frames, float gate) {
    std::vector<Cue> peaks;
    int n = int(frames.size());
    for (int i = 0; i < n; ++i) {
        const auto& f = frames[i];
        if (f.level < gate || f.rise < .18f)
            continue;
        int start = std::max(0, i - 20), stop = std::min(n, i + 21);
        double mean = 0;
        bool peak = true;
        for (int j = start; j < stop; ++j) {
            mean += frames[j].rise;
            if (std::abs(i - j) <= 5 && (frames[j].rise > f.rise || (j < i && frames[j].rise == f.rise)))
                peak = false;
        }
        mean /= stop - start;
        if (!peak || f.rise < mean * 2)
            continue;
        int at = i;
        if (i && frames[i - 1].level >= gate && frames[i - 1].rise > .40f * f.rise)
            --at;
        // Use the surrounding mean for detection only. Two identical hits
        // must rank equally even when one is next to the start of the file.
        peaks.push_back({at, std::sqrt(f.rise), f.color});
    }
    return peaks;
}

// Weighted autocorrelation of the sparse attacks. A candidate should also
// explain pulse spacings of two to four beats. The resulting BPM sets the
// scroll speed, but never quantizes a live recording onto a rigid grid.
double tempo(const std::vector<Cue>& peaks) {
    if (peaks.size() < 2)
        return 120;
    std::array<double, 4 * hz> intervals{};
    for (size_t i = 0; i < peaks.size(); ++i)
        for (size_t j = i + 1; j < peaks.size(); ++j) {
            int gap = peaks[j].at - peaks[i].at;
            if (gap >= int(intervals.size()))
                break;
            intervals[gap] += peaks[i].strength * peaks[j].strength;
        }
    double bpm = 120, best = 0;
    for (double candidate = 72; candidate <= 185; candidate += .25) {
        double score = 0, period = 60 * hz / candidate;
        // Half-beat support separates a driving eighth-note pattern from
        // a misleading dotted-quarter pulse at two thirds of the tempo.
        for (int beats = 0; beats <= 4; ++beats) {
            double lag = beats ? beats * period : period / 2;
            double weight = beats ? 1. / beats : .075;
            for (int k = int(lag) - 4; k <= int(lag) + 4; ++k) {
                double error = (k - lag) / 2;
                score += intervals[k] * std::exp(-error * error) * weight;
            }
        }
        // When two speeds explain almost the same accents, avoid
        // half-time scrolling on tracks with a strong alternating bass.
        score *= 1 - .001 * std::abs(candidate - 120) - .005 * std::max(0., 95 - candidate);
        if (score > best) {
            best = score;
            bpm = candidate;
        }
    }
    return bpm;
}

// Fill only sustained passages. Each real onset resets the subdivision
// phase, which also follows tempo changes and loose instrumental timing.
std::vector<Cue> candidates(const std::vector<Frame>& frames, const std::vector<Cue>& peaks, float gate,
                            double period) {
    int n = int(frames.size());
    std::vector<Cue> out;
    size_t p = 0;
    for (int i = 0; i < n;) {
        if (frames[i].level < gate) {
            ++i;
            continue;
        }
        int start = i;
        while (i < n && frames[i].level >= gate)
            ++i;
        int end = i;
        while (p < peaks.size() && peaks[p].at < start)
            ++p;
        bool hasAttack = p < peaks.size() && peaks[p].at < end;
        if (!hasAttack && end - start < 8)
            continue;
        if (!hasAttack || peaks[p].at - start > period * .65)
            out.push_back({start, .3, frames[start].color});
        while (true) {
            int from = out.empty() || out.back().at < start ? start : out.back().at;
            bool next = p < peaks.size() && peaks[p].at < end;
            int to = next ? peaks[p].at : end;
            double step = period / 2;
            if (next && to - from > step * 1.5)
                step = (to - from) / std::round((to - from) / step);
            for (int k = 1; from + k * step < to - (next ? step * .5 : 5); ++k)
                out.push_back({from + int(std::round(k * step)), k % 2 ? .1 : .2, k % 3});
            if (!next)
                break;
            out.push_back(peaks[p++]);
        }
    }
    return out;
}

std::vector<Note> arrange(const std::vector<Cue>& cues, const std::vector<int>& soundEnd, double period,
                          int level) {
    std::vector<Note> chart;
    std::array<double, 4> ends{-10, -10, -10, -10};
    double lastPair = -10, lastHold = -10;
    for (size_t i = 0; i < cues.size(); ++i) {
        const auto& c = cues[i];
        double beat = c.at / period;
        bool held = *std::max_element(ends.begin(), ends.end()) >= beat - 1e-6;
        bool accent = i + 1 == cues.size() || c.strength >= cues[i + 1].strength * .80;
        bool pair = level == 2 && i > 0 && !held && accent && beat - lastPair >= 4;
        auto free = [&](int lane) { return beat >= ends[lane] + 1 && beat > ends[3 - lane] + 1e-6; };
        int preferred = (int(i) + c.color + int(i / 8)) % 4;
        int lane = -1, previous = chart.empty() ? -1 : chart.back().lane;
        for (int k = 0; k < 4; ++k) {
            int test = (preferred + k) % 4;
            if (!free(test))
                continue;
            if (pair && free(test ^ 2)) {
                lane = test;
                break;
            }
            if (lane < 0 || lane == previous)
                lane = test;
            if (!pair && lane != previous)
                break;
        }
        if (lane < 0)
            continue;
        if (pair && free(lane ^ 2)) {
            chart.push_back({beat, lane ^ 2});
            ends[lane ^ 2] = beat;
            lastPair = beat;
        }
        double length = 0;
        if (level && !held && beat != lastPair && accent && beat - lastHold >= (level == 2 ? 6 : 12)) {
            double available = (soundEnd[c.at] - c.at) / period;
            if (available >= .94) {
                length = std::min(available, level == 2 ? 1.75 : 1.25);
                lastHold = beat;
            }
        }
        chart.push_back({beat, lane, false, length});
        ends[lane] = beat + length;
    }
    return chart;
}
} // namespace

Analysis analyze(const std::vector<int16_t>& stereo, const Cancellation& stop) {
    stop.check();
    if (stereo.size() % 2 || stereo.size() < 2 * rate * 3 || stereo.size() > 2 * rate * 60 * 20)
        throw std::invalid_argument("Expected 3 seconds to 20 minutes of stereo PCM");
    const auto frames = envelope(stereo, stop);
    stop.check();
    float peak = 0;
    for (const auto& frame : frames)
        peak = std::max(peak, frame.level);
    float gate = std::max(4.f, peak * .003f);
    stop.check();
    auto onsets = attacks(frames, gate);
    Analysis result{};
    result.bpm = tempo(onsets);
    double period = 60 * hz / result.bpm;
    auto all = candidates(frames, onsets, gate, period);
    if (all.empty())
        throw std::invalid_argument("No audible music found");
    result.highlights =
        highlights(frames, (stereo.size() / 2) * result.bpm / (rate * 60.), period, gate, stop);
    // A hold must end before a rest. Stop at the final active frame's start
    // so even a partial PCM block never extends a tail beyond the file.
    std::vector<int> soundEnd(frames.size());
    for (int i = int(frames.size()) - 1; i >= 0; --i) {
        soundEnd[i] = i;
        if (i + 1 < int(frames.size()) && frames[i + 1].level >= gate)
            soundEnd[i] = soundEnd[i + 1];
    }
    // Staccato instruments can fall silent between every beat. Permit
    // one-beat holds between hits only in a run of three regular attacks.
    for (size_t i = 2; i < onsets.size(); ++i) {
        int a = onsets[i - 2].at, b = onsets[i - 1].at, c = onsets[i].at;
        if (std::abs(b - a - period) <= 2 && std::abs(c - b - period) <= 2)
            soundEnd[a] = std::max(soundEnd[a], b);
        if (std::abs(c - a - period) <= 2 && std::abs(b - a - period / 2) <= 2)
            soundEnd[a] = std::max(soundEnd[a], c);
    }
    // Place the strongest attacks first. Subdivisions have lower priority
    // than every real attack. Smaller gaps expose more detail as difficulty rises.
    std::stable_sort(all.begin(), all.end(),
                     [](const Cue& a, const Cue& b) { return a.strength > b.strength; });
    double spacing[] = {std::clamp(period * 1.1, 49., 75.), std::clamp(period * .64, 26., 36.),
                        std::clamp(period * .40, 17., 25.)};
    for (int level = 0; level < 3; ++level) {
        stop.check();
        int gap = int(std::round(spacing[level]));
        std::vector<bool> used(frames.size());
        std::vector<Cue> selected;
        for (const auto& c : all) {
            if (used[c.at])
                continue;
            selected.push_back(c);
            std::fill(used.begin() + std::max(0, c.at - gap + 1),
                      used.begin() + std::min(int(used.size()), c.at + gap), true);
        }
        std::sort(selected.begin(), selected.end(), [](const Cue& a, const Cue& b) { return a.at < b.at; });
        result.charts[level] = arrange(selected, soundEnd, period, level);
    }
    return result;
}
} // namespace localmusic
