#pragma once
#include "feedback_bank.hpp"
#include <windows.h>
#include <xaudio2.h>
#include <cstring>
#include <memory>

// Separate effects graph. All methods, including construction and teardown,
// run on the UI thread. Music timing remains exclusively owned by Player.
class Feedback {
    HMODULE dll = nullptr;
    IXAudio2* engine = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    struct Voice {
        IXAudio2SourceVoice* source = nullptr;
        bool started = false;
    };
    std::array<Voice, 8> voices{};
    std::unique_ptr<const orbitfx::Bank> bank;
    bool initializedCOM = false;

    bool open() {
        // Windows 10+ ships XAudio 2.9. A missing DLL, occupied endpoint
        // or unavailable audio device must never block the music player.
        dll = LoadLibraryExW(L"xaudio2_9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll)
            return false;
        auto proc = GetProcAddress(dll, "XAudio2Create");
        if (!proc)
            return false;
        using Create = HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
        Create create;
        static_assert(sizeof(create) == sizeof(proc));
        std::memcpy(&create, &proc, sizeof(proc));
        auto hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        initializedCOM = SUCCEEDED(hr);
        if (!initializedCOM && hr != RPC_E_CHANGED_MODE)
            return false;
        if (FAILED(create(&engine, 0, XAUDIO2_DEFAULT_PROCESSOR)) ||
            FAILED(engine->CreateMasteringVoice(&master)))
            return false;
        constexpr DWORD hz = orbitfx::rate;
        WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, hz, 4 * hz, 4, 16, 0};
        for (auto& voice : voices)
            if (FAILED(engine->CreateSourceVoice(&voice.source, &format, XAUDIO2_VOICE_NOPITCH)))
                return false;
        bank = std::make_unique<orbitfx::Bank>();
        return true;
    }

    void play(const orbitfx::Cue& cue) noexcept {
        if (cue.empty())
            return;
        // Never queue a delayed hit behind a previous clip. Chord heads,
        // combo celebrations and the return clap can overlap each other.
        for (auto& voice : voices) {
            XAUDIO2_VOICE_STATE state{};
            voice.source->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (state.BuffersQueued)
                continue;
            XAUDIO2_BUFFER packet{};
            packet.Flags = XAUDIO2_END_OF_STREAM;
            packet.AudioBytes = UINT32(cue.size() * sizeof(int16_t));
            packet.pAudioData = reinterpret_cast<const BYTE*>(cue.data());
            if (FAILED(voice.source->SubmitSourceBuffer(&packet)))
                return;
            if (!voice.started) {
                voice.started = SUCCEEDED(voice.source->Start());
                if (!voice.started)
                    voice.source->FlushSourceBuffers();
            }
            return;
        }
    }

    void close() noexcept {
        // DestroyVoice waits for the audio thread. Keep all submitted
        // samples alive until the graph has relinquished them.
        for (auto& voice : voices)
            if (voice.source) {
                voice.source->DestroyVoice();
                voice = {};
            }
        if (master)
            master->DestroyVoice();
        master = nullptr;
        if (engine)
            engine->Release();
        engine = nullptr;
        bank.reset();
        if (dll)
            FreeLibrary(dll);
        dll = nullptr;
        if (initializedCOM)
            CoUninitialize();
        initializedCOM = false;
    }

  public:
    Feedback() noexcept {
        try {
            if (open())
                return;
        } catch (...) {
            // Effects are optional, including on low-memory systems.
        }
        close();
    }
    Feedback(const Feedback&) = delete;
    Feedback& operator=(const Feedback&) = delete;
    ~Feedback() { close(); }

    void hit(int grade, int lane, int combo, int route) noexcept {
        if (bank)
            bank->hit(grade, lane, combo, route, [this](const orbitfx::Cue& cue) { play(cue); });
    }
    void choose(int route) noexcept {
        if (bank)
            play(bank->choose(route));
    }
    void link(int route) noexcept {
        if (bank)
            play(bank->link(route));
    }
    void highFive(int route) noexcept {
        if (bank)
            play(bank->highFive(route));
    }
    void heart() noexcept {
        if (bank)
            play(bank->heart());
    }
    void catchHeart() noexcept {
        if (bank)
            play(bank->catchHeart());
    }
    void dodge() noexcept {
        if (bank)
            play(bank->dodge());
    }
    void stop() noexcept {
        for (auto& voice : voices)
            if (voice.started) {
                voice.source->Stop();
                voice.source->FlushSourceBuffers();
                voice.started = false;
            }
    }
};
