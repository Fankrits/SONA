// Keeps overlay panels centred, `inset` points below the top of their display, and dynamically
// toggles click-through (`ignoresMouseEvents`) so the overlay window stays at its full open size
// on macOS without resizing on hover/close (avoiding Mission Control stretch and squish glitches).
// See pin.blood.
#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>

static CGFloat top_inset;
static CGFloat hit_w;
static CGFloat hit_h;
static uint32_t hit_flags; // 1 open/active, 2 accepts file drops, 4 key focus
static BOOL hit_configured;
static BOOL posting_synthetic;

static void ensure_layer_gravity(NSWindow *window) {
    for (NSView *sub in window.contentView.subviews) {
        CALayer *layer = sub.layer;
        if ([layer isKindOfClass:[CAMetalLayer class]] &&
            [layer.contentsGravity isEqualToString:kCAGravityResize]) {
            layer.contentsGravity = layer.geometryFlipped ? kCAGravityBottom : kCAGravityTop;
        }
    }
}

static void pin(NSWindow *window) {
    // Blood UI's overlay windows are the panels at the status bar level.
    if (![window isKindOfClass:[NSPanel class]] || window.level != NSStatusWindowLevel) return;
    ensure_layer_gravity(window);
    NSScreen *screen = window.screen ?: NSScreen.screens.firstObject;
    if (!screen) return;
    NSRect frame = window.frame;
    NSPoint origin = NSMakePoint(round(NSMidX(screen.frame) - NSWidth(frame) / 2),
                                 NSMaxY(screen.frame) - top_inset - NSHeight(frame));
    if (fabs(origin.x - frame.origin.x) > 0.5 || fabs(origin.y - frame.origin.y) > 0.5) {
        [window setFrameOrigin:origin];
    }
}

static NSPanel *overlay_panel(void) {
    for (NSWindow *window in NSApp.windows) {
        if ([window isKindOfClass:[NSPanel class]] && window.level == NSStatusWindowLevel) {
            return (NSPanel *)window;
        }
    }
    return nil;
}

static void pin_all(void) {
    for (NSWindow *window in NSApp.windows) pin(window);
}

static NSRect current_hit_rect(NSWindow *window, BOOL pad_for_drop) {
    NSRect frame = window.frame;
    if (!hit_configured || hit_w <= 0 || hit_h <= 0) return frame;
    CGFloat w = hit_w;
    CGFloat h = hit_h;
    if (pad_for_drop && !(hit_flags & 1u)) {
        w += 40.0;
        h += 16.0;
    }
    w = MIN(w, NSWidth(frame));
    h = MIN(h, NSHeight(frame));
    // Extend slightly above the top edge: NSPointInRect is half-open, so slamming the pointer
    // against the very top of the screen can produce y == NSMaxY(frame).
    return NSMakeRect(NSMidX(frame) - w / 2.0, NSMaxY(frame) - h, w, h + 2.0);
}

static BOOL drag_pasteboard_has_files(void) {
    NSPasteboard *board = [NSPasteboard pasteboardWithName:NSPasteboardNameDrag];
    return [board canReadObjectForClasses:@[ NSURL.class, NSFilePromiseReceiver.class ]
                                  options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }];
}

static void post_synthetic_move(NSWindow *window, NSPoint window_point) {
    if (posting_synthetic) return;
    posting_synthetic = YES;
    // Use NSEventTypeMouseMoved (not NSEventTypeMouseExited): AppKit throws on
    // mouseEventWithType:NSEventTypeMouseExited, and Blood UI's shell_mac.m handles
    // NSEventTypeMouseMoved directly for both enter and out-of-bounds leave.
    NSEvent *ev = [NSEvent mouseEventWithType:NSEventTypeMouseMoved
                                     location:window_point
                                modifierFlags:0
                                    timestamp:NSProcessInfo.processInfo.systemUptime
                                 windowNumber:window.windowNumber
                                      context:nil
                                  eventNumber:0
                                   clickCount:0
                                     pressure:0];
    if (ev) [NSApp postEvent:ev atStart:NO];
    posting_synthetic = NO;
}

static void sync_click_through(NSPoint mouse, BOOL is_drag, BOOL is_global, NSWindow *event_window) {
    if (!hit_configured || posting_synthetic) return;
    NSPanel *window = overlay_panel();
    if (!window) return;

    BOOL button_down = (NSEvent.pressedMouseButtons & 1u) != 0;
    BOOL drops_on = (hit_flags & 2u) != 0;
    BOOL was_ignoring = window.ignoresMouseEvents;

    // While scrubbing or dragging a tile off the shelf (started inside the island), keep events.
    if (button_down && !was_ignoring) return;

    BOOL pad_for_drop = NO;
    if (is_drag && was_ignoring) {
        if (!drops_on || !drag_pasteboard_has_files()) return;
        pad_for_drop = YES;
    }

    NSRect rect = current_hit_rect(window, pad_for_drop);
    BOOL inside = NSPointInRect(mouse, rect);

    if (inside) {
        if (was_ignoring) {
            [window setIgnoresMouseEvents:NO];
            if (!is_drag) {
                NSPoint local = [window convertPointFromScreen:mouse];
                local.x = MAX(0.0, MIN(local.x, NSWidth(window.frame) - 1.0));
                local.y = MAX(0.0, MIN(local.y, NSHeight(window.frame) - 1.0));
                post_synthetic_move(window, local);
            }
        }
    } else if (!was_ignoring) {
        if (is_global) {
            // Cursor jumped directly to another app: deliver an out-of-bounds move so the island
            // closes cleanly before passing subsequent events through.
            post_synthetic_move(window, NSMakePoint(-10000, -10000));
            [window setIgnoresMouseEvents:YES];
        } else if (event_window == window) {
            // Blood UI is about to receive this move outside the silhouette; pass through on next turn.
            dispatch_async(dispatch_get_main_queue(), ^{
                if (!hit_configured || (NSEvent.pressedMouseButtons & 1u) != 0) return;
                NSPanel *w = overlay_panel();
                if (!w || w.ignoresMouseEvents) return;
                if (!NSPointInRect(NSEvent.mouseLocation, current_hit_rect(w, NO))) {
                    [w setIgnoresMouseEvents:YES];
                }
            });
        } else {
            [window setIgnoresMouseEvents:YES];
        }
    }
}

static void install_monitors(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSEventMask mask = NSEventMaskMouseMoved | NSEventMaskLeftMouseDragged |
                           NSEventMaskLeftMouseDown | NSEventMaskLeftMouseUp;
        [NSEvent addGlobalMonitorForEventsMatchingMask:mask handler:^(NSEvent *event) {
            BOOL is_drag = event.type == NSEventTypeLeftMouseDragged;
            sync_click_through(NSEvent.mouseLocation, is_drag, YES, nil);
        }];
        [NSEvent addLocalMonitorForEventsMatchingMask:mask handler:^NSEvent *(NSEvent *event) {
            BOOL is_drag = event.type == NSEventTypeLeftMouseDragged;
            sync_click_through(NSEvent.mouseLocation, is_drag, NO, event.window);
            return event;
        }];
    });
}

void sona_pin_top(float inset) {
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

void sona_set_hit_rect(float w, float h, uint32_t flags) {
    install_monitors();
    NSPanel *window = overlay_panel();
    if (!window) return;
    if (hit_configured && fabs(hit_w - w) < 0.5 && fabs(hit_h - h) < 0.5 && hit_flags == flags) {
        return;
    }
    hit_w = w;
    hit_h = h;
    hit_flags = flags;
    hit_configured = YES;
    ensure_layer_gravity(window);
    if ((NSEvent.pressedMouseButtons & 1u) != 0 && !window.ignoresMouseEvents) return;
    BOOL inside = NSPointInRect(NSEvent.mouseLocation, current_hit_rect(window, NO));
    window.ignoresMouseEvents = !inside;
}
