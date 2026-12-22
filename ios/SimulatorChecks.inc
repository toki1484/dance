// Compiled for the Simulator only. CI waits for each checkpoint and takes
// actual screen captures, including the UIKit controls and live GL surface.
- (void)checkpoint:(NSString*)name {
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:name];
    [name writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nullptr];
    NSLog(@"OrbitPop checkpoint %@", name);
}

- (void)tapControl:(NSString*)name {
    NSMutableArray* views = [NSMutableArray arrayWithObject:_controls];
    while (views.count) {
        UIView* view = views.lastObject;
        [views removeLastObject];
        if (view.hidden)
            continue;
        if ([view.accessibilityIdentifier isEqualToString:name] && [view isKindOfClass:UIButton.class]) {
            [(UIButton*)view sendActionsForControlEvents:UIControlEventTouchUpInside];
            return;
        }
        [views addObjectsFromArray:view.subviews];
    }
    [self checkpoint:@"error"];
}

- (void)runChecks {
    if (!_stage || !_screen.drawableWidth || !_clock.valid || glGetError() != GL_NO_ERROR) {
        [self checkpoint:@"error"];
        return;
    }
    _stage->game.id = 0;
    _controls.motionMode = 0;
    _controls.difficulty = 0;
    [self tapControl:@"next"];
    [self tapControl:@"next"];
    [self tapControl:@"avatar"];
    if (_stage->game.id != 2 || _stage->model != 1) {
        [self checkpoint:@"error"];
        return;
    }
    [self tapControl:@"avatar"];
    [self tapControl:@"avatar"];
    [self checkpoint:@"selection"];
    [self performSelector:@selector(startChecks) withObject:nil afterDelay:3];
}

- (void)startChecks {
    [self tapControl:@"play"];
    [self performSelector:@selector(playChecks) withObject:nil afterDelay:4];
}

- (void)playChecks {
    if (_stage->mode != Playing || _stage->game.beat < 1 || _music.failed || _stage->paused) {
        [self checkpoint:@"error"];
        return;
    }
    [self checkpoint:@"playing"];
    [self performSelector:@selector(pauseChecks) withObject:nil afterDelay:3];
}

- (void)pauseChecks {
    [self tapControl:@"pause"];
    if (!_stage->paused) {
        [self checkpoint:@"error"];
        return;
    }
    [self checkpoint:@"paused"];
    [self performSelector:@selector(finalChecks) withObject:nil afterDelay:3];
}

- (void)finalChecks {
    [self tapControl:@"resume"];
    if (_stage->paused || _music.failed) {
        [self checkpoint:@"error"];
        return;
    }
    [self tapControl:@"pause"];
    [self tapControl:@"menu"];
    if (_stage->mode != Menu || glGetError() != GL_NO_ERROR || !_clock.valid) {
        [self checkpoint:@"error"];
        return;
    }
    [self checkpoint:@"passed"];
}
