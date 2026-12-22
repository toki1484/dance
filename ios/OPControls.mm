#import "OPControls.h"
#import <QuartzCore/QuartzCore.h>
#include <cmath>

namespace {
constexpr unsigned ink = 0x151332, ice = 0x70edff, rose = 0xff83b6, mint = 0x71ffda;
constexpr unsigned paper = 0xfffbff, lilac = 0xd5ceff, button = 0x39345d;
constexpr CGFloat playHeader = 44, menuHeader = 56;

UIColor* tint(unsigned rgb, CGFloat alpha = 1) {
    return [UIColor colorWithRed:(rgb >> 16) / 255.0
                           green:((rgb >> 8) & 255) / 255.0
                            blue:(rgb & 255) / 255.0
                           alpha:alpha];
}

UIFont* rounded(CGFloat size, UIFontWeight weight) {
    UIFont* font = [UIFont systemFontOfSize:size weight:weight];
    UIFontDescriptor* face =
        [font.fontDescriptor fontDescriptorWithDesign:UIFontDescriptorSystemDesignRounded];
    return face ? [UIFont fontWithDescriptor:face size:size] : font;
}

NSString* number(NSInteger n) {
    return [NSNumberFormatter localizedStringFromNumber:@(n) numberStyle:NSNumberFormatterDecimalStyle];
}

UILabel* label(UIView* parent, CGFloat size, unsigned color, UIFontWeight weight = UIFontWeightBold) {
    UILabel* view = [[UILabel alloc] init];
    view.textAlignment = NSTextAlignmentCenter;
    view.font = rounded(size, weight);
    view.textColor = tint(color);
    view.adjustsFontSizeToFitWidth = YES;
    view.minimumScaleFactor = .70;
    view.lineBreakMode = NSLineBreakByTruncatingTail;
    [parent addSubview:view];
    return view;
}

UIImage* symbol(NSString* name, CGFloat size = 15) {
    UIImageSymbolConfiguration* config =
        [UIImageSymbolConfiguration configurationWithPointSize:size weight:UIImageSymbolWeightBold];
    return [UIImage systemImageNamed:name withConfiguration:config];
}

void roundCorners(UIView* view, CGFloat radius) {
    view.layer.cornerRadius = radius;
    view.layer.cornerCurve = kCACornerCurveContinuous;
}

UIView* card(UIView* parent) {
    UIView* view = [[UIView alloc] init];
    view.backgroundColor = tint(0x201c41, .97);
    roundCorners(view, 26);
    view.layer.borderColor = tint(lilac, .24).CGColor;
    view.layer.borderWidth = 1;
    view.layer.shadowColor = tint(0x03021e).CGColor;
    view.layer.shadowOffset = CGSizeMake(0, 6);
    view.layer.shadowOpacity = .33;
    view.layer.shadowRadius = 14;
    [parent addSubview:view];
    return view;
}

void title(UIButton* control, NSString* caption) {
    NSString* value = caption.length && [control imageForState:UIControlStateNormal]
                          ? [@"  " stringByAppendingString:caption]
                          : caption;
    [control setTitle:value forState:UIControlStateNormal];
    control.accessibilityLabel = caption;
}

enum class Screen { Menu, Playing, Pause, Result, Loading, Error };
} // namespace

@implementation OPControls {
    Screen _screen;
    BOOL _playingArea;
    UIView *_header, *_songCard, *_playStrip;
    UILabel *_brand, *_song, *_metadata, *_nowPlaying, *_level;
    UIButton *_avatar, *_importVRM, *_prev, *_next, *_importMusic, *_play, *_pause;
    UISegmentedControl *_difficultyPicker, *_motionPicker;
    UILabel* _motionLabel;

    UIView *_shade, *_dialog;
    UILabel *_status, *_dialogSong, *_score, *_stats;
    UIButton *_resume, *_retry, *_menu;
    UIActivityIndicatorView* _spinner;
}

- (void)invoke:(UIControl*)sender {
    OPAction event = (OPAction)sender.tag;
    if (event == OPActionDifficulty)
        self.difficulty = _difficultyPicker.selectedSegmentIndex;
    if (self.action)
        self.action(event);
}

- (UIButton*)buttonIn:(UIView*)parent
                event:(OPAction)event
           identifier:(NSString*)identifier
                 icon:(NSString*)icon
              caption:(NSString*)caption {
    UIButton* control = [UIButton buttonWithType:UIButtonTypeSystem];
    control.tag = event;
    control.accessibilityIdentifier = identifier;
    control.exclusiveTouch = event != OPActionPause;
    control.titleLabel.font = rounded(14, UIFontWeightBold);
    control.titleLabel.adjustsFontSizeToFitWidth = YES;
    control.titleLabel.minimumScaleFactor = .74;
    control.titleLabel.lineBreakMode = NSLineBreakByTruncatingTail;
    [control setImage:symbol(icon) forState:UIControlStateNormal];
    title(control, caption);
    [control addTarget:self action:@selector(invoke:) forControlEvents:UIControlEventTouchUpInside];
    BOOL primary = event == OPActionPlay || event == OPActionResume;
    control.backgroundColor = tint(primary ? mint : button);
    control.tintColor = tint(primary ? ink : paper);
    [control setTitleColor:control.tintColor forState:UIControlStateNormal];
    if (primary)
        control.titleLabel.font = rounded(18, UIFontWeightHeavy);
    roundCorners(control, primary ? 17 : 14);
    [parent addSubview:control];
    return control;
}

- (UISegmentedControl*)picker:(NSArray<NSString*>*)titles
                        event:(OPAction)event
                   identifier:(NSString*)identifier
                        label:(NSString*)name {
    UISegmentedControl* control = [[UISegmentedControl alloc] initWithItems:titles];
    control.tag = event;
    control.accessibilityIdentifier = identifier;
    control.accessibilityLabel = name;
    control.exclusiveTouch = YES;
    control.backgroundColor = tint(ink);
    control.selectedSegmentTintColor = tint(lilac);
    const UIControlState states[] = {UIControlStateNormal, UIControlStateSelected};
    for (UIControlState state : states) {
        [control setTitleTextAttributes:@{
            NSFontAttributeName : rounded(13, UIFontWeightHeavy),
            NSForegroundColorAttributeName : tint(state ? ink : paper)
        }
                               forState:state];
    }
    [control addTarget:self action:@selector(invoke:) forControlEvents:UIControlEventValueChanged];
    [_songCard addSubview:control];
    return control;
}

- (void)buildMenu {
    _header = [[UIView alloc] init];
    [self addSubview:_header];
    _brand = label(_header, 28, ice, UIFontWeightBlack);
    _brand.textAlignment = NSTextAlignmentLeft;
    _brand.shadowColor = tint(ink);
    _brand.shadowOffset = CGSizeMake(0, 2);
    NSMutableAttributedString* wordmark = [[NSMutableAttributedString alloc] initWithString:@"Orbit Pop"];
    [wordmark addAttribute:NSForegroundColorAttributeName value:tint(rose) range:NSMakeRange(6, 3)];
    _brand.attributedText = wordmark;

    _avatar = [self buttonIn:_header
                       event:OPActionAvatar
                  identifier:@"avatar"
                        icon:@"arrow.triangle.2.circlepath"
                     caption:@"Melo"];
    _avatar.accessibilityHint = @"次のアバターに切り替えます";
    _importVRM = [self buttonIn:_header
                          event:OPActionImportVRM
                     identifier:@"importVRM"
                           icon:@"plus"
                        caption:@"VRM"];
    _importVRM.accessibilityLabel = @"VRMを読み込む";

    _songCard = card(self);
    _prev = [self buttonIn:_songCard
                     event:OPActionPrev
                identifier:@"previous"
                      icon:@"chevron.left"
                   caption:@""];
    _next = [self buttonIn:_songCard event:OPActionNext identifier:@"next" icon:@"chevron.right" caption:@""];
    _prev.accessibilityLabel = @"前の曲";
    _next.accessibilityLabel = @"次の曲";
    _song = label(_songCard, 23, paper, UIFontWeightHeavy);
    _song.accessibilityIdentifier = @"songTitle";
    _metadata = label(_songCard, 12, lilac);
    _difficultyPicker = [self picker:@[ @"EASY", @"NORMAL", @"HARD" ]
                               event:OPActionDifficulty
                          identifier:@"difficulty"
                               label:@"難易度"];
    _motionLabel = label(_songCard, 12, lilac);
    _motionLabel.text = @"壁よけ";
    _motionPicker = [self picker:@[ @"自動", @"傾き" ]
                           event:OPActionMotion
                      identifier:@"motion"
                           label:@"壁よけ"];
    _importMusic = [self buttonIn:_songCard
                            event:OPActionImportMusic
                       identifier:@"importMusic"
                             icon:@"music.note"
                          caption:@"曲を追加"];
    _play = [self buttonIn:_songCard
                     event:OPActionPlay
                identifier:@"play"
                      icon:@"play.fill"
                   caption:@"ライブ開始"];
}

- (void)buildPlayStrip {
    _playStrip = [[UIView alloc] init];
    [self addSubview:_playStrip];
    _level = label(_playStrip, 12, mint, UIFontWeightHeavy);
    _level.textAlignment = NSTextAlignmentLeft;
    _nowPlaying = label(_playStrip, 16, paper);
    _pause = [self buttonIn:_playStrip
                      event:OPActionPause
                 identifier:@"pause"
                       icon:@"pause.fill"
                    caption:@""];
    _pause.accessibilityLabel = @"一時停止";
}

- (void)buildDialog {
    _shade = [[UIView alloc] init];
    _shade.backgroundColor = tint(0x090622, .69);
    _shade.accessibilityViewIsModal = YES;
    [self addSubview:_shade];
    _dialog = card(_shade);
    _status = label(_dialog, 25, mint, UIFontWeightHeavy);
    _dialogSong = label(_dialog, 16, lilac);
    _score = label(_dialog, 38, paper, UIFontWeightBlack);
    _score.accessibilityIdentifier = @"resultScore";
    _stats = label(_dialog, 15, lilac);
    _resume = [self buttonIn:_dialog
                       event:OPActionResume
                  identifier:@"resume"
                        icon:@"play.fill"
                     caption:@"再開"];
    _retry = [self buttonIn:_dialog
                      event:OPActionRetry
                 identifier:@"retry"
                       icon:@"arrow.clockwise"
                    caption:@"もう一度"];
    _menu = [self buttonIn:_dialog
                     event:OPActionMenu
                identifier:@"menu"
                      icon:@"music.note.list"
                   caption:@"選曲へ"];
    _spinner =
        [[UIActivityIndicatorView alloc] initWithActivityIndicatorStyle:UIActivityIndicatorViewStyleMedium];
    _spinner.color = tint(ice);
    [_dialog addSubview:_spinner];
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
        self.backgroundColor = UIColor.clearColor;
        [self buildMenu];
        [self buildPlayStrip];
        [self buildDialog];
        self.difficulty = 0;
        self.motionMode = 0;
        _playStrip.hidden = _shade.hidden = YES;
    }
    return self;
}

- (NSInteger)difficulty {
    return _difficultyPicker.selectedSegmentIndex;
}

- (void)setDifficulty:(NSInteger)value {
    static constexpr unsigned colors[] = {mint, ice, rose};
    NSInteger index = MIN(MAX(value, 0), 2);
    _difficultyPicker.selectedSegmentIndex = index;
    _difficultyPicker.selectedSegmentTintColor = tint(colors[index]);
    _level.text = [_difficultyPicker titleForSegmentAtIndex:index];
    _level.textColor = tint(colors[index]);
}

- (NSInteger)motionMode {
    return _motionPicker.selectedSegmentIndex;
}

- (void)setMotionMode:(NSInteger)value {
    _motionPicker.selectedSegmentIndex = value == 1 ? 1 : 0;
}

- (void)display:(Screen)screen {
    BOOL changed = _screen != screen;
    _screen = screen;
    _header.hidden = _songCard.hidden = screen != Screen::Menu;
    _playStrip.hidden = screen != Screen::Playing;
    _shade.hidden = screen == Screen::Playing || screen == Screen::Menu;
    _resume.hidden = screen != Screen::Pause;
    BOOL message = screen == Screen::Loading || screen == Screen::Error;
    _retry.hidden = _menu.hidden = _dialogSong.hidden = message;
    _status.numberOfLines = message ? 2 : 1;
    _status.font = rounded(message ? 17 : 25, UIFontWeightHeavy);
    _stats.hidden = _score.hidden = screen != Screen::Result;
    _dialogSong.text = _nowPlaying.text;
    if (screen == Screen::Loading)
        [_spinner startAnimating];
    else
        [_spinner stopAnimating];
    [self setNeedsLayout];
    if (changed)
        UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, nil);
}

- (void)showMenuWithSong:(NSString*)song bpm:(double)bpm best:(NSInteger)best avatar:(NSString*)avatar {
    _playingArea = NO;
    _song.text = song;
    _metadata.text = [NSString stringWithFormat:@"%.0f BPM    ·    BEST  %@", bpm, number(best)];
    title(_avatar, avatar);
    [self display:Screen::Menu];
}

- (void)showPlayingWithSong:(NSString*)song {
    _playingArea = YES;
    _nowPlaying.text = song;
    [self display:Screen::Playing];
}

- (void)showPaused {
    _status.text = @"一時停止";
    _status.textColor = tint(ice);
    [self display:Screen::Pause];
}

- (void)showResult:(BOOL)cleared score:(NSInteger)score combo:(NSInteger)combo accuracy:(NSInteger)percent {
    _status.text = cleared ? @"LIVE CLEAR!" : @"ライブ終了";
    _status.textColor = tint(cleared ? mint : rose);
    _score.text = [NSString stringWithFormat:@"%@ pt", number(score)];
    _stats.text =
        [NSString stringWithFormat:@"最大コンボ  %@     正答率  %ld%%", number(combo), (long)percent];
    [self display:Screen::Result];
}

- (void)showLoading:(NSString*)message {
    _status.text = message;
    _status.textColor = tint(paper);
    [self display:Screen::Loading];
}

- (void)showError:(NSString*)message {
    _status.text = message;
    _status.textColor = tint(rose);
    [self display:Screen::Error];
}

- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
    UIView* hit = [super hitTest:point withEvent:event];
    if (_screen == Screen::Playing && hit != _pause && ![hit isDescendantOfView:_pause])
        return nil;
    return hit;
}

- (CGRect)stageArea {
    CGRect safe = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    CGFloat header = _playingArea ? playHeader : menuHeader;
    CGFloat footer = _playingArea ? 0 : MIN(255, MAX(240, std::floor(CGRectGetHeight(safe) * .34)));
    return CGRectMake(CGRectGetMinX(safe), CGRectGetMinY(safe) + header, CGRectGetWidth(safe),
                      MAX(0, CGRectGetHeight(safe) - header - footer));
}

- (void)layoutMenu:(CGRect)safe width:(CGFloat)width {
    CGFloat x = CGRectGetMidX(safe) - width * .5;
    _header.frame = CGRectMake(x, CGRectGetMinY(safe), width, menuHeader);
    CGFloat avatarWidth = MIN(144, std::floor(width * .33));
    CGFloat avatarX = width - 82 - avatarWidth;
    _brand.frame = CGRectMake(2, 6, avatarX - 10, 44);
    _avatar.frame = CGRectMake(avatarX, 6, avatarWidth, 44);
    _importVRM.frame = CGRectMake(width - 74, 6, 74, 44);

    CGFloat top = CGRectGetMaxY(self.stageArea) + 4;
    CGFloat height = CGRectGetMaxY(safe) - top - 8;
    _songCard.frame = CGRectMake(x, top, width, height);
    _prev.frame = CGRectMake(12, 12, 44, 44);
    _next.frame = CGRectMake(width - 56, 12, 44, 44);
    _song.frame = CGRectMake(61, 8, width - 122, 28);
    _metadata.frame = CGRectMake(61, 37, width - 122, 20);

    CGFloat inner = width - 24;
    CGFloat gap = std::floor((height - 212) / 3);
    CGFloat row = 62 + gap;
    _difficultyPicker.frame = CGRectMake(12, row, inner, 44);
    row += 44 + gap;
    CGFloat musicWidth = std::floor(inner * .37);
    _motionLabel.frame = CGRectMake(12, row, 42, 44);
    _motionPicker.frame = CGRectMake(58, row, inner - musicWidth - 56, 44);
    _importMusic.frame = CGRectMake(width - 12 - musicWidth, row, musicWidth, 44);
    _play.frame = CGRectMake(12, height - 62, inner, 50);
}

- (void)layoutDialog:(CGRect)safe width:(CGFloat)width {
    _shade.frame = self.bounds;
    BOOL paused = _screen == Screen::Pause;
    BOOL message = _screen == Screen::Loading || _screen == Screen::Error;
    CGFloat height = message ? 116 : paused ? 218 : 246;
    _dialog.frame =
        CGRectMake(CGRectGetMidX(safe) - width * .5, CGRectGetMidY(safe) - height * .5, width, height);
    _spinner.center = CGPointMake(width * .5, 32);
    CGFloat w = width - 32;
    _status.frame =
        CGRectMake(16, message ? (_screen == Screen::Loading ? 48 : 31) : 17, w, message ? 54 : 35);
    _dialogSong.frame = CGRectMake(16, 53, w, 23);
    _score.frame = CGRectMake(16, 86, w, 50);
    _stats.frame = CGRectMake(16, 137, w, 24);
    _resume.frame = CGRectMake(16, 91, w, 50);
    CGFloat column = std::floor((w - 10) * .5);
    _retry.frame = CGRectMake(16, height - 65, column, 48);
    _menu.frame = CGRectMake(26 + column, height - 65, column, 48);
}

- (void)layoutSubviews {
    [super layoutSubviews];
    CGRect safe = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    if (CGRectGetWidth(safe) < 270 || CGRectGetHeight(safe) < 310)
        return;
    CGFloat width = MIN(480, CGRectGetWidth(safe) - 24);
    if (!_header.hidden)
        [self layoutMenu:safe width:width];
    if (!_playStrip.hidden) {
        _playStrip.frame =
            CGRectMake(CGRectGetMidX(safe) - width * .5, CGRectGetMinY(safe), width, playHeader);
        _level.frame = CGRectMake(0, 0, 66, playHeader);
        _nowPlaying.frame = CGRectMake(68, 0, width - 136, playHeader);
        _pause.frame = CGRectMake(width - 44, 0, 44, 44);
    }
    if (!_shade.hidden)
        [self layoutDialog:safe width:width];
}
@end
