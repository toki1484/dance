#pragma once
#import <Foundation/Foundation.h>
#include "audio/music_library.hpp"

NS_ASSUME_NONNULL_BEGIN

using OPPCM = std::shared_ptr<const std::vector<int16_t>>;

// Background work. Keep the selected file's security scope open through
// this call. Throws std::exception on invalid, silent or unsupported audio.
std::unique_ptr<localmusic::Track> OPImportTrack(NSURL* url);

@interface OPAudio : NSObject

// Prepare on a worker queue. The PCM is immutable and shared across retries.
+ (nullable instancetype)builtIn:(int)index difficulty:(int)level;
+ (nullable instancetype)local:(const OPPCM&)stereo;

// Main thread. A paused song retains its audible position and drops stale
// effects. The caller owns interruption handling and decides when to resume.
- (BOOL)play;
- (void)pause;
- (BOOL)resume;
- (void)stop;
- (void)sync:(const Game&)game;
@property(nonatomic, readonly) double seconds;
@property(nonatomic, readonly) BOOL finished;
@property(nonatomic, readonly) BOOL failed;

@end

NS_ASSUME_NONNULL_END
