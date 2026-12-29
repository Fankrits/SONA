// The macOS side of Blood Island: file drag and drop, the menu bar item, AirDrop, file panels,
// thumbnails, login items and updates. desktop.blood declares the calls and core/native.blood
// reads the events. Everything runs on the main thread, where Blood's event loop runs.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#import <ImageIO/ImageIO.h>
#import <QuickLookThumbnailing/QuickLookThumbnailing.h>
#import <ServiceManagement/ServiceManagement.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <objc/runtime.h>
#include <fcntl.h>
#include <unistd.h>

#define SIDE 96              // a thumbnail's width and height in pixels
#define MAX_PATHS 256        // further files in one drop or panel are left out
#define THUMB_FAILED_LIMIT 256

static NSMutableArray<NSData *> *events; // each one a list of fields separated by NUL bytes
static int wake[2] = { -1, -1 };          // a byte per event wakes Blood's event loop
static NSString *drops_dir;               // where promised files are written
static NSEvent *press;                    // the press that may start a drag off the shelf
static NSWindow *dragged_from;

static NSString *text_of(const uint8_t *bytes, uint64_t len) {
    return [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding] ?: @"";
}

static void push(NSArray<NSString *> *fields) {
    NSData *event = [[fields componentsJoinedByString:@"\0"] dataUsingEncoding:NSUTF8StringEncoding];
    if (!event) return; // a name that is not valid Unicode
    [events addObject:event];
    if (wake[1] >= 0) (void)write(wake[1], "", 1);
}

static void push_paths(NSString *kind, NSString *second, NSArray<NSURL *> *urls) {
    NSMutableArray<NSString *> *fields = [NSMutableArray arrayWithObjects:kind, second, nil];
    for (NSURL *url in urls) {
        NSString *path = url.filePathURL.path;
        if (fields.count == 2 + MAX_PATHS) break;
        // NUL separates the fields, so a crafted URL holding one would read as two files.
        if (path && ![path containsString:@"\0"]) [fields addObject:path];
    }
    push(fields);
}

static OSStatus search_hotkey_pressed(EventHandlerCallRef next, EventRef event, void *user) {
    (void)next;
    (void)user;
    EventHotKeyID key_id = { 0, 0 };
    if (GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, NULL,
                          sizeof(key_id), NULL, &key_id) != noErr) {
        return noErr;
    }
    if (key_id.id == 1) {
        push(@[ @"hotkey", @"search" ]);
    } else if (key_id.id == 2) {
        push(@[ @"hotkey", @"agent" ]);
    } else if (key_id.id == 3) {
        push(@[ @"hotkey", @"send-agent" ]);
    }
    return noErr;
}

static EventHotKeyRef hot_keys[3];
static uint32_t current_hotkeys[3] = { 1, 1, 1 };

static void register_hotkey(uint32_t slot, uint32_t kind) {
    if (slot < 1 || slot > 3) return;
    static BOOL installed;
    if (!installed) {
        EventTypeSpec spec = { kEventClassKeyboard, kEventHotKeyPressed };
        InstallApplicationEventHandler(&search_hotkey_pressed, 1, &spec, NULL, NULL);
        installed = YES;
    }
    uint32_t idx = slot - 1;
    if (hot_keys[idx]) {
        UnregisterEventHotKey(hot_keys[idx]);
        hot_keys[idx] = NULL;
    }
    current_hotkeys[idx] = kind;
    UInt32 key_code = 0;
    UInt32 mods = 0;
    if (slot == 1) {
        if (kind == 1) {
            key_code = kVK_Space;
            mods = optionKey;
        } else if (kind == 2) {
            key_code = kVK_Space;
            mods = controlKey;
        } else if (kind == 3) {
            key_code = kVK_ANSI_K;
            mods = cmdKey | shiftKey;
        } else {
            return;
        }
    } else if (slot == 2) {
        if (kind == 1) {
            key_code = kVK_ANSI_J;
            mods = optionKey;
        } else if (kind == 2) {
            key_code = kVK_ANSI_J;
            mods = controlKey;
        } else if (kind == 3) {
            key_code = kVK_ANSI_J;
            mods = cmdKey | shiftKey;
        } else {
            return;
        }
    } else {
        if (kind == 1) {
            key_code = kVK_ANSI_J;
            mods = optionKey | shiftKey;
        } else if (kind == 2) {
            key_code = kVK_ANSI_J;
            mods = controlKey | shiftKey;
        } else if (kind == 3) {
            key_code = kVK_ANSI_L;
            mods = cmdKey | shiftKey;
        } else {
            return;
        }
    }
    EventHotKeyID key_id = { 'BISR', slot };
    RegisterEventHotKey(key_code, mods, key_id, GetApplicationEventTarget(), 0, &hot_keys[idx]);
}

static void register_all_hotkeys(void) {
    for (uint32_t slot = 1; slot <= 3; slot++) {
        register_hotkey(slot, current_hotkeys[slot - 1]);
    }
}

void blood_island_set_search_hotkey(uint32_t kind) {
    if (kind == current_hotkeys[0]) return;
    register_hotkey(1, kind);
}

void blood_island_set_agent_hotkey(uint32_t kind) {
    if (kind == current_hotkeys[1]) return;
    register_hotkey(2, kind);
}

void blood_island_set_send_hotkey(uint32_t kind) {
    if (kind == current_hotkeys[2]) return;
    register_hotkey(3, kind);
}

uint64_t blood_island_read_text_input(uint32_t mode, uint8_t *out, uint64_t cap) {
    if (!out || cap == 0) return 0;
    @autoreleasepool {
        if (mode == 1 && AXIsProcessTrusted()) {
            CGEventRef down = CGEventCreateKeyboardEvent(NULL, (CGKeyCode)8, true);
            CGEventRef up = CGEventCreateKeyboardEvent(NULL, (CGKeyCode)8, false);
            if (down && up) {
                CGEventSetFlags(down, kCGEventFlagMaskCommand);
                CGEventSetFlags(up, kCGEventFlagMaskCommand);
                CGEventPost(kCGHIDEventTap, down);
                CGEventPost(kCGHIDEventTap, up);
                CFRelease(down);
                CFRelease(up);
                usleep(80000);
            } else {
                if (down) CFRelease(down);
                if (up) CFRelease(up);
            }
        }
        NSString *text = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
        if (!text.length) return 0;
        NSData *utf8 = [text dataUsingEncoding:NSUTF8StringEncoding];
        if (!utf8.length) return 0;
        uint64_t len = utf8.length < cap ? (uint64_t)utf8.length : cap;
        memcpy(out, utf8.bytes, (size_t)len);
        return len;
    }
}

int32_t blood_island_start(const uint8_t *drops, uint64_t len) {
    if (events) return wake[0];
    drops_dir = text_of(drops, len);
    events = [NSMutableArray array];
    if (pipe(wake) != 0) return -1;
    for (int i = 0; i < 2; i++) {
        fcntl(wake[i], F_SETFL, O_NONBLOCK);
        fcntl(wake[i], F_SETFD, FD_CLOEXEC);
    }
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown handler:^NSEvent *(NSEvent *event) {
        press = event;
        return event;
    }];
    register_all_hotkeys();
    return wake[0];
}

uint64_t blood_island_next_event(uint8_t *out, uint64_t cap) {
    char drain[64];
    while (wake[0] >= 0 && read(wake[0], drain, sizeof drain) > 0) {}
    while (events.count) {
        NSData *event = events.firstObject;
        [events removeObjectAtIndex:0];
        if (event.length > cap) continue;
        memcpy(out, event.bytes, event.length);
        return event.length;
    }
    return 0;
}

// ---- A tile dragged off the shelf ----

// AppKit keeps the release that ends a drag session, so Blood UI would think the button is
// still down. It gets one in the window's corner, or far outside, never on a tile.
static void release_button(NSWindow *window) {
    NSPoint mouse = [window convertPointFromScreen:NSEvent.mouseLocation];
    BOOL inside = NSPointInRect(mouse, NSMakeRect(0, 0, NSWidth(window.frame), NSHeight(window.frame)));
    NSEvent *up = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp
                                     location:inside ? NSMakePoint(1, 1) : NSMakePoint(-10000, -10000)
                                modifierFlags:0
                                    timestamp:NSProcessInfo.processInfo.systemUptime
                                 windowNumber:window.windowNumber
                                      context:nil
                                  eventNumber:0
                                   clickCount:1
                                     pressure:0];
    [NSApp postEvent:up atStart:NO];
}

@interface BloodIslandDragSource : NSObject <NSDraggingSource>
@end

@implementation BloodIslandDragSource
- (NSDragOperation)draggingSession:(NSDraggingSession *)session
    sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    // Copies only, so dragging off the shelf never moves or deletes the original.
    return context == NSDraggingContextOutsideApplication ? NSDragOperationCopy : NSDragOperationNone;
}

- (void)draggingSession:(NSDraggingSession *)session
           endedAtPoint:(NSPoint)point
              operation:(NSDragOperation)operation {
    push(@[ @"dragend", operation == NSDragOperationNone ? @"0" : @"1" ]);
    release_button(dragged_from);
}
@end

void blood_island_drag_file(const uint8_t *path, uint64_t len) {
    NSString *file = text_of(path, len);
    NSWindow *window = press.window;
    // With the button already up, a new drag session would drop at once, wherever the pointer is.
    if (!file.length || !window || !(NSEvent.pressedMouseButtons & 1)) {
        push(@[ @"dragend", @"0" ]);
        return;
    }
    static BloodIslandDragSource *source;
    if (!source) source = [BloodIslandDragSource new];
    NSDraggingItem *item = [[NSDraggingItem alloc] initWithPasteboardWriter:[NSURL fileURLWithPath:file]];
    NSPoint at = [window.contentView convertPoint:press.locationInWindow fromView:nil];
    [item setDraggingFrame:NSMakeRect(at.x - 24, at.y - 24, 48, 48)
                  contents:[NSWorkspace.sharedWorkspace iconForFile:file]];
    dragged_from = window;
    [window.contentView beginDraggingSessionWithItems:@[ item ] event:press source:source];
}

// ---- Files dragged onto the island ----

static BOOL taking;  // some drop zone is switched on
static BOOL over;    // a drag is over the island
static CGFloat over_dx;

static BOOL wanted(id<NSDraggingInfo> info) {
    if (!taking) return NO;
    // A tile dragged off the shelf and back again is not a new file.
    if ([info.draggingSource isKindOfClass:[BloodIslandDragSource class]]) return NO;
    return [info.draggingPasteboard canReadObjectForClasses:@[ NSURL.class, NSFilePromiseReceiver.class ]
                                                    options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }];
}

// Points right of the window's centre, which is the island's.
static CGFloat offset_of(id<NSDraggingInfo> info) {
    return round(info.draggingLocation.x - NSWidth(info.draggingDestinationWindow.frame) / 2);
}

static NSString *number(CGFloat value) { return [NSString stringWithFormat:@"%.0f", value]; }

static NSDragOperation dragging_updated(id self, SEL cmd, id<NSDraggingInfo> info) {
    if (!wanted(info)) return NSDragOperationNone;
    CGFloat dx = offset_of(info);
    if (!over || dx != over_dx) {
        over = YES;
        over_dx = dx;
        push(@[ @"over", number(dx) ]);
    }
    return NSDragOperationCopy;
}

static void dragging_left(id self, SEL cmd, id<NSDraggingInfo> info) {
    if (!over) return;
    over = NO;
    push(@[ @"leave" ]);
}

static BOOL prepare_drag(id self, SEL cmd, id<NSDraggingInfo> info) { return YES; }

// Photos, Mail and others hand over files that do not exist yet: they are written into a new
// folder under drops_dir and reported as "promised" once they are there.
static BOOL receive(NSArray<NSFilePromiseReceiver *> *promises, NSString *dx) {
    if (!promises.count || !drops_dir.length) return NO; // nothing to take, or nowhere to write it
    NSString *folder = [drops_dir stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    if (![NSFileManager.defaultManager createDirectoryAtPath:folder
                                 withIntermediateDirectories:YES
                                                  attributes:nil
                                                       error:nil]) return NO;
    NSMutableArray<NSURL *> *written = [NSMutableArray array];
    dispatch_group_t group = dispatch_group_create();
    for (NSFilePromiseReceiver *promise in promises) {
        dispatch_group_enter(group);
        __block BOOL first = YES;
        [promise receivePromisedFilesAtDestination:[NSURL fileURLWithPath:folder isDirectory:YES]
                                           options:@{}
                                    operationQueue:NSOperationQueue.mainQueue
                                            reader:^(NSURL *url, NSError *error) {
            if (first) {
                first = NO;
                if (url && !error) [written addObject:url];
                dispatch_group_leave(group);
            } else if (url && !error) {
                push_paths(@"promised", dx, @[ url ]); // a promise of several files
            }
        }];
    }
    dispatch_group_notify(group, dispatch_get_main_queue(), ^{
        if (written.count) push_paths(@"promised", dx, written);
    });
    return YES;
}

static BOOL perform_drag(id self, SEL cmd, id<NSDraggingInfo> info) {
    if (!wanted(info)) return NO;
    NSString *dx = number(offset_of(info));
    over = NO;
    NSPasteboard *board = info.draggingPasteboard;
    NSArray<NSURL *> *files = [board readObjectsForClasses:@[ NSURL.class ]
                                                   options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }];
    if (files.count) {
        push_paths(@"drop", dx, files);
        return YES;
    }
    NSArray<NSFilePromiseReceiver *> *promises =
        [board readObjectsForClasses:@[ NSFilePromiseReceiver.class ] options:nil];
    if (!receive(promises, dx)) {
        push(@[ @"leave" ]); // or the island would keep showing its drop zones
        return NO;
    }
    // The drag is over now; the files are reported once the source has written them.
    push(@[ @"drop", dx ]);
    return YES;
}

void blood_island_accept_drops(uint32_t on) {
    taking = on != 0;
    static char accepting;
    for (NSWindow *window in NSApp.windows) {
        // Blood UI's overlay is the panel at the status bar level (see pin_mac.m).
        if (![window isKindOfClass:[NSPanel class]] || window.level != NSStatusWindowLevel) continue;
        if (!window.delegate || objc_getAssociatedObject(window, &accepting)) continue;
        // ponytail: Blood UI has no file drop yet, so these are added to its window delegate at
        // run time; NSWindow passes dragging messages to it. Delete once Blood UI has its own.
        Class delegate = [window.delegate class];
        class_addMethod(delegate, @selector(draggingEntered:), (IMP)dragging_updated, "Q@:@");
        class_addMethod(delegate, @selector(draggingUpdated:), (IMP)dragging_updated, "Q@:@");
        class_addMethod(delegate, @selector(draggingExited:), (IMP)dragging_left, "v@:@");
        class_addMethod(delegate, @selector(draggingEnded:), (IMP)dragging_left, "v@:@");
        class_addMethod(delegate, @selector(prepareForDragOperation:), (IMP)prepare_drag, "B@:@");
        class_addMethod(delegate, @selector(performDragOperation:), (IMP)perform_drag, "B@:@");
        [window registerForDraggedTypes:[@[ NSPasteboardTypeFileURL ]
            arrayByAddingObjectsFromArray:NSFilePromiseReceiver.readableDraggedTypes]];
        objc_setAssociatedObject(window, &accepting, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
}

static BOOL search_key_on;

static BOOL island_can_become_key(id self, SEL _cmd) {
    (void)self;
    (void)_cmd;
    return search_key_on;
}

void blood_island_set_key_window(uint32_t on) {
    BOOL want = on != 0;
    if (want == search_key_on) return;
    search_key_on = want;
    static char patched;
    for (NSWindow *window in NSApp.windows) {
        if (![window isKindOfClass:[NSPanel class]] || window.level != NSStatusWindowLevel) continue;
        if (!objc_getAssociatedObject(window, &patched)) {
            Class cls = [window class];
            Method m = class_getInstanceMethod(cls, @selector(canBecomeKeyWindow));
            if (m) {
                method_setImplementation(m, (IMP)island_can_become_key);
            } else {
                class_addMethod(cls, @selector(canBecomeKeyWindow), (IMP)island_can_become_key, "B@:");
            }
            objc_setAssociatedObject(window, &patched, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
        if (want) {
            [NSApp activateIgnoringOtherApps:YES];
            [window makeKeyAndOrderFront:nil];
        } else if (window.isKeyWindow) {
            [window resignKeyWindow];
        }
    }
}

// ---- The menu bar item ----

@interface BloodIslandMenu : NSObject
@end

@implementation BloodIslandMenu
- (void)choose:(NSMenuItem *)item {
    push(@[ @"menu", item.representedObject ]);
}
@end

static void add_item(NSMenu *menu, NSString *title, NSString *word, NSString *key, BOOL enabled) {
    static BloodIslandMenu *target;
    if (!target) target = [BloodIslandMenu new];
    NSMenuItem *item = [menu addItemWithTitle:title action:@selector(choose:) keyEquivalent:key];
    item.target = target;
    item.representedObject = word;
    item.enabled = enabled;
}

// `flags` (State.menu_flags): 1 show the item, 2 shelf on, 4 AirDrop on, 8 files on the shelf,
// 16 an updater.
void blood_island_menu(uint32_t flags) {
    static NSStatusItem *item;
    static uint32_t shown = UINT32_MAX;
    if (flags == shown) return;
    shown = flags;
    if (!(flags & 1)) {
        if (item) [NSStatusBar.systemStatusBar removeStatusItem:item];
        item = nil;
        return;
    }
    if (!item) {
        item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
        item.button.image = [NSImage imageWithSystemSymbolName:@"capsule.fill"
                                      accessibilityDescription:@"Blood Island"];
    }
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"Blood Island"];
    menu.autoenablesItems = NO;
    add_item(menu, @"Agent Chat", @"agent", @"", YES);
    add_item(menu, @"Send Clipboard to Agent", @"send-agent", @"", YES);
    add_item(menu, @"Search", @"search", @" ", YES);
    menu.itemArray.lastObject.keyEquivalentModifierMask = NSEventModifierFlagOption;
    if (flags & 2) {
        add_item(menu, @"Show File Shelf", @"shelf", @"", YES);
        add_item(menu, @"Add Files…", @"add", @"", YES);
    }
    if (flags & 4) add_item(menu, @"AirDrop Files…", @"airdrop", @"", YES);
    if (flags & 2) add_item(menu, @"Clear Shelf", @"clear", @"", (flags & 8) != 0);
    if (flags & 6) [menu addItem:NSMenuItem.separatorItem];
    add_item(menu, @"Settings…", @"settings", @",", YES);
    if (flags & 16) add_item(menu, @"Check for Updates…", @"updates", @"", YES);
    add_item(menu, @"About Blood Island", @"about", @"", YES);
    [menu addItem:NSMenuItem.separatorItem];
    add_item(menu, @"Quit Blood Island", @"quit", @"q", YES);
    item.menu = menu;
}

// ---- AirDrop, file panels, opening, thumbnails, sound ----

void blood_island_airdrop(const uint8_t *paths, uint64_t len) {
    NSMutableArray<NSURL *> *files = [NSMutableArray array];
    for (NSString *path in [text_of(paths, len) componentsSeparatedByString:@"\0"]) {
        if (path.length) [files addObject:[NSURL fileURLWithPath:path]];
    }
    static NSSharingService *service; // held while its window is open
    service = [NSSharingService sharingServiceNamed:NSSharingServiceNameSendViaAirDrop];
    if (!files.count || ![service canPerformWithItems:files]) {
        NSBeep();
        return;
    }
    [NSApp activate];
    [service performWithItems:files];
}

void blood_island_choose_files(uint32_t zone) {
    static NSOpenPanel *open;
    static uint32_t open_zone;
    // A panel left open for the other zone would send the files to the wrong place.
    if (open.visible && open_zone != zone) {
        [open cancel:nil];
        open = nil;
    }
    if (!open.visible) {
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        panel.allowsMultipleSelection = YES;
        panel.canChooseDirectories = YES;
        panel.message = zone == 1 ? @"Choose files to send with AirDrop" : @"Choose files for the shelf";
        panel.prompt = zone == 1 ? @"Send" : @"Add";
        NSString *word = zone == 1 ? @"airdrop" : @"shelf";
        [panel beginWithCompletionHandler:^(NSModalResponse response) {
            if (response == NSModalResponseOK) push_paths(@"picked", word, panel.URLs);
        }];
        open = panel;
        open_zone = zone;
    }
    [NSApp activate];
    [open makeKeyAndOrderFront:nil];
}

void blood_island_open(const uint8_t *target, uint64_t len) {
    NSString *text = text_of(target, len);
    if ([text isEqualToString:@"login-items"]) {
        [SMAppService openSystemSettingsLoginItems];
        return;
    }
    if (!text.length) return;
    NSURL *url = ([text hasPrefix:@"https://"] || [text hasPrefix:@"http://"])
        ? [NSURL URLWithString:text]
        : [NSURL fileURLWithPath:text];
    if (url) [NSWorkspace.sharedWorkspace openURL:url];
}

static BOOL is_regular_file(NSURL *url) {
    NSNumber *regular = nil; // reading a pipe or a device would block the app
    [url getResourceValue:&regular forKey:NSURLIsRegularFileKey error:nil];
    return regular.boolValue;
}

static BOOL draw_rgba(CGImageRef image, uint8_t *out) {
    if (!image) return NO;
    memset(out, 0, SIDE * SIDE * 4);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef context = CGBitmapContextCreate(out, SIDE, SIDE, 8, SIDE * 4, space,
        kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    if (!context) return NO;
    CGFloat w = CGImageGetWidth(image), h = CGImageGetHeight(image);
    CGFloat scale = MIN(SIDE / MAX(w, 1), SIDE / MAX(h, 1));
    CGContextSetInterpolationQuality(context, kCGInterpolationHigh);
    CGContextDrawImage(context,
        CGRectMake((SIDE - w * scale) / 2, (SIDE - h * scale) / 2, w * scale, h * scale), image);
    CGContextRelease(context);
    // Core Graphics premultiplies; Blood UI takes straight alpha.
    for (uint8_t *p = out; p < out + SIDE * SIDE * 4; p += 4) {
        unsigned alpha = p[3];
        if (alpha == 0 || alpha == 255) continue;
        for (int c = 0; c < 3; c++) p[c] = (uint8_t)MIN(255u, p[c] * 255u / alpha);
    }
    return YES;
}

static BOOL draw_nsimage(NSImage *icon, uint8_t *out) {
    if (!icon) return NO;
    NSRect rect = NSMakeRect(0, 0, SIDE, SIDE);
    return draw_rgba([icon CGImageForProposedRect:&rect context:nil hints:nil], out);
}

// A picture's own thumbnail, or NULL for anything that is not a picture.
static CGImageRef picture_of(NSURL *url) CF_RETURNS_RETAINED {
    CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
    if (!source) return NULL;
    CGImageRef image = NULL;
    NSString *type = (__bridge NSString *)CGImageSourceGetType(source);
    if (type && [[UTType typeWithIdentifier:type] conformsToType:UTTypeImage]) {
        NSDictionary *options = @{
            (__bridge NSString *)kCGImageSourceCreateThumbnailFromImageAlways: @YES,
            (__bridge NSString *)kCGImageSourceCreateThumbnailWithTransform: @YES,
            (__bridge NSString *)kCGImageSourceThumbnailMaxPixelSize: @SIDE,
        };
        image = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)options);
    }
    CFRelease(source);
    return image;
}

// Finished thumbnails waiting to be read, each handed over once. An evicting cache here could drop
// one before it was read, which would ask QuickLook again, without end.
static NSMutableDictionary<NSString *, NSData *> *thumb_ready;
static NSCache<NSString *, NSNumber *> *thumb_failed;
static NSMutableSet<NSString *> *thumb_in_flight;

static void ensure_thumb_caches(void) {
    if (thumb_ready) return;
    thumb_ready = [NSMutableDictionary dictionary];
    thumb_failed = [NSCache new];
    thumb_failed.countLimit = THUMB_FAILED_LIMIT;
    thumb_in_flight = [NSMutableSet set];
}

// Asks QuickLook for a regular non-image file's thumbnail without blocking the main thread.
// When it arrives, it is cached and a `thumbnail\0<path>` event is pushed on the main queue.
// A file with no QuickLook thumbnail is remembered so it is not asked for in a loop.
static void request_quicklook(NSString *file, NSURL *url) {
    if (!file.length || [file containsString:@"\0"]) return;
    if ([thumb_in_flight containsObject:file] || [thumb_failed objectForKey:file]) return;
    [thumb_in_flight addObject:file];
    QLThumbnailGenerationRequest *request = [[QLThumbnailGenerationRequest alloc]
        initWithFileAtURL:url
                     size:CGSizeMake(SIDE, SIDE)
                    scale:1.0
      representationTypes:QLThumbnailGenerationRequestRepresentationTypeThumbnail];
    [QLThumbnailGenerator.sharedGenerator generateBestRepresentationForRequest:request
                                                             completionHandler:^(QLThumbnailRepresentation *thumbnail, NSError *error) {
        NSMutableData *data = nil;
        if (thumbnail && !error &&
            thumbnail.type == QLThumbnailRepresentationTypeThumbnail &&
            thumbnail.CGImage) {
            NSMutableData *buf = [NSMutableData dataWithLength:SIDE * SIDE * 4];
            if (draw_rgba(thumbnail.CGImage, buf.mutableBytes)) data = buf;
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            [thumb_in_flight removeObject:file];
            if (data) {
                thumb_ready[file] = data;
                push(@[ @"thumbnail", file ]);
            } else {
                [thumb_failed setObject:@YES forKey:file];
            }
        });
    }];
}

// A SIDE by SIDE straight-alpha RGBA picture of `path`: the image itself, a cached QuickLook
// thumbnail, or else the icon Finder shows (starting QuickLook in the background for regular
// non-image files). An empty path asks for the app's own icon.
uint64_t blood_island_thumbnail(const uint8_t *path, uint64_t len, uint8_t *out, uint64_t cap) {
    if (cap < SIDE * SIDE * 4) return 0;
    @autoreleasepool {
        NSString *file = text_of(path, len);
        if (file.length) {
            NSURL *url = [NSURL fileURLWithPath:file];
            if (is_regular_file(url)) {
                CGImageRef image = picture_of(url);
                if (image) {
                    BOOL ok = draw_rgba(image, out);
                    CGImageRelease(image);
                    return ok ? 1 : 0;
                }
                ensure_thumb_caches();
                NSData *cached = thumb_ready[file];
                if (cached.length == SIDE * SIDE * 4) {
                    memcpy(out, cached.bytes, SIDE * SIDE * 4);
                    [thumb_ready removeObjectForKey:file];
                    return 1;
                }
                request_quicklook(file, url);
            }
        }
        NSImage *icon = file.length ? [NSWorkspace.sharedWorkspace iconForFile:file]
                                    : NSApp.applicationIconImage;
        return draw_nsimage(icon, out) ? 1 : 0;
    }
}

uint64_t blood_island_airdrop_icon(uint8_t *out, uint64_t cap) {
    if (cap < SIDE * SIDE * 4) return 0;
    @autoreleasepool {
        NSImage *icon = [NSSharingService sharingServiceNamed:NSSharingServiceNameSendViaAirDrop].image;
        return draw_nsimage(icon, out) ? 1 : 0;
    }
}

void blood_island_chime(void) {
    [[NSSound soundNamed:@"Glass"] play];
}

// ---- Launch at login ----

static BOOL bundled(void) {
    return [NSBundle.mainBundle.bundlePath.pathExtension isEqualToString:@"app"];
}

int32_t blood_island_login_status(void) {
    if (!bundled()) return -1;
    switch (SMAppService.mainAppService.status) {
    case SMAppServiceStatusEnabled: return 1;
    case SMAppServiceStatusRequiresApproval: return 2;
    default: return 0;
    }
}

int32_t blood_island_set_login(uint32_t on) {
    if (!bundled()) return -1;
    NSError *error = nil;
    BOOL ok = on ? [SMAppService.mainAppService registerAndReturnError:&error]
                 : [SMAppService.mainAppService unregisterAndReturnError:&error];
    if (!ok) NSLog(@"blood-island: login item: %@", error.localizedDescription);
    return blood_island_login_status();
}

// ---- Updates, by Sparkle (MIT), loaded from the app bundle ----

// The parts of Sparkle's classes used here, so nothing links against it.
@interface NSObject (BloodIslandSparkle)
- (instancetype)initWithStartingUpdater:(BOOL)start updaterDelegate:(id)delegate userDriverDelegate:(id)driver;
- (void)checkForUpdates:(id)sender;
- (id)updater;
- (BOOL)automaticallyChecksForUpdates;
- (void)setAutomaticallyChecksForUpdates:(BOOL)checks;
@end

// SPUStandardUpdaterController, or nil without the framework or the key that signs updates.
static id sparkle(void) {
    static id controller;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSBundle *app = NSBundle.mainBundle;
        if (![[app objectForInfoDictionaryKey:@"SUPublicEDKey"] length]) return;
        NSString *path = [app.privateFrameworksPath stringByAppendingPathComponent:@"Sparkle.framework"];
        if (![[NSBundle bundleWithPath:path] load]) return;
        controller = [[NSClassFromString(@"SPUStandardUpdaterController") alloc]
            initWithStartingUpdater:YES updaterDelegate:nil userDriverDelegate:nil];
    });
    return controller;
}

int32_t blood_island_updater_status(void) {
    if (!sparkle()) return -1;
    return [[sparkle() updater] automaticallyChecksForUpdates] ? 1 : 0;
}

void blood_island_check_updates(void) {
    [NSApp activate];
    [sparkle() checkForUpdates:nil];
}

void blood_island_set_auto_updates(uint32_t on) {
    [[sparkle() updater] setAutomaticallyChecksForUpdates:on != 0];
}
