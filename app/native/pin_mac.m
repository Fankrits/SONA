// Keeps overlay panels centred, `inset` points below the top of their display. See pin.blood.
#import <AppKit/AppKit.h>

static CGFloat top_inset;

static void pin(NSWindow *window) {
    // Blood UI's overlay windows are the panels at the status bar level.
    if (![window isKindOfClass:[NSPanel class]] || window.level != NSStatusWindowLevel) return;
    NSScreen *screen = window.screen ?: NSScreen.screens.firstObject;
    if (!screen) return;
    NSRect frame = window.frame;
    NSPoint origin = NSMakePoint(round(NSMidX(screen.frame) - NSWidth(frame) / 2),
                                 NSMaxY(screen.frame) - top_inset - NSHeight(frame));
    if (!NSEqualPoints(origin, frame.origin)) [window setFrameOrigin:origin];
}

static void pin_all(void) {
    for (NSWindow *window in NSApp.windows) pin(window);
}

void blood_island_pin_top(float inset) {
    top_inset = inset;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
        // Delivered during the resize itself, so the window never shows off centre.
        for (NSNotificationName name in @[ NSWindowDidResizeNotification, NSWindowDidMoveNotification ]) {
            [center addObserverForName:name object:nil queue:nil
                            usingBlock:^(NSNotification *note) { pin(note.object); }];
        }
        [center addObserverForName:NSApplicationDidChangeScreenParametersNotification object:nil queue:nil
                        usingBlock:^(NSNotification *note) { pin_all(); }];
    });
    pin_all();
}
