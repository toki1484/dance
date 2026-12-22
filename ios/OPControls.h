#pragma once
#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, OPAction) {
    OPActionPrev,
    OPActionNext,
    OPActionAvatar,
    OPActionImportVRM,
    OPActionImportMusic,
    OPActionDifficulty,
    OPActionMotion,
    OPActionPlay,
    OPActionPause,
    OPActionResume,
    OPActionRetry,
    OPActionMenu,
};

// Full-screen sibling above the GL surface. Gameplay touches outside Pause
// pass through this view. Stage coordinates are in points, relative to bounds.
@interface OPControls : UIView
@property(nonatomic, copy, nullable) void (^action)(OPAction);
@property(nonatomic) NSInteger difficulty; // EASY, NORMAL, HARD
@property(nonatomic) NSInteger motionMode; // Automatic or device tilt
@property(nonatomic, readonly) CGRect stageArea;

- (void)showMenuWithSong:(NSString*)song
                    bpm:(double)bpm
                   best:(NSInteger)best
                 avatar:(NSString*)avatar;
- (void)showPlayingWithSong:(NSString*)song;
- (void)showPaused;
- (void)showResult:(BOOL)cleared
             score:(NSInteger)score
             combo:(NSInteger)combo
          accuracy:(NSInteger)percent;
- (void)showLoading:(NSString*)message;
- (void)showError:(NSString*)message;
@end

NS_ASSUME_NONNULL_END
