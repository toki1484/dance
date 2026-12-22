#include "avatar/avatar_source.hpp"
#include "input/phone.hpp"
#include "render/stage.hpp"
#import "OPAudio.h"
#import "OPControls.h"
#import <AVFoundation/AVFoundation.h>
#import <CoreMotion/CoreMotion.h>
#import <GLKit/GLKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

namespace {
NSURL* resource(NSString* file) {
    return [NSBundle.mainBundle.resourceURL URLByAppendingPathComponent:file];
}

std::filesystem::path localPath(NSURL* url) {
    // The iOS container path can start with the /var symlink.
    const char* name = url.URLByResolvingSymlinksInPath.fileSystemRepresentation;
    if (!name)
        throw std::runtime_error("Missing file");
    return name;
}

NSString* modelFile(int index) {
    return @[ @"Melo.vrm", @"Seren.vrm", @"Lumi.vrm" ][index];
}

// Keep the entire controller and the upper rail in the safe rectangle.
// The selection screen instead frames the singer from head to shoes.
mat4 projection(bool menu, float aspect) {
    float halfY = menu ? std::max(44.f, 34.02f / aspect) : 68.04f;
    float halfX = halfY * aspect;
    float y = menu ? 10.f : 0.f;
    float k = 2.f / 400.f;
    return frustum(-halfX * k, halfX * k, (y - halfY) * k, (y + halfY) * k, 2.f, 34020.f) *
           shift({0, 0, -400});
}
} // namespace

@interface OPGame : UIViewController <GLKViewDelegate, UIDocumentPickerDelegate>
@end

@implementation OPGame {
    GLKView* _screen;
    CADisplayLink* _clock;
    OPControls* _controls;
    CMMotionManager* _motion;
    OPAudio* _music;
    std::unique_ptr<Stage> _stage;
    Avatar _dancer;
    phone::Keys _keys;
    phone::Tilt _tilt;
    NSString* _importedTitle;
    NSURL* _importedModel;
    BOOL _busy, _pickingAudio, _inactive;
    CFTimeInterval _origin;
    double _motionStart;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = [UIColor colorWithRed:.05 green:.035 blue:.12 alpha:1];
    self.view.multipleTouchEnabled = YES;
    _motion = [CMMotionManager new];
    EAGLContext* context = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];
    if (context && [EAGLContext setCurrentContext:context]) {
        _screen = [[GLKView alloc] initWithFrame:self.view.bounds context:context];
        _screen.drawableDepthFormat = GLKViewDrawableDepthFormat24;
        _screen.drawableColorFormat = GLKViewDrawableColorFormatRGBA8888;
        _screen.enableSetNeedsDisplay = NO;
        _screen.userInteractionEnabled = NO;
        _screen.delegate = self;
        [self.view addSubview:_screen];
        try {
            _stage = std::make_unique<Stage>(localPath(resource(@"type.png")));
            _dancer.load(localPath(resource(modelFile(0))));
        } catch (const std::exception& error) {
            NSLog(@"Stage initialization failed: %s", error.what());
            _stage.reset();
        }
    }
    if (!_stage) {
        UILabel* message = [[UILabel alloc] initWithFrame:self.view.bounds];
        message.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        message.text = @"ステージを準備できませんでした。\nアプリを再起動してください。";
        message.textAlignment = NSTextAlignmentCenter;
        message.numberOfLines = 0;
        message.textColor = UIColor.whiteColor;
        [self.view addSubview:message];
        return;
    }
    _controls = [[OPControls alloc] initWithFrame:self.view.bounds];
    _controls.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    __weak OPGame* weakGame = self;
    _controls.action = ^(OPAction action) {
      [weakGame performAction:action];
    };
    [self.view addSubview:_controls];
    NSUserDefaults* settings = NSUserDefaults.standardUserDefaults;
    _controls.difficulty = std::clamp<NSInteger>([settings integerForKey:@"difficulty"], 0, 2);
    _controls.motionMode = _motion.deviceMotionAvailable && [settings boolForKey:@"tilt"];
    _stage->game.id = (int)std::clamp<NSInteger>([settings integerForKey:@"song"], 0, 9);
    [self showMenu];
    _origin = CACurrentMediaTime();
    _clock = [CADisplayLink displayLinkWithTarget:self selector:@selector(drawFrame:)];
    _clock.preferredFramesPerSecond = 60;
    [_clock addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    [center addObserver:self
               selector:@selector(suspend:)
                   name:UIApplicationWillResignActiveNotification
                 object:nil];
    [center addObserver:self
               selector:@selector(activate:)
                   name:UIApplicationDidBecomeActiveNotification
                 object:nil];
    [center addObserver:self
               selector:@selector(interruption:)
                   name:AVAudioSessionInterruptionNotification
                 object:nil];
    [center addObserver:self
               selector:@selector(interruption:)
                   name:AVAudioSessionRouteChangeNotification
                 object:nil];
}

- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    if (!_stage)
        return;
    [_controls layoutIfNeeded];
    CGRect area = _controls.stageArea;
    if (_stage->mode == Playing) {
        CGFloat width = std::min(area.size.width, area.size.height / 2);
        area = CGRectMake(CGRectGetMidX(area) - width / 2, CGRectGetMidY(area) - width, width, 2 * width);
    }
    _screen.frame = area;
    _screen.contentScaleFactor = MIN(UIScreen.mainScreen.scale, 2.0);
}

- (void)drawFrame:(CADisplayLink*)link {
    if (_inactive || !_stage || CGRectIsEmpty(_screen.bounds))
        return;
    if (_stage->mode == Playing && !_stage->paused)
        [self advance];
    if (!_stage->paused)
        [_screen display];
}

- (void)glkView:(GLKView*)view drawInRect:(CGRect)rect {
    if (!view.drawableHeight || !view.drawableWidth)
        return;
    try {
        glViewport(0, 0, (GLsizei)view.drawableWidth, (GLsizei)view.drawableHeight);
        _stage->make(_dancer, float(CACurrentMediaTime() - _origin));
        _stage->render(_dancer,
                       projection(_stage->mode != Playing, float(view.drawableWidth) / view.drawableHeight));
    } catch (const std::exception& error) {
        NSLog(@"Draw failed: %s", error.what());
        [_clock invalidate];
        _clock = nil;
        [_music stop];
        [_motion stopDeviceMotionUpdates];
        UIApplication.sharedApplication.idleTimerDisabled = NO;
        [_controls showError:@"描画に失敗しました。アプリを再起動してください。"];
    }
}

- (NSString*)songTitle {
    return _stage->library.active ? _importedTitle
                                  : [NSString stringWithUTF8String:songs[_stage->game.id].title];
}

- (NSString*)scoreKey {
    NSString* title =
        _stage->library.active
            ? [NSString stringWithFormat:@"file-%llu", (unsigned long long)_stage->library.track->key]
            : [NSString stringWithFormat:@"song-%d", _stage->game.id];
    return [NSString
        stringWithFormat:@"best-%@-%ld-%ld", title, (long)_controls.difficulty, (long)_controls.motionMode];
}

- (void)showMenu {
    [_music stop];
    _music = nil;
    [_motion stopDeviceMotionUpdates];
    UIApplication.sharedApplication.idleTimerDisabled = NO;
    _stage->mode = Menu;
    _stage->paused = false;
    _stage->lean = _stage->downMM = 0;
    _stage->controls = _controls.motionMode ? Controls::Tilt : Controls::Auto;
    _stage->game.difficulty = (int)_controls.difficulty;
    _keys = {};
    NSUserDefaults* settings = NSUserDefaults.standardUserDefaults;
    [settings setInteger:_controls.difficulty forKey:@"difficulty"];
    [settings setBool:_controls.motionMode forKey:@"tilt"];
    [settings setInteger:_stage->game.id forKey:@"song"];
    NSString* avatar = [NSString stringWithUTF8String:_stage->modelName().c_str()];
    [_controls showMenuWithSong:self.songTitle
                            bpm:_stage->tempo()
                           best:[settings integerForKey:self.scoreKey]
                         avatar:avatar];
    [self.view setNeedsLayout];
}

- (void)message:(NSString*)text {
    UIAlertController* alert = [UIAlertController alertControllerWithTitle:@"Orbit Pop"
                                                                   message:text
                                                            preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault handler:nil]];
    [self presentViewController:alert animated:YES completion:nil];
}

- (void)performAction:(OPAction)action {
    if (_busy || !_stage)
        return;
    auto& g = _stage->game;
    auto& lib = _stage->library;
    switch (action) {
    case OPActionPrev:
    case OPActionNext: {
        int count = int(std::size(songs)) + (lib.track ? 1 : 0);
        int index = lib.active ? int(std::size(songs)) : g.id;
        index = (index + (action == OPActionNext ? 1 : -1) + count) % count;
        lib.active = index == int(std::size(songs));
        if (!lib.active)
            g.id = index;
        [self showMenu];
        break;
    }
    case OPActionAvatar: {
        int index = (_stage->model + 1) % (_importedModel ? 4 : 3);
        [self loadModel:index == 3 ? _importedModel : resource(modelFile(index)) index:index];
        break;
    }
    case OPActionImportMusic:
    case OPActionImportVRM: {
        _pickingAudio = action == OPActionImportMusic;
        UIDocumentPickerViewController* picker = [[UIDocumentPickerViewController alloc]
            initForOpeningContentTypes:@[ _pickingAudio ? UTTypeAudio : UTTypeData ]
                                asCopy:YES];
        picker.delegate = self;
        picker.allowsMultipleSelection = NO;
        [self presentViewController:picker animated:YES completion:nil];
        break;
    }
    case OPActionDifficulty:
    case OPActionMotion:
        if (_controls.motionMode && !_motion.deviceMotionAvailable) {
            _controls.motionMode = 0;
            [self message:@"この端末では傾きが取得できないため、自動で壁をよけます。"];
        }
        [self showMenu];
        break;
    case OPActionPlay:
    case OPActionRetry:
        [self prepareSong];
        break;
    case OPActionPause:
        [self pauseSong];
        break;
    case OPActionResume:
        [self resumeSong];
        break;
    case OPActionMenu:
        [self showMenu];
        break;
    }
}

// Import mode gives the app a private copy. A failed load leaves the current
// avatar or song selected. Only the current session retains the imports.
- (void)documentPicker:(UIDocumentPickerViewController*)picker didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
    NSURL* url = urls.firstObject;
    if (!url.isFileURL || _busy)
        return;
    if (!_pickingAudio) {
        [self loadModel:url index:3];
        return;
    }
    _busy = YES;
    [_controls showLoading:@"曲を解析しています…"];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      auto loaded = std::make_shared<std::unique_ptr<localmusic::Track>>();
      try {
          *loaded = OPImportTrack(url);
      } catch (const std::exception&) {
      }
      dispatch_async(dispatch_get_main_queue(), ^{
        self->_busy = NO;
        BOOL ok = bool(*loaded);
        if (ok) {
            auto& lib = self->_stage->library;
            lib.track = std::move(*loaded);
            lib.active = true;
            self->_importedTitle = url.lastPathComponent.stringByDeletingPathExtension;
        }
        [self showMenu];
        if (!ok)
            [self message:@"曲を読み込めません。3秒〜20分の保護されていない音源を選んでください。"];
      });
    });
}

- (void)loadModel:(NSURL*)url index:(int)index {
    if (_inactive)
        return;
    BOOL failed = NO;
    try {
        auto path = localPath(url);
        bool xyna = isXynaName(path);
        if (!xyna && ![url.pathExtension.lowercaseString isEqualToString:@"vrm"])
            throw std::invalid_argument("Not a VRM");
        if (std::filesystem::file_size(path) > 64 * 1024 * 1024)
            throw std::invalid_argument("Model too large");
        [EAGLContext setCurrentContext:_screen.context];
        _dancer.load(path);
        _stage->model = index;
        _stage->xyna = xyna;
        if (index == 3)
            _importedModel = url;
    } catch (const std::exception&) {
        failed = YES;
    }
    [self showMenu];
    if (failed)
        [self message:@"64 MB 以下の VRM、または配布時の XYNA-avatar_v1.0.0.zip を選んでください。"];
}

- (void)prepareSong {
    _busy = YES;
    [_music stop];
    _music = nil;
    [_motion stopDeviceMotionUpdates];
    const int index = _stage->game.id;
    const int level = (int)_controls.difficulty;
    OPPCM imported = _stage->library.active ? _stage->library.track->audio : nullptr;
    [_controls showLoading:_controls.motionMode ? @"いつもの角度で持ってね" : @"ライブを準備しています…"];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      OPAudio* song = imported ? [OPAudio local:imported] : [OPAudio builtIn:index difficulty:level];
      dispatch_async(dispatch_get_main_queue(), ^{
        self->_busy = NO;
        if (self->_inactive || !song || ![song play]) {
            [self showMenu];
            if (!self->_inactive)
                [self message:@"音声を再生できません。出力先を確認してもう一度お試しください。"];
            return;
        }
        self->_music = song;
        auto& stage = *self->_stage;
        if (stage.library.active)
            stage.library.track->start(stage.game);
        else
            stage.game.start(index, level);
        stage.paused = false;
        stage.mode = Playing;
        stage.duet = {};
        stage.lean = stage.downMM = 0;
        self->_keys = {};
        [self beginInput];
      });
    });
}

- (void)beginInput {
    _tilt = {};
    _motionStart = CACurrentMediaTime();
    if (_controls.motionMode) {
        _motion.deviceMotionUpdateInterval = 1. / 60;
        [_motion startDeviceMotionUpdates];
    }
    UIApplication.sharedApplication.idleTimerDisabled = YES;
    [_controls showPlayingWithSong:self.songTitle];
    [self.view setNeedsLayout];
}

- (void)advance {
    if (_busy || _stage->paused || _stage->mode != Playing)
        return;
    auto& g = _stage->game;
    double beat = _music.seconds * g.tempo() / 60;
    if (_music.finished)
        beat = g.finishBeat;
    phone::Pose pose;
    if (_controls.motionMode) {
        CMDeviceMotion* motion = _motion.deviceMotion;
        if (motion) {
            CMAcceleration gravity = motion.gravity;
            pose = _tilt.sample(gravity.x, gravity.y, gravity.z, motion.timestamp);
        }
        if (!pose.tracked && CACurrentMediaTime() - _motionStart > 1) {
            [self pauseSong];
            [self
                message:@"傾きが取得できません。縦向きで持って再開するか、選曲画面で自動を選んでください。"];
            return;
        }
        g.tick(beat, pose.lean, pose.tracked, 0, pose.drop);
    } else {
        pose = phone::assist(g, beat, _stage->style() % 2 ? 1 : -1);
    }
    _stage->lean = pose.lean;
    _stage->downMM = pose.drop;
    _stage->tracked = pose.tracked;
    [_music sync:g];
    if (g.over())
        [self finish];
    else if (_music.failed)
        [self pauseSong];
}

- (void)finish {
    [_music stop];
    [_motion stopDeviceMotionUpdates];
    UIApplication.sharedApplication.idleTimerDisabled = NO;
    _stage->mode = Result;
    _stage->paused = false;
    const auto& g = _stage->game;
    if (!g.failed()) {
        NSUserDefaults* settings = NSUserDefaults.standardUserDefaults;
        if (g.score > [settings integerForKey:self.scoreKey])
            [settings setInteger:g.score forKey:self.scoreKey];
        _stage->recordFinale();
    }
    [_controls showResult:!g.failed() score:g.score combo:g.best accuracy:(NSInteger)g.live.overall()];
    [self.view setNeedsLayout];
}

- (void)pauseSong {
    if (!_stage || _stage->mode != Playing || _stage->paused)
        return;
    [_music pause];
    [_motion stopDeviceMotionUpdates];
    UIApplication.sharedApplication.idleTimerDisabled = NO;
    _keys.cancel(_stage->game);
    if (_stage->game.over()) {
        [self finish];
        return;
    }
    _stage->paused = true;
    [_controls showPaused];
}

- (void)resumeSong {
    if (!_stage->paused || _inactive)
        return;
    if (![_music resume]) {
        [self message:@"音声を再開できません。出力先を確認してください。"];
        return;
    }
    _stage->paused = false;
    [self beginInput];
}

- (void)suspend:(NSNotification*)note {
    _inactive = YES;
    _clock.paused = YES;
    [self pauseSong];
    [EAGLContext setCurrentContext:_screen.context];
    glFinish();
}

- (void)activate:(NSNotification*)note {
    _inactive = NO;
    _clock.paused = NO;
}

- (void)interruption:(NSNotification*)note {
    if ([note.name isEqualToString:AVAudioSessionInterruptionNotification]) {
        if ([note.userInfo[AVAudioSessionInterruptionTypeKey] integerValue] !=
            AVAudioSessionInterruptionTypeBegan)
            return;
    } else if ([note.userInfo[AVAudioSessionRouteChangeReasonKey] integerValue] !=
               AVAudioSessionRouteChangeReasonOldDeviceUnavailable) {
        return;
    }
    dispatch_async(dispatch_get_main_queue(), ^{
      [self pauseSong];
    });
}

- (BOOL)acceptingTouches {
    return _stage && !_inactive && !_busy && _stage->mode == Playing && !_stage->paused;
}

- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    if (![self acceptingTouches])
        return;
    [self advance];
    if (![self acceptingTouches])
        return;
    unsigned mask = 0;
    for (UITouch* touch in touches) {
        CGPoint p = [touch locationInView:_screen];
        CGSize size = _screen.bounds.size;
        if (p.y < size.height * .55 || p.y > size.height || p.x < 0 || p.x >= size.width)
            continue;
        // The projected key centres are at -22.5, -7.5, 7.5 and 22.5 mm.
        float x = 68.04f * (p.x / size.width - .5f);
        int lane = std::clamp(int(std::floor(x / 15.f)) + 2, 0, 3);
        mask |= _keys.begin((uintptr_t)(__bridge void*)touch, lane);
    }
    _stage->game.pressMask(mask);
    [_music sync:_stage->game];
    if (_stage->game.over())
        [self finish];
}

- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    if (![self acceptingTouches])
        return;
    [self advance];
    if (![self acceptingTouches])
        return;
    for (UITouch* touch in touches)
        _keys.end(_stage->game, (uintptr_t)(__bridge void*)touch);
    [_music sync:_stage->game];
    if (_stage->game.over())
        [self finish];
}

- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    [self touchesEnded:touches withEvent:event];
}

#if TARGET_OS_SIMULATOR
#include "SimulatorChecks.inc"
#endif
@end

@interface OPDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic, strong) UIWindow* window;
@end

@implementation OPDelegate
- (BOOL)application:(UIApplication*)application didFinishLaunchingWithOptions:(NSDictionary*)options {
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    OPGame* game = [OPGame new];
    self.window.rootViewController = game;
    [self.window makeKeyAndVisible];
#if TARGET_OS_SIMULATOR
    if ([NSProcessInfo.processInfo.arguments containsObject:@"-orbit-smoke"])
        [game performSelector:@selector(runChecks) withObject:nil afterDelay:1.5];
#endif
    return YES;
}
@end

int main(int argc, char* argv[]) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass(OPDelegate.class));
    }
}
