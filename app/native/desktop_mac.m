// The macOS side of SONA: file drag and drop, the menu bar item, AirDrop, file panels,
// thumbnails, login items and updates. desktop.blood declares the calls and core/native.blood
// reads the events. Everything runs on the main thread, where Blood's event loop runs.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#import <CommonCrypto/CommonDigest.h>
#import <ImageIO/ImageIO.h>
#import <QuickLookThumbnailing/QuickLookThumbnailing.h>
#import <ServiceManagement/ServiceManagement.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <objc/runtime.h>
#include <fcntl.h>
#include <malloc/malloc.h>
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
    } else if (key_id.id == 4) {
        push(@[ @"hotkey", @"clipboard" ]);
    }
    return noErr;
}

// The key code that types `key` in `source`'s keyboard layout, or UINT32_MAX. With `typed`,
// instead gives it what the key at `code` types.
static uint32_t look_up_key(TISInputSourceRef source, NSString *key, UInt16 code, NSString **typed) {
    CFDataRef data = source ? TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData) : NULL;
    if (!data) return UINT32_MAX;
    UInt16 first = typed ? code : 0, last = typed ? code : 127;
    for (UInt16 at = first; at <= last; at++) {
        UInt32 dead = 0;
        UniChar chars[4];
        UniCharCount count = 0;
        if (UCKeyTranslate((const UCKeyboardLayout *)CFDataGetBytePtr(data), at, kUCKeyActionDown, 0,
                           LMGetKbdType(), kUCKeyTranslateNoDeadKeysMask, &dead, 4, &count, chars) != noErr || !count) {
            continue;
        }
        NSString *made = [NSString stringWithCharacters:chars length:count].lowercaseString;
        if (typed) *typed = made;
        if (typed || [made isEqualToString:key]) return at;
    }
    return UINT32_MAX;
}

// The key code of a shortcut's key, or UINT32_MAX: a named key, or the one that types the
// character in the keyboard layout in use, else in the Latin one.
uint32_t sona_key_code(NSString *key) {
    static NSDictionary<NSString *, NSNumber *> *named;
    if (!named) {
        named = @{
            @"space": @(kVK_Space), @"enter": @(kVK_Return), @"left": @(kVK_LeftArrow),
            @"right": @(kVK_RightArrow), @"up": @(kVK_UpArrow), @"down": @(kVK_DownArrow),
            @"home": @(kVK_Home), @"end": @(kVK_End), @"pageup": @(kVK_PageUp), @"pagedown": @(kVK_PageDown),
            @"f1": @(kVK_F1), @"f2": @(kVK_F2), @"f3": @(kVK_F3), @"f4": @(kVK_F4), @"f5": @(kVK_F5),
            @"f6": @(kVK_F6), @"f7": @(kVK_F7), @"f8": @(kVK_F8), @"f9": @(kVK_F9), @"f10": @(kVK_F10),
            @"f11": @(kVK_F11), @"f12": @(kVK_F12),
        };
    }
    if (named[key]) return named[key].unsignedIntValue;
    if (!key.length) return UINT32_MAX;
    for (int latin = 0; latin < 2; latin++) {
        TISInputSourceRef source = latin ? TISCopyCurrentASCIICapableKeyboardLayoutInputSource()
                                         : TISCopyCurrentKeyboardLayoutInputSource();
        uint32_t found = look_up_key(source, key, 0, NULL);
        if (source) CFRelease(source);
        if (found != UINT32_MAX) return found;
    }
    return UINT32_MAX;
}

// What the key that types `key` in the layout `typed_in` types in the layout `latin`, or nil.
NSString *sona_latin_name(TISInputSourceRef typed_in, TISInputSourceRef latin, NSString *key) {
    uint32_t code = look_up_key(typed_in, key, 0, NULL);
    NSString *name = nil;
    if (code != UINT32_MAX) look_up_key(latin, nil, (UInt16)code, &name);
    return name;
}

// A recorded key's name in the Latin layout, so that it reads the same, and is found again,
// whichever layout is in use. Returns its length, or 0 to keep the name as it is.
uint64_t sona_latin_key(const uint8_t *key, uint64_t len, uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        TISInputSourceRef typed_in = TISCopyCurrentKeyboardLayoutInputSource();
        TISInputSourceRef latin = TISCopyCurrentASCIICapableKeyboardLayoutInputSource();
        NSData *utf8 = [sona_latin_name(typed_in, latin, text_of(key, len)) dataUsingEncoding:NSUTF8StringEncoding];
        if (typed_in) CFRelease(typed_in);
        if (latin) CFRelease(latin);
        if (!utf8.length || utf8.length > cap) return 0;
        memcpy(out, utf8.bytes, utf8.length);
        return utf8.length;
    }
}

static UInt32 carbon_mods(uint32_t mods) {
    return (mods & 1 ? cmdKey : 0) | (mods & 2 ? shiftKey : 0) |
           (mods & 4 ? optionKey : 0) | (mods & 8 ? controlKey : 0);
}

// Whether `keys`, as CopySymbolicHotKeys lists them, has one switched on for these.
BOOL sona_listed_hotkey(NSArray *keys, uint32_t code, UInt32 mods) {
    UInt32 held = cmdKey | shiftKey | optionKey | controlKey;
    for (NSDictionary *key in keys) {
        if ([key[(__bridge NSString *)kHISymbolicHotKeyEnabled] boolValue] &&
            [key[(__bridge NSString *)kHISymbolicHotKeyCode] unsignedIntValue] == code &&
            ([key[(__bridge NSString *)kHISymbolicHotKeyModifiers] unsignedIntValue] & held) == mods) return YES;
    }
    return NO;
}

// 1 when macOS has a shortcut of its own on these keys, and so takes them first. Other apps'
// shortcuts are not listed anywhere.
uint32_t sona_system_hotkey(uint32_t mods, const uint8_t *key, uint64_t len) {
    @autoreleasepool {
        uint32_t code = sona_key_code(text_of(key, len));
        CFArrayRef keys = NULL;
        if (code == UINT32_MAX || CopySymbolicHotKeys(&keys) != noErr) return 0;
        return sona_listed_hotkey(CFBridgingRelease(keys), code, carbon_mods(mods)) ? 1 : 0;
    }
}

// The global shortcut of `slot` (1 search, 2 agent, 3 send, 4 clipboard). `mods` has 1 for
// Command, 2 Shift, 4 Option, 8 Control. An empty key lets the shortcut go.
void sona_set_hotkey(uint32_t slot, uint32_t mods, const uint8_t *key, uint64_t len) {
    static EventHotKeyRef held[4];
    static NSString *asked[4];
    static BOOL installed;
    if (slot < 1 || slot > 4) return;
    uint32_t idx = slot - 1;
    @autoreleasepool {
        NSString *name = text_of(key, len);
        NSString *wanted = [NSString stringWithFormat:@"%u %@", mods, name];
        if ([asked[idx] isEqualToString:wanted]) return;
        asked[idx] = wanted;
        if (held[idx]) {
            UnregisterEventHotKey(held[idx]);
            held[idx] = NULL;
        }
        uint32_t code = sona_key_code(name);
        if (code == UINT32_MAX) return;
        if (!installed) {
            EventTypeSpec spec = { kEventClassKeyboard, kEventHotKeyPressed };
            InstallApplicationEventHandler(&search_hotkey_pressed, 1, &spec, NULL, NULL);
            installed = YES;
        }
        EventHotKeyID key_id = { 'BISR', slot };
        RegisterEventHotKey(code, carbon_mods(mods), key_id, GetApplicationEventTarget(), 0, &held[idx]);
    }
}

uint64_t sona_read_text_input(uint32_t mode, uint8_t *out, uint64_t cap) {
    if (!out || cap == 0) return 0;
    @autoreleasepool {
        NSPasteboard *board = NSPasteboard.generalPasteboard;
        if (mode == 1 && AXIsProcessTrusted()) {
            NSInteger before = board.changeCount;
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
                // Nothing was selected: what is on the clipboard already was not asked for.
                if (board.changeCount == before) return 0;
            } else {
                if (down) CFRelease(down);
                if (up) CFRelease(up);
            }
        }
        // Password managers mark what they copy; it is never sent to an agent.
        if ([board.types containsObject:@"org.nspasteboard.ConcealedType"]) return 0;
        NSString *text = [board stringForType:NSPasteboardTypeString];
        if (!text.length) return 0;
        NSData *utf8 = [text dataUsingEncoding:NSUTF8StringEncoding];
        if (!utf8.length) return 0;
        uint64_t len = utf8.length < cap ? (uint64_t)utf8.length : cap;
        memcpy(out, utf8.bytes, (size_t)len);
        return len;
    }
}

static BOOL paste_attach_on;

static BOOL is_http_url_text(NSString *text) {
    NSString *trimmed = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!trimmed.length) return YES;
    if ([trimmed rangeOfCharacterFromSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].location != NSNotFound) {
        return NO;
    }
    NSURL *url = [NSURL URLWithString:trimmed];
    NSString *scheme = url.scheme.lowercaseString;
    return url && url.host.length > 0 && ([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"]);
}

// The board's picture as PNG, or nil.
static NSData *png_of(NSPasteboard *board) {
    NSData *png = [board dataForType:NSPasteboardTypePNG];
    if (png.length) return png;
    NSData *tiff = [board dataForType:NSPasteboardTypeTIFF];
    NSBitmapImageRep *rep = tiff.length ? [NSBitmapImageRep imageRepWithData:tiff] : nil;
    return [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
}

// ponytail: a larger picture is left out; raise this if real screenshots ever reach it.
#define CLIP_IMAGE_MAX (20 * 1024 * 1024)

// Writes a copied picture into `folder`, named by its content so a copy of it again is the same
// file. Returns the path, or nil.
static NSString *keep_picture(NSData *png, NSString *folder) {
    if (!png.length || png.length > CLIP_IMAGE_MAX) return nil;
    uint8_t digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(png.bytes, (CC_LONG)png.length, digest);
    NSMutableString *name = [NSMutableString string];
    for (int i = 0; i < 16; i++) [name appendFormat:@"%02x", digest[i]];
    NSString *path = [folder stringByAppendingPathComponent:[name stringByAppendingString:@".png"]];
    NSFileManager *files = NSFileManager.defaultManager;
    if ([files fileExistsAtPath:path]) return path;
    if (![files createDirectoryAtPath:folder withIntermediateDirectories:YES attributes:nil error:nil]) return nil;
    return [png writeToFile:path options:NSDataWritingAtomic error:nil] ? path : nil;
}

// What was copied, for the clipboard tab, if the board changed since the last call: 't' and its
// text, or 'i' and the path of its picture, written into `folder`. Else 0. What its owner marked
// as a password or as passing is never read, and text too long for `cap` is left out whole.
uint64_t sona_clip_from(NSPasteboard *board, uint32_t on, NSString *folder, uint8_t *out, uint64_t cap) {
    static NSInteger seen = -1;
    static __weak NSPasteboard *seen_board;
    NSInteger count = board.changeCount;
    // The first look at a board only notes where it stands, so nothing copied before is taken.
    BOOL changed = seen_board == board && seen != count;
    seen = count;
    seen_board = board;
    if (!changed || !on || !out || !cap) return 0;
    @autoreleasepool {
        NSArray<NSString *> *hidden = @[ @"org.nspasteboard.ConcealedType", @"org.nspasteboard.TransientType",
                                         @"org.nspasteboard.AutoGeneratedType" ];
        if ([board availableTypeFromArray:hidden]) return 0;
        NSString *text = [board stringForType:NSPasteboardTypeString];
        // A picture with ordinary text beside it (cells, a file's name and icon) is taken as text.
        BOOL picture = folder.length &&
            [board availableTypeFromArray:@[ NSPasteboardTypePNG, NSPasteboardTypeTIFF ]] &&
            (!text || is_http_url_text(text));
        NSString *body = picture ? keep_picture(png_of(board), folder) : text;
        NSData *utf8 = [body dataUsingEncoding:NSUTF8StringEncoding];
        if (!utf8.length || utf8.length >= cap) return 0;
        out[0] = picture ? 'i' : 't';
        memcpy(out + 1, utf8.bytes, utf8.length);
        return utf8.length + 1;
    }
}

uint64_t sona_read_clipboard(uint32_t on, const uint8_t *folder, uint64_t folder_len, uint8_t *out, uint64_t cap) {
    return sona_clip_from(NSPasteboard.generalPasteboard, on, text_of(folder, folder_len), out, cap);
}

// Puts the picture in the file at `path` back on `board`.
void sona_put_image(NSPasteboard *board, NSString *path) {
    NSData *png = [NSData dataWithContentsOfFile:path];
    NSData *tiff = png.length ? [[NSImage alloc] initWithData:png].TIFFRepresentation : nil;
    if (!tiff) return;
    [board declareTypes:@[ NSPasteboardTypePNG, NSPasteboardTypeTIFF ] owner:nil];
    [board setData:png forType:NSPasteboardTypePNG];
    [board setData:tiff forType:NSPasteboardTypeTIFF];
}

void sona_copy_image(const uint8_t *path, uint64_t len) {
    @autoreleasepool {
        sona_put_image(NSPasteboard.generalPasteboard, text_of(path, len));
    }
}

// Pastes files or a standalone image from `board` as agent attachments. Returns YES when handled.
BOOL sona_paste_board(NSPasteboard *board) {
    if (!board) return NO;
    // Password managers mark what they copy; never read or attach it.
    NSArray<NSPasteboardType> *types = board.types;
    if ([types containsObject:@"org.nspasteboard.ConcealedType"]) return NO;

    NSArray<NSURL *> *files = [board readObjectsForClasses:@[ NSURL.class ]
                                                   options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }];
    NSMutableArray<NSURL *> *usable = [NSMutableArray arrayWithCapacity:files.count];
    for (NSURL *url in files) {
        NSString *path = url.filePathURL.path;
        if (path.length && ![path containsString:@"\0"]) [usable addObject:url];
    }
    if (usable.count) {
        push_paths(@"picked", @"agent", usable);
        return YES;
    }

    BOOL has_png = [types containsObject:NSPasteboardTypePNG];
    BOOL has_tiff = [types containsObject:NSPasteboardTypeTIFF];
    if (!has_png && !has_tiff) return NO;

    // Image plus ordinary text lets the text field paste normally; a URL alone still attaches the image.
    NSString *text = [board stringForType:NSPasteboardTypeString];
    if (text && !is_http_url_text(text)) return NO;

    if (!drops_dir.length) return NO;
    NSData *png = png_of(board);
    if (!png.length) return NO;

    // A folder of its own, like a promised file, so it is pruned once nothing points at it.
    NSString *folder = [drops_dir stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    if (![NSFileManager.defaultManager createDirectoryAtPath:folder
                                 withIntermediateDirectories:YES
                                                  attributes:nil
                                                       error:nil]) return NO;
    NSDateFormatter *clock = [[NSDateFormatter alloc] init];
    clock.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    clock.dateFormat = @"HH.mm.ss";
    NSString *name = [NSString stringWithFormat:@"Pasted %@.png", [clock stringFromDate:NSDate.date]];
    NSString *path = [folder stringByAppendingPathComponent:name];
    if (![png writeToFile:path options:NSDataWritingAtomic error:nil]) return NO;
    push_paths(@"picked", @"agent", @[ [NSURL fileURLWithPath:path] ]);
    return YES;
}

// Blood UI never hands a key down to -sendEvent:, so a local event monitor cannot see it. It does
// offer Cmd chords to the main menu first, menu by menu, and stops at Edit on Cmd+V. So a hidden
// menu in front of Edit claims plain Cmd+V while the island has a file or a picture to attach;
// otherwise the text field pastes.
@interface SonaPasteClaim : NSObject <NSMenuDelegate>
@end

@implementation SonaPasteClaim
- (BOOL)menuHasKeyEquivalent:(NSMenu *)menu forEvent:(NSEvent *)event target:(id *)target action:(SEL *)action {
    NSWindow *window = event.window;
    NSEventModifierFlags mods = event.modifierFlags &
        (NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagOption | NSEventModifierFlagControl);
    // The Cmd layer, as Blood UI reads it: Latin on layouts that type another script.
    if (!paste_attach_on || mods != NSEventModifierFlagCommand ||
        ![window isKindOfClass:[NSPanel class]] || window.level != NSStatusWindowLevel ||
        ![[event charactersByApplyingModifiers:NSEventModifierFlagCommand].lowercaseString
            isEqualToString:@"v"]) return NO;
    // A held key attaches once, and one that pastes text goes on repeating.
    static BOOL claimed;
    if (!event.isARepeat) claimed = sona_paste_board(NSPasteboard.generalPasteboard);
    if (!claimed) return NO;
    *target = self;
    *action = @selector(claimed:);
    return YES;
}
- (void)claimed:(id)sender {}
@end

void sona_set_paste_attach(uint32_t on) {
    paste_attach_on = on != 0;
    static SonaPasteClaim *claim;
    static NSMenuItem *item;
    NSMenu *bar = NSApp.mainMenu;
    if (!paste_attach_on || !bar || item.menu == bar) return;
    if (!item) {
        claim = [SonaPasteClaim new];
        item = [[NSMenuItem alloc] init];
        item.hidden = YES;
        item.submenu = [[NSMenu alloc] initWithTitle:@""];
        item.submenu.delegate = claim; // a menu does not retain its delegate
    }
    [item.menu removeItem:item];
    [bar insertItem:item atIndex:MIN(1, bar.numberOfItems)]; // after the app menu, before Edit
}

int32_t sona_start(const uint8_t *drops, uint64_t len) {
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
    return wake[0];
}

uint64_t sona_next_event(uint8_t *out, uint64_t cap) {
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

@interface SonaDragSource : NSObject <NSDraggingSource>
@end

@implementation SonaDragSource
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

void sona_drag_file(const uint8_t *path, uint64_t len) {
    NSString *file = text_of(path, len);
    NSWindow *window = press.window;
    // With the button already up, a new drag session would drop at once, wherever the pointer is.
    if (!file.length || !window || !(NSEvent.pressedMouseButtons & 1)) {
        push(@[ @"dragend", @"0" ]);
        return;
    }
    static SonaDragSource *source;
    if (!source) source = [SonaDragSource new];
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
    if ([info.draggingSource isKindOfClass:[SonaDragSource class]]) return NO;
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

void sona_accept_drops(uint32_t on) {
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

void sona_set_key_window(uint32_t on) {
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

@interface SonaMenu : NSObject
@end

@implementation SonaMenu
- (void)choose:(NSMenuItem *)item {
    push(@[ @"menu", item.representedObject ]);
}
@end

static void add_item(NSMenu *menu, NSString *title, NSString *word, NSString *key, BOOL enabled) {
    static SonaMenu *target;
    if (!target) target = [SonaMenu new];
    NSMenuItem *item = [menu addItemWithTitle:title action:@selector(choose:) keyEquivalent:key];
    item.target = target;
    item.representedObject = word;
    item.enabled = enabled;
}

// The logo (packaging/icon/sona.svg) without its tile. It is here so a run without the bundle has it.
static const char mark_svg[] =
    "<svg xmlns='http://www.w3.org/2000/svg' width='220' height='110'><path d='M51.4 109.5C35.0 108.8 20."
    "3 100.9 10.4 87.6C8.8 85.4 7.4 83.1 6.1 80.6C4.6 77.6 4.6 77.6 6.4 79.3C8.4 81.2 9.7 82.2 12.1 83.8C"
    "22.4 90.7 34.8 92.7 46.5 89.5C51.2 88.2 56.9 85.4 61.5 81.9C66.1 78.5 67.2 77.5 76.9 67.7C81.6 63.1 "
    "85.4 59.4 85.5 59.4C85.7 59.4 105.8 79.5 105.7 79.7C105.7 80.0 94.7 91.0 91.7 93.9C87.0 98.4 83.0 10"
    "1.3 78.1 103.8C69.6 108.1 60.9 109.9 51.4 109.5ZM159.2 109.4C149.7 108.3 140.3 104.3 132.6 97.8C130."
    "1 95.7 127.4 93.1 96.8 62.5C81.8 47.6 69.2 35.1 68.7 34.6C67.1 33.2 65.6 32.3 63.5 31.3C59.8 29.5 57"
    ".1 28.9 52.6 29.0C47.6 29.2 44.0 30.3 40.0 33.0C33.5 37.2 29.1 44.7 28.6 52.5C28.5 53.3 28.4 53.9 28"
    ".4 53.9C28.1 53.9 26.5 49.7 25.8 47.3C24.6 43.5 24.2 39.9 24.3 35.3C24.5 29.7 25.3 26.1 27.5 21.0C32"
    ".1 10.3 42.6 1.7 52.9 0.2C55.0 -0.1 60.0 0.0 62.5 0.4C70.6 1.6 78.1 4.8 84.8 9.9C87.5 12.0 90.3 14.7"
    " 108.1 32.5C137.5 61.9 150.2 74.6 151.7 75.8C158.9 81.5 168.3 82.4 176.8 78.3C181.2 76.2 184.7 73.1 "
    "187.5 68.9C189.7 65.5 191.1 61.3 191.6 57.0L191.7 56.0L192.0 56.6C193.2 59.0 194.8 64.3 195.3 67.9C1"
    "95.7 70.5 195.7 76.3 195.3 78.8C194.0 87.3 190.5 94.2 184.6 100.0C183.7 100.9 182.6 102.0 182.1 102."
    "4C179.1 104.8 175.0 107.1 171.9 108.2C168.8 109.2 167.5 109.4 163.8 109.5C162.0 109.5 159.9 109.4 15"
    "9.2 109.4ZM188.9 103.5C194.6 97.9 198.1 91.6 200.0 83.8C202.6 73.3 201.2 62.2 196.1 52.0C192.4 44.7 "
    "186.3 37.3 180.9 33.8C176.7 31.0 171.9 29.4 167.3 29.3C166.6 29.3 165.9 29.2 165.9 29.1C165.7 28.9 1"
    "70.2 27.0 172.6 26.2C177.0 24.7 180.7 24.2 185.7 24.3C192.8 24.5 198.9 26.4 204.8 30.2C208.9 32.8 21"
    "3.5 37.3 215.9 41.1C217.7 43.9 219.1 47.4 219.6 50.5C220.0 52.5 220.0 58.7 219.7 61.3C218.9 68.1 217"
    ".2 73.8 214.1 79.9C209.3 89.5 201.7 97.5 192.5 102.8C190.8 103.8 187.4 105.5 187.1 105.5C187.1 105.5"
    " 187.9 104.6 188.9 103.5ZM33.4 85.4C26.8 85.0 19.9 82.7 14.9 79.2C6.9 73.6 2.1 67.0 0.5 59.4C-0.2 56"
    ".5 -0.1 50.1 0.6 45.8C1.3 40.9 3.0 35.5 5.1 31.1C10.0 20.8 17.5 12.7 27.5 6.8C29.0 5.9 31.9 4.5 32.6"
    " 4.3C32.9 4.2 32.5 4.7 31.2 6.0C30.3 7.0 29.2 8.1 28.8 8.5C23.6 14.7 20.3 22.1 19.0 30.7C18.7 33.0 1"
    "8.6 39.2 18.9 41.7C20.0 50.2 23.4 58.3 29.1 65.9C31.9 69.6 35.7 73.6 38.0 75.3C41.8 78.1 46.5 80.1 5"
    "1.0 80.5C54.0 80.9 53.9 80.8 52.1 81.7C46.0 84.6 39.9 85.8 33.4 85.4ZM124.1 40.5L114.0 30.4L114.5 29"
    ".8C115.7 28.5 127.4 16.7 129.6 14.7C136.8 7.9 144.3 3.7 153.2 1.5C161.2 -0.5 170.5 -0.5 178.5 1.4C19"
    "2.1 4.7 204.3 13.5 211.7 25.3C212.6 26.7 215.2 31.7 215.1 31.7C215.1 31.7 214.6 31.2 213.9 30.6C208."
    "0 24.9 199.8 20.7 191.7 19.3C184.7 18.1 176.8 18.7 170.4 21.1C166.9 22.4 162.2 24.9 159.0 27.2C154.9"
    " 30.2 152.8 32.1 143.5 41.4C138.4 46.5 134.2 50.6 134.2 50.6C134.2 50.6 129.7 46.1 124.1 40.5Z'/></s"
    "vg>";

static NSImage *mark(void) {
    NSImage *image = [[NSImage alloc] initWithData:[NSData dataWithBytes:mark_svg length:sizeof mark_svg - 1]];
    image.size = NSMakeSize(22, 22.0 * 110 / 220);
    image.template = YES; // black on a light menu bar, white on a dark one
    image.accessibilityDescription = @"SONA";
    return image;
}

// `flags` (State.menu_flags): 1 show the item, 2 shelf on, 4 AirDrop on, 8 files on the shelf,
// 16 an updater.
void sona_menu(uint32_t flags) {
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
        item = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
        item.button.image = mark();
    }
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"SONA"];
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
    add_item(menu, @"About SONA", @"about", @"", YES);
    [menu addItem:NSMenuItem.separatorItem];
    add_item(menu, @"Quit SONA", @"quit", @"q", YES);
    item.menu = menu;
}

// ---- AirDrop, file panels, opening, thumbnails, sound ----

void sona_airdrop(const uint8_t *paths, uint64_t len) {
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

void sona_choose_files(uint32_t zone) {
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
        panel.message = zone == 2 ? @"Choose files to attach to the chat"
                      : zone == 1 ? @"Choose files to send with AirDrop"
                                  : @"Choose files for the shelf";
        panel.prompt = zone == 2 ? @"Attach" : zone == 1 ? @"Send" : @"Add";
        NSString *word = zone == 2 ? @"agent" : zone == 1 ? @"airdrop" : @"shelf";
        [panel beginWithCompletionHandler:^(NSModalResponse response) {
            if (response == NSModalResponseOK) push_paths(@"picked", word, panel.URLs);
        }];
        open = panel;
        open_zone = zone;
    }
    [NSApp activate];
    [open makeKeyAndOrderFront:nil];
}

void sona_open(const uint8_t *target, uint64_t len) {
    NSString *text = text_of(target, len);
    if ([text isEqualToString:@"login-items"]) {
        [SMAppService openSystemSettingsLoginItems];
        return;
    }
    if (!text.length) return;
    // Shows a file in Finder without opening it, so it never runs.
    if ([text hasPrefix:@"reveal:"]) {
        NSURL *file = [NSURL fileURLWithPath:[text substringFromIndex:7]];
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[ file ]];
        return;
    }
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
uint64_t sona_thumbnail(const uint8_t *path, uint64_t len, uint8_t *out, uint64_t cap) {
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

uint64_t sona_airdrop_icon(uint8_t *out, uint64_t cap) {
    if (cap < SIDE * SIDE * 4) return 0;
    @autoreleasepool {
        NSImage *icon = [NSSharingService sharingServiceNamed:NSSharingServiceNameSendViaAirDrop].image;
        return draw_nsimage(icon, out) ? 1 : 0;
    }
}

void sona_chime(void) {
    [[NSSound soundNamed:@"Glass"] play];
}

void sona_trim_memory(void) {
    malloc_zone_pressure_relief(NULL, 0); // every zone, as much as there is
}

// ---- Launch at login ----

static BOOL bundled(void) {
    return [NSBundle.mainBundle.bundlePath.pathExtension isEqualToString:@"app"];
}

int32_t sona_login_status(void) {
    if (!bundled()) return -1;
    switch (SMAppService.mainAppService.status) {
    case SMAppServiceStatusEnabled: return 1;
    case SMAppServiceStatusRequiresApproval: return 2;
    default: return 0;
    }
}

int32_t sona_set_login(uint32_t on) {
    if (!bundled()) return -1;
    NSError *error = nil;
    BOOL ok = on ? [SMAppService.mainAppService registerAndReturnError:&error]
                 : [SMAppService.mainAppService unregisterAndReturnError:&error];
    if (!ok) NSLog(@"sona: login item: %@", error.localizedDescription);
    return sona_login_status();
}

// ---- Updates, by Sparkle (MIT), loaded from the app bundle ----

// The parts of Sparkle's classes used here, so nothing links against it.
@interface NSObject (SonaSparkle)
- (instancetype)initWithStartingUpdater:(BOOL)start updaterDelegate:(id)delegate userDriverDelegate:(id)driver;
- (void)checkForUpdates:(id)sender;
- (id)updater;
- (BOOL)automaticallyChecksForUpdates;
- (void)setAutomaticallyChecksForUpdates:(BOOL)checks;
@end

// Where Sparkle is, or nil without the framework or the key that signs updates.
static NSString *sparkle_path(void) {
    NSBundle *app = NSBundle.mainBundle;
    if (![[app objectForInfoDictionaryKey:@"SUPublicEDKey"] length]) return nil;
    NSString *path = [app.privateFrameworksPath stringByAppendingPathComponent:@"Sparkle.framework"];
    return [NSFileManager.defaultManager fileExistsAtPath:path] ? path : nil;
}

static id sparkle_controller;

// SPUStandardUpdaterController, loaded on first use, or nil without an updater.
static id sparkle(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSString *path = sparkle_path();
        if (!path || ![[NSBundle bundleWithPath:path] load]) return;
        sparkle_controller = [[NSClassFromString(@"SPUStandardUpdaterController") alloc]
            initWithStartingUpdater:YES updaterDelegate:nil userDriverDelegate:nil];
    });
    return sparkle_controller;
}

int32_t sona_updater_status(void) {
    // With automatic checks switched off, Sparkle stays unloaded until a check is asked for.
    NSNumber *choice = [NSUserDefaults.standardUserDefaults objectForKey:@"SUEnableAutomaticChecks"];
    if (!sparkle_controller && choice && !choice.boolValue && sparkle_path()) return 0;
    if (!sparkle()) return -1;
    return [[sparkle() updater] automaticallyChecksForUpdates] ? 1 : 0;
}

void sona_check_updates(void) {
    [NSApp activate];
    [sparkle() checkForUpdates:nil];
}

void sona_set_auto_updates(uint32_t on) {
    [[sparkle() updater] setAutomaticallyChecksForUpdates:on != 0];
}
