#import "OPAudio.h"
#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#include "audio/feedback_bank.hpp"
#include "audio/synth.hpp"
#include <chrono>

namespace {
using localmusic::AudioError;
static_assert(rate == orbitfx::rate);

// Core Audio handles local unprotected MP3, WAV, M4A and other system
// codecs. Only the converted PCM goes to the shared analyzer and mixer.
struct InputFile {
    ExtAudioFileRef ref = nullptr;
    ~InputFile() {
        if (ref)
            ExtAudioFileDispose(ref);
    }
    template <class T> T read(ExtAudioFilePropertyID key) const {
        T value{};
        UInt32 bytes = sizeof(T);
        if (ExtAudioFileGetProperty(ref, key, &bytes, &value) || bytes != sizeof(T))
            throw AudioError("Invalid audio metadata");
        return value;
    }
};

std::vector<int16_t> decodeFile(NSURL* url) {
    InputFile input;
    if (!url.isFileURL || ExtAudioFileOpenURL((__bridge CFURLRef)url, &input.ref))
        throw AudioError("Cannot open this audio file");
    auto source = input.read<AudioStreamBasicDescription>(kExtAudioFileProperty_FileDataFormat);
    const auto channels = source.mChannelsPerFrame;
    if ((channels != 1 && channels != 2) || !std::isfinite(source.mSampleRate) || source.mSampleRate < 8000 ||
        source.mSampleRate > 192000)
        throw AudioError("Unsupported audio format");
    constexpr size_t limit = 20 * 60 * rate;
    const auto frames = input.read<SInt64>(kExtAudioFileProperty_FileLengthFrames);
    const double expected = frames * double(rate) / source.mSampleRate;
    if (frames <= 0 || expected > limit + .5)
        throw AudioError("Invalid or oversized audio");

    AudioStreamBasicDescription format{};
    format.mSampleRate = rate;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags =
        kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked | kAudioFormatFlagsNativeEndian;
    format.mChannelsPerFrame = channels;
    format.mBitsPerChannel = 16;
    format.mBytesPerFrame = format.mBytesPerPacket = 2 * channels;
    format.mFramesPerPacket = 1;
    if (ExtAudioFileSetProperty(input.ref, kExtAudioFileProperty_ClientDataFormat, sizeof(format), &format))
        throw AudioError("Cannot convert this audio");

    // Allow for resampling and codec padding, without trusting the declared
    // duration to bound a malformed stream or causing geometric growth.
    const size_t capacity = std::min(limit, size_t(std::ceil(expected)) + rate / 2);
    std::vector<int16_t> pcm;
    pcm.reserve(2 * capacity + localmusic::playbackMargin);
    std::array<int16_t, 8192> block;
    for (;;) {
        AudioBufferList buffers{};
        buffers.mNumberBuffers = 1;
        buffers.mBuffers[0] = {channels, sizeof(block), block.data()};
        UInt32 count = UInt32(block.size() / channels);
        if (ExtAudioFileRead(input.ref, &count, &buffers) || count > block.size() / channels ||
            buffers.mBuffers[0].mDataByteSize < count * format.mBytesPerFrame ||
            pcm.size() / 2 + count > capacity)
            throw AudioError("Invalid audio stream");
        if (!count)
            break;
        if (channels == 2)
            pcm.insert(pcm.end(), block.begin(), block.begin() + 2 * count);
        else
            for (UInt32 i = 0; i < count; ++i) {
                pcm.push_back(block[i]);
                pcm.push_back(block[i]);
            }
    }
    if (pcm.size() / 2 + rate / 4 < expected)
        throw AudioError("Incomplete audio file");
    return pcm;
}

double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// A render callback owns this graph's state, never a controller or an
// Objective-C player. A new graph gets a separate cursor after interruption.
struct Output {
    OPPCM pcm;
    std::shared_ptr<const orbitfx::Bank> bank;
    unsigned channels;
    std::atomic<size_t> frame;
    struct Voice {
        std::atomic<const orbitfx::Cue*> cue{nullptr};
        size_t offset = 0;
    };
    std::array<Voice, 8> voices{};
    static_assert(std::atomic<size_t>::is_always_lock_free &&
                  std::atomic<const orbitfx::Cue*>::is_always_lock_free);

    Output(OPPCM samples, const std::shared_ptr<const orbitfx::Bank>& sounds, unsigned count, size_t start)
        : pcm(std::move(samples)), bank(sounds), channels(count), frame(start) {}

    // One producer on the main thread. Only the audio callback clears a slot.
    void emit(const orbitfx::Cue& cue) {
        for (auto& voice : voices)
            if (!voice.cue.load(std::memory_order_acquire)) {
                voice.cue.store(&cue, std::memory_order_release);
                break;
            }
    }

    // Real-time path. No Objective-C messages, allocation, locks or I/O.
    void render(float* left, float* right, size_t count) noexcept {
        const size_t start = frame.load(std::memory_order_relaxed);
        const size_t end = pcm->size() / channels;
        for (size_t i = 0; i < count; ++i) {
            const size_t index = (start + i) * channels;
            constexpr float gain = .86f / 32768;
            left[i] = start + i < end ? (*pcm)[index] * gain : 0.f;
            right[i] = start + i < end ? (*pcm)[index + channels - 1] * gain : 0.f;
        }
        for (auto& voice : voices) {
            auto cue = voice.cue.load(std::memory_order_acquire);
            if (!cue)
                continue;
            const size_t n = std::min(count, (cue->size() - voice.offset) / 2);
            for (size_t i = 0; i < n; ++i) {
                left[i] += (*cue)[voice.offset++] / 32768.f;
                right[i] += (*cue)[voice.offset++] / 32768.f;
            }
            if (voice.offset == cue->size()) {
                voice.offset = 0;
                voice.cue.store(nullptr, std::memory_order_release);
            }
        }
        for (size_t i = 0; i < count; ++i) {
            left[i] = std::clamp(left[i], -1.f, 1.f);
            right[i] = std::clamp(right[i], -1.f, 1.f);
        }
        // Count silent frames too so the last audible block can drain.
        frame.store(start + count, std::memory_order_release);
    }
};

struct Effects {
    std::array<double, 4> hits{-10, -10, -10, -10};
    int warning = 0, choices = 0, dodges = 0, taps = 0, catches = 0, links = 0, hearts = 0;

    void sync(const Game& game, Output& out) {
        auto& bank = *out.bank;
        for (int i = 0; i < 4; ++i) {
            const auto& hit = game.hits[i];
            if (hits[i] != hit.beat) {
                hits[i] = hit.beat;
                bank.hit(hit.grade, i, hit.chain, game.route, [&](const auto& cue) { out.emit(cue); });
            }
        }
        int wall = game.dodgeBeat();
        if (wall != warning && wall > game.beat && game.seconds(wall - game.beat) <= .35) {
            warning = wall;
            out.emit(bank.dodge());
        }
        auto changed = [&](int& previous, int current, const orbitfx::Cue& cue) {
            if (current != previous) {
                previous = current;
                out.emit(cue);
            }
        };
        changed(choices, game.bonus, bank.choose(game.route));
        changed(dodges, game.dodgesCleared() - game.bonus, bank.highFive(game.route));
        changed(taps, game.palm.count, bank.highFive(game.palm.side));
        changed(catches, game.palm.catches, bank.catchHeart());
        changed(links, game.links, bank.link(game.route));
        if (game.palm.age(game.palmPoseBeat()) >= Game::PalmTap::release)
            changed(hearts, game.palm.finales, bank.heart());
    }
};
} // namespace

std::unique_ptr<localmusic::Track> OPImportTrack(NSURL* url) {
    return std::make_unique<localmusic::Track>(decodeFile(url));
}

@implementation OPAudio {
    OPPCM _pcm;
    unsigned _channels;
    std::shared_ptr<const orbitfx::Bank> _bank;
    AVAudioEngine* _engine;
    std::shared_ptr<Output> _output;
    Effects _effects;
    size_t _position, _latency;
    double _lastProgress;
    BOOL _failed;
}

+ (instancetype)prepare:(const OPPCM&)pcm channels:(unsigned)channels {
    if (!pcm || pcm->empty() || pcm->size() % channels)
        return nil;
    static const auto sounds = std::make_shared<const orbitfx::Bank>();
    OPAudio* audio = [self new];
    if (!audio)
        return nil;
    audio->_pcm = pcm;
    audio->_channels = channels;
    audio->_bank = sounds;
    return audio;
}

+ (instancetype)builtIn:(int)index difficulty:(int)level {
    if (index < 0 || index >= int(std::size(songs)) || level < 0 || level > 2)
        return nil;
    try {
        return [self prepare:std::make_shared<const std::vector<int16_t>>(compose(index, level)) channels:1];
    } catch (const std::exception&) {
        return nil;
    }
}

+ (instancetype)local:(const OPPCM&)stereo {
    try {
        return [self prepare:stereo channels:2];
    } catch (const std::exception&) {
        return nil;
    }
}

- (void)closeGraph {
    if (_engine) {
        [_engine stop];
        _engine = nil;
        _output.reset();
        [[AVAudioSession sharedInstance] setActive:NO
                                       withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation
                                             error:nullptr];
    }
}

- (void)dealloc {
    [self closeGraph];
}

- (BOOL)openGraph {
    AVAudioSession* session = [AVAudioSession sharedInstance];
    if (![session setCategory:AVAudioSessionCategoryPlayback error:nullptr])
        return NO;
    [session setPreferredIOBufferDuration:.005 error:nullptr];
    if (![session setActive:YES error:nullptr])
        return NO;
    _engine = [AVAudioEngine new];
    if (![_engine.outputNode outputFormatForBus:0].channelCount)
        return NO;
    auto output = std::make_shared<Output>(_pcm, _bank, _channels, _position);
    AVAudioFormat* format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:rate channels:2];
    AVAudioSourceNode* source = [[AVAudioSourceNode alloc]
        initWithFormat:format
           renderBlock:^OSStatus(BOOL* silent, const AudioTimeStamp*, AVAudioFrameCount count,
                                 AudioBufferList* buffers) {
             if (buffers->mNumberBuffers != 2 || !buffers->mBuffers[0].mData || !buffers->mBuffers[1].mData ||
                 buffers->mBuffers[0].mDataByteSize < count * sizeof(float) ||
                 buffers->mBuffers[1].mDataByteSize < count * sizeof(float))
                 return kAudio_ParamError;
             *silent = NO;
             output->render(static_cast<float*>(buffers->mBuffers[0].mData),
                            static_cast<float*>(buffers->mBuffers[1].mData), count);
             return noErr;
           }];
    if (!source)
        return NO;
    [_engine attachNode:source];
    [_engine connect:source to:_engine.mainMixerNode format:format];
    [_engine prepare];
    if (![_engine startAndReturnError:nullptr])
        return NO;
    _output = std::move(output);
    _latency = size_t(std::clamp(session.outputLatency + session.IOBufferDuration, 0., 2.) * rate);
    _lastProgress = now();
    return YES;
}

- (BOOL)resume {
    if (_output)
        return !_failed;
    if (!_pcm || self.finished)
        return NO;
    _failed = NO;
    // AVAudioEngine may raise when hardware disappears during graph setup.
    @try {
        try {
            if ([self openGraph])
                return YES;
        } catch (const std::exception&) {
        }
    } @catch (NSException* exception) {
    }
    [self closeGraph];
    _failed = YES;
    return NO;
}

- (BOOL)play {
    [self stop];
    return [self resume];
}

- (void)stop {
    [self closeGraph];
    _position = 0;
    _effects = {};
    _failed = NO;
}

- (void)pause {
    [self updatePosition];
    [self closeGraph];
}

- (void)updatePosition {
    if (!_output || _failed)
        return;
    auto frame = _output->frame.load(std::memory_order_acquire);
    size_t heard = frame > _latency ? frame - _latency : 0;
    auto total = _pcm->size() / _channels;
    if (heard > _position) {
        _position = std::min(heard, total);
        _lastProgress = now();
    } else if (_position < total && now() - _lastProgress > 3.) {
        _failed = YES;
    }
}

- (double)seconds {
    [self updatePosition];
    return double(_position) / rate;
}

- (BOOL)finished {
    [self updatePosition];
    return _pcm && _position >= _pcm->size() / _channels;
}

- (BOOL)failed {
    [self updatePosition];
    return _failed;
}

- (void)sync:(const Game&)game {
    if (_output && !_failed)
        _effects.sync(game, *_output);
}

@end
