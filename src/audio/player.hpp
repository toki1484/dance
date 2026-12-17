#pragma once
#include "playback_clock.hpp"
#include "synth.hpp"
#include <windows.h>
#include <mmsystem.h>
#include <chrono>
#include <memory>

// A prepared WAVEHDR and its PCM have the same lifetime. On a failed reset
// keep the original allocation until the driver releases it, even on retry.
class Player {
    using Pcm = std::shared_ptr<const std::vector<int16_t>>;
    struct Buffer {
        WAVEHDR header{};
        Pcm samples;
        explicit Buffer(Pcm pcm) : samples(std::move(pcm)) {
            header.lpData = reinterpret_cast<LPSTR>(const_cast<int16_t*>(samples->data()));
            header.dwBufferLength = DWORD(samples->size() * sizeof(int16_t));
        }
    };
    HWAVEOUT device = nullptr;
    std::unique_ptr<Buffer> buffer;
    int channels = 1;
    PlaybackClock clock{0, 0};

    static double wall() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void require(MMRESULT status) {
        if (!status)
            return;
        stop();
        throw std::runtime_error("Audio device error " + std::to_string(status));
    }
    void submit(Pcm pcm, int count) {
        if (!stop())
            throw std::runtime_error("Previous audio device is still busy");
        channels = count;
        const WORD step = WORD(2 * channels);
        WAVEFORMATEX format{WAVE_FORMAT_PCM, WORD(channels), rate, DWORD(rate * step), step, 16, 0};
        HWAVEOUT opened = nullptr;
        require(waveOutOpen(&opened, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL));
        device = opened;
        buffer = std::make_unique<Buffer>(std::move(pcm));
        auto* hdr = &buffer->header;
        require(waveOutPrepareHeader(device, hdr, sizeof *hdr));
        clock = PlaybackClock(double(buffer->samples->size()) / (channels * rate), wall());
        require(waveOutWrite(device, hdr, sizeof *hdr));
    }

  public:
    Player() = default;
    Player(const Player&) = delete;
    ~Player() {
        // There is one player for the lifetime of the app. At process exit,
        // never deallocate a buffer that is still owned by a faulty driver.
        if (!stop() && buffer)
            buffer.release();
    }
    bool stop() noexcept {
        if (!device)
            return true;
        if (buffer) {
            auto* hdr = &buffer->header;
            if ((hdr->dwFlags & WHDR_INQUEUE) && waveOutReset(device) != MMSYSERR_NOERROR)
                return false;
            if (hdr->dwFlags & WHDR_PREPARED) {
                MMRESULT status = waveOutUnprepareHeader(device, hdr, sizeof *hdr);
                for (int retry = 0; status == WAVERR_STILLPLAYING && retry < 5; ++retry) {
                    Sleep(5);
                    status = waveOutUnprepareHeader(device, hdr, sizeof *hdr);
                }
                if (status != MMSYSERR_NOERROR)
                    return false;
            }
            buffer.reset();
        }
        if (waveOutClose(device) != MMSYSERR_NOERROR)
            return false;
        device = nullptr;
        return true;
    }
    void play(int id, int difficulty) {
        submit(std::make_shared<std::vector<int16_t>>(compose(id, difficulty)), 1);
    }
    void playStereo(Pcm pcm) { submit(std::move(pcm), 2); }

    double pause() {
        require(waveOutPause(device));
        const auto frozen = seconds();
        clock.pause(wall());
        return frozen;
    }
    void resume() {
        require(waveOutRestart(device));
        clock.resume(wall());
    }
    double seconds() {
        MMTIME t{};
        t.wType = TIME_SAMPLES;
        require(waveOutGetPosition(device, &t, sizeof t));
        double position;
        switch (t.wType) {
        case TIME_SAMPLES:
            position = double(t.u.sample) / rate;
            break;
        case TIME_BYTES:
            position = double(t.u.cb) / (2 * channels * rate);
            break;
        case TIME_MS:
            position = t.u.ms * .001;
            break;
        default:
            throw std::runtime_error("Audio clock unavailable");
        }
        return clock.sample(position, buffer->header.dwFlags & WHDR_DONE, wall());
    }
};
