#pragma once
#include <windows.h>
#include <mmsystem.h>
#include <stdexcept>
#include "synth.hpp"
#include <memory>

// Keep the submitted PCM storage alive until the device returns the buffer.
// Query the audio clock each update instead of integrating video frame times.
class Player {
    HWAVEOUT device = nullptr;
    WAVEHDR header{};
    std::shared_ptr<const std::vector<int16_t>> samples;
    int channels = 1;
    double last = 0;
    void require(MMRESULT status) {
        if (!status)
            return;
        char message[MAXERRORLENGTH]{};
        waveOutGetErrorTextA(status, message, MAXERRORLENGTH);
        stop();
        throw std::runtime_error(std::string("Audio device: ") + message);
    }

  public:
    Player() = default;
    Player(const Player&) = delete;
    ~Player() { stop(); }
    void stop() {
        if (!device)
            return;
        waveOutReset(device);
        if (header.dwFlags & WHDR_PREPARED)
            waveOutUnprepareHeader(device, &header, sizeof header);
        waveOutClose(device);
        device = nullptr;
        samples.reset();
    }
    void play(int id, int difficulty = 1) {
        stop();
        submit(std::make_shared<std::vector<int16_t>>(compose(id, difficulty)), 1);
    }
    void playStereo(std::shared_ptr<const std::vector<int16_t>> pcm) {
        stop();
        submit(std::move(pcm), 2);
    }

  private:
    void submit(std::shared_ptr<const std::vector<int16_t>> pcm, int count) {
        channels = count;
        samples = std::move(pcm);
        WORD step = WORD(2 * channels);
        WAVEFORMATEX format{WAVE_FORMAT_PCM, WORD(channels), rate, DWORD(rate * step), step, 16, 0};
        header = {};
        header.lpData = reinterpret_cast<LPSTR>(const_cast<int16_t*>(samples->data()));
        header.dwBufferLength = DWORD(samples->size() * 2);
        last = 0;
        require(waveOutOpen(&device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL));
        require(waveOutPrepareHeader(device, &header, sizeof header));
        require(waveOutWrite(device, &header, sizeof header));
    }

  public:
    void pause(bool on) { require(on ? waveOutPause(device) : waveOutRestart(device)); }
    double seconds() {
        MMTIME t{};
        t.wType = TIME_SAMPLES;
        require(waveOutGetPosition(device, &t, sizeof t));
        if (header.dwFlags & WHDR_DONE)
            return double(samples->size()) / (channels * rate);
        double now;
        switch (t.wType) {
        case TIME_SAMPLES:
            now = double(t.u.sample) / rate;
            break;
        case TIME_BYTES:
            now = double(t.u.cb) / (2 * channels * rate);
            break;
        case TIME_MS:
            now = t.u.ms * .001;
            break;
        default:
            throw std::runtime_error("Audio clock unavailable");
        }
        return last = std::max(last, now);
    }
};
