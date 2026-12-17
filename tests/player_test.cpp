#include <windows.h>
#include <mmsystem.h>
#include <cassert>
#include <cstdio>

// Use the actual WinMM structures, but keep driver ownership and errors
// deterministic on hosts without a playback device.
namespace driver {
enum Fault { None, Open, Prepare, Write, Reset, Close, Pause, Restart };
Fault fault;
WAVEHDR* owned;
int opens, busy;
DWORD samples;

MMRESULT open(HWAVEOUT* out) {
    ++opens;
    if (fault == Open)
        return MMSYSERR_BADDEVICEID;
    *out = reinterpret_cast<HWAVEOUT>(&owned);
    return MMSYSERR_NOERROR;
}
MMRESULT prepare(WAVEHDR* h) {
    assert(!owned);
    if (fault == Prepare)
        return MMSYSERR_ERROR;
    owned = h;
    h->dwFlags = WHDR_PREPARED;
    return MMSYSERR_NOERROR;
}
MMRESULT write(WAVEHDR* h) {
    assert(h == owned);
    if (fault == Write)
        return MMSYSERR_ERROR;
    h->dwFlags |= WHDR_INQUEUE;
    return MMSYSERR_NOERROR;
}
MMRESULT complete() {
    owned->dwFlags = WHDR_DONE | WHDR_PREPARED;
    return MMSYSERR_NOERROR;
}
MMRESULT unprepare(WAVEHDR* h) {
    assert(h == owned && !(h->dwFlags & WHDR_INQUEUE));
    if (busy > 0) {
        --busy;
        return WAVERR_STILLPLAYING;
    }
    owned = nullptr;
    h->dwFlags = 0;
    return MMSYSERR_NOERROR;
}
} // namespace driver

#define waveOutOpen(out, ...) driver::open(out)
#define waveOutPrepareHeader(d, h, n) driver::prepare(h)
#define waveOutWrite(d, h, n) driver::write(h)
#define waveOutUnprepareHeader(d, h, n) driver::unprepare(h)
#define waveOutReset(d) (driver::fault == driver::Reset ? MMSYSERR_ERROR : driver::complete())
#define waveOutClose(d) (driver::fault == driver::Close ? MMSYSERR_ERROR : MMSYSERR_NOERROR)
#define waveOutGetPosition(d, t, n) ((t)->u.sample = driver::samples, MMSYSERR_NOERROR)
#define waveOutPause(d) (driver::fault == driver::Pause ? MMSYSERR_ERROR : MMSYSERR_NOERROR)
#define waveOutRestart(d) (driver::fault == driver::Restart ? MMSYSERR_ERROR : MMSYSERR_NOERROR)
#include "audio/player.hpp"

int main() {
    using namespace driver;
    Player p;
    std::weak_ptr<std::vector<int16_t>> pcm;
    auto play = [&] {
        auto data = std::make_shared<std::vector<int16_t>>(rate * 10);
        pcm = data;
        p.playStereo(std::move(data));
    };
    auto reject = [](auto call) {
        try {
            call();
            assert(false);
        } catch (const std::runtime_error&) {
        }
    };

    for (Fault error : {Open, Prepare, Write}) {
        fault = error;
        reject(play);
        assert(pcm.expired() && !owned && p.stop());
    }
    fault = None;
    play();
    samples = rate / 10;
    assert(p.pause() == .1);
    samples *= 2;
    assert(p.seconds() == .1);
    p.resume();
    assert(p.seconds() == .2);
    complete();
    reject([&] { p.seconds(); }); // premature WHDR_DONE
    busy = 3;
    assert(p.stop() && pcm.expired() && !owned && busy == 0);

    play();
    fault = Reset;
    assert(!p.stop() && !pcm.expired() && owned);
    fault = None;
    busy = 6;
    assert(!p.stop() && !pcm.expired() && owned);
    fault = Close;
    assert(!p.stop() && pcm.expired() && !owned);
    const int attempts = opens;
    reject(play);
    assert(opens == attempts); // no second device while the first is busy
    fault = None;
    play();
    assert(opens == attempts + 1);
    fault = Pause;
    reject([&] { p.pause(); });
    assert(pcm.expired());
    fault = None;
    play();
    p.pause();
    fault = Restart;
    reject([&] { p.resume(); });
    assert(pcm.expired());

    // Simulate process exit with a driver that never returns its header.
    // The player must leave the last allocation alive for the OS to reclaim.
    {
        Player exiting;
        fault = None;
        auto data = std::make_shared<std::vector<int16_t>>(2);
        pcm = data;
        exiting.playStereo(std::move(data));
        busy = 100;
    }
    assert(owned && !pcm.expired());
    std::puts("WinMM buffer ownership, retries, pause and early completion passed");
}
