// Checks desktop_mac.m without showing a window, opening a menu or moving the pointer: drags
// are played by a stand-in NSDraggingInfo. Run it with packaging/macos/selftest.sh.
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#import <objc/runtime.h>
#include <poll.h>
#include <sys/stat.h>

int32_t sona_start(const uint8_t *drops, uint64_t len);
void sona_accept_drops(uint32_t on);
void sona_set_paste_attach(uint32_t on);
BOOL sona_paste_board(NSPasteboard *board);
uint64_t sona_clip_from(NSPasteboard *board, uint32_t on, NSString *folder, uint8_t *out, uint64_t cap);
void sona_put_image(NSPasteboard *board, NSString *path);
uint32_t sona_key_code(NSString *key);
BOOL sona_listed_hotkey(NSArray *keys, uint32_t code, UInt32 mods);
NSString *sona_latin_name(TISInputSourceRef typed_in, TISInputSourceRef latin, NSString *key);
uint64_t sona_next_event(uint8_t *out, uint64_t cap);
void sona_drag_file(const uint8_t *path, uint64_t len);
uint64_t sona_thumbnail(const uint8_t *path, uint64_t len, uint8_t *out, uint64_t cap);
uint64_t sona_airdrop_icon(uint8_t *out, uint64_t cap);
int32_t sona_login_status(void);
int32_t sona_updater_status(void);

// Stands in for Blood UI's window delegate.
@interface WindowDelegate : NSObject <NSWindowDelegate>
@end
@implementation WindowDelegate
@end

@interface FakeDrag : NSObject
@property (nonatomic, strong) NSPasteboard *draggingPasteboard;
@property (nonatomic, assign) NSPoint draggingLocation;
@property (nonatomic, strong) id draggingSource;
@property (nonatomic, weak) NSWindow *draggingDestinationWindow;
@property (nonatomic, assign) NSDragOperation draggingSourceOperationMask;
@property (nonatomic, assign) NSInteger draggingSequenceNumber;
@end
@implementation FakeDrag
@end

static int failures;
static int pipe_end;
static NSPasteboard *stand_in;

static NSPasteboard *stand_in_board(id self, SEL _cmd) {
    return stand_in;
}

static void expect(BOOL ok, NSString *what) {
    if (ok) return;
    failures++;
    fprintf(stderr, "FAIL: %s\n", what.UTF8String);
}

static BOOL readable(void) {
    struct pollfd p = { .fd = pipe_end, .events = POLLIN };
    return poll(&p, 1, 0) == 1;
}

// The next event with its NULs shown as '|', or nil.
static NSString *next(void) {
    uint8_t buffer[4096];
    uint64_t len = sona_next_event(buffer, sizeof buffer);
    if (!len) return nil;
    NSString *event = [[NSString alloc] initWithBytes:buffer length:len encoding:NSUTF8StringEncoding];
    return [event stringByReplacingOccurrencesOfString:@"\0" withString:@"|"];
}

static void expect_event(NSString *want) {
    NSString *got = next();
    expect(got == want || [got isEqualToString:want],
           [NSString stringWithFormat:@"event %@, expected %@", got, want]);
}

static uint64_t thumbnail(NSString *path, uint8_t *out, uint64_t cap) {
    const char *utf8 = path.UTF8String;
    return sona_thumbnail((const uint8_t *)utf8, strlen(utf8), out, cap);
}

@interface Promiser : NSObject <NSFilePromiseProviderDelegate>
@end
@implementation Promiser
- (NSString *)filePromiseProvider:(NSFilePromiseProvider *)provider fileNameForType:(NSString *)type {
    return @"promised.txt";
}
- (void)filePromiseProvider:(NSFilePromiseProvider *)provider writePromiseToURL:(NSURL *)url
          completionHandler:(void (^)(NSError *))done {
    done(nil);
}
@end

int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
        NSString *work = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        [NSFileManager.defaultManager createDirectoryAtPath:work withIntermediateDirectories:YES
                                                 attributes:nil error:nil];
        NSString *drops = [work stringByAppendingPathComponent:@"drops"];
        pipe_end = sona_start((const uint8_t *)drops.UTF8String, strlen(drops.UTF8String));
        expect(pipe_end >= 0 && !readable(), @"start gives an empty pipe");

        // The window is never ordered front.
        NSPanel *panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 400, 200)
            styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
            backing:NSBackingStoreBuffered defer:NO];
        panel.level = NSStatusWindowLevel;
        WindowDelegate *delegate = [WindowDelegate new];
        panel.delegate = delegate;
        sona_accept_drops(1);
        sona_accept_drops(1); // again is harmless

        NSString *file = [work stringByAppendingPathComponent:@"note.txt"];
        [@"hello" writeToFile:file atomically:YES encoding:NSUTF8StringEncoding error:nil];
        NSPasteboard *board = [NSPasteboard pasteboardWithUniqueName];
        [board writeObjects:@[ [NSURL fileURLWithPath:file] ]];
        FakeDrag *drag = [FakeDrag new];
        drag.draggingPasteboard = board;
        drag.draggingLocation = NSMakePoint(330, 100); // 130 points right of the centre
        drag.draggingDestinationWindow = panel;
        drag.draggingSourceOperationMask = NSDragOperationCopy;
        id<NSDraggingInfo> info = (id<NSDraggingInfo>)drag;
        id<NSDraggingDestination> window = (id<NSDraggingDestination>)panel;

        // NSWindow hands the dragging messages to its delegate.
        expect([window draggingEntered:info] == NSDragOperationCopy, @"a file may be dropped");
        expect(readable(), @"an event wakes the pipe");
        expect_event(@"over|130");
        expect(next() == nil && !readable(), @"the pipe empties");
        [window draggingUpdated:info];
        expect(next() == nil, @"no event while the pointer keeps still");
        [window draggingExited:info];
        expect_event(@"leave");
        [window draggingEntered:info];
        next();
        expect([window performDragOperation:info], @"the drop is taken");
        expect_event([NSString stringWithFormat:@"drop|130|%@", file]);
        [window draggingEnded:info];
        expect(next() == nil, @"no leave after a drop");

        sona_accept_drops(0);
        expect([window draggingEntered:info] == NSDragOperationNone, @"refused with no drop zone on");
        expect(next() == nil, @"a refused drag makes no event");
        sona_accept_drops(1);

        // A promised drop with nowhere to be written is refused, and the island is told to let go.
        [@"in the way" writeToFile:drops atomically:YES encoding:NSUTF8StringEncoding error:nil];
        NSPasteboard *promised = [NSPasteboard pasteboardWithUniqueName];
        Promiser *promiser = [Promiser new];
        [promised writeObjects:@[ [[NSFilePromiseProvider alloc] initWithFileType:@"public.plain-text"
                                                                         delegate:promiser] ]];
        drag.draggingPasteboard = promised;
        [window draggingEntered:info];
        expect_event(@"over|130");
        expect(![window performDragOperation:info], @"a promise with no folder is refused");
        expect_event(@"leave");
        drag.draggingPasteboard = board;

        drag.draggingSource = [NSClassFromString(@"SonaDragSource") new];
        expect([window draggingEntered:info] == NSDragOperationNone, @"its own tile is refused");
        expect(next() == nil, @"its own tile makes no event");

        // Menu entries become events.
        NSMenuItem *entry = [NSMenuItem new];
        entry.representedObject = @"settings";
        id menu = [NSClassFromString(@"SonaMenu") new];
        [menu performSelector:@selector(choose:) withObject:entry];
        expect_event(@"menu|settings");

        // A picture keeps its shape; anything else gets an icon.
        NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:20
            pixelsHigh:10 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
            colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
        [NSColor.redColor setFill];
        NSRectFill(NSMakeRect(0, 0, 20, 10));
        NSString *picture = [work stringByAppendingPathComponent:@"red.png"];
        [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:picture atomically:YES];
        static uint8_t pixels[96 * 96 * 4];
        expect(thumbnail(picture, pixels, sizeof pixels) == 1, @"a picture has a thumbnail");
        uint8_t *middle = pixels + (48 * 96 + 48) * 4;
        expect(middle[0] > 200 && middle[1] < 80 && middle[3] == 255, @"the middle is red");
        expect(pixels[48 * 4 + 3] == 0, @"above a wide picture is clear");
        expect(thumbnail(file, pixels, sizeof pixels) == 1 && pixels[(48 * 96 + 48) * 4 + 3] > 0,
               @"a text file gets an icon");
        expect(thumbnail(@"", pixels, sizeof pixels) == 1, @"the app has an icon");
        expect(thumbnail(file, pixels, 16) == 0, @"a short buffer is refused");

        // The real AirDrop icon is available and full-colour.
        expect(sona_airdrop_icon(pixels, sizeof pixels) == 1, @"AirDrop has an icon");
        expect(pixels[(48 * 96 + 48) * 4 + 3] > 0, @"the AirDrop icon is drawn");
        expect(sona_airdrop_icon(pixels, 16) == 0, @"a short buffer is refused for AirDrop icon");

        // A non-regular file (FIFO) returns an icon without blocking or requesting QuickLook.
        NSString *fifo = [work stringByAppendingPathComponent:@"pipe"];
        expect(mkfifo(fifo.UTF8String, 0600) == 0, @"FIFO created");
        expect(thumbnail(fifo, pixels, sizeof pixels) == 1, @"a FIFO returns an icon without blocking");
        expect(next() == nil, @"a FIFO queues no thumbnail event");

        // Pump the run loop briefly so QuickLook finishes for `file` without looping.
        NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:3.0];
        NSString *gotThumb = nil;
        while (!gotThumb && [deadline timeIntervalSinceNow] > 0) {
            [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
            NSString *ev = next();
            if ([ev hasPrefix:@"thumbnail|"]) gotThumb = ev;
        }
        if (gotThumb) {
            NSString *want = [NSString stringWithFormat:@"thumbnail|%@", file];
            expect([gotThumb isEqualToString:want],
                   [NSString stringWithFormat:@"event %@, expected %@", gotThumb, want]);
            expect(thumbnail(file, pixels, sizeof pixels) == 1, @"cached thumbnail is returned");
            [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
            expect(next() == nil, @"cached thumbnail does not re-queue");
        } else {
            // No QuickLook thumbnail for this file must push nothing (no loop).
            expect(thumbnail(file, pixels, sizeof pixels) == 1, @"failed thumbnail falls back to icon");
            [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
            expect(next() == nil, @"failed thumbnail does not loop");
        }

        // Paste-to-attach cases, always using isolated pasteboards.
        [NSFileManager.defaultManager removeItemAtPath:drops error:nil];
        NSData *png_data = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        NSData *tiff_data = [rep representationUsingType:NSBitmapImageFileTypeTIFF properties:@{}];
        const uint8_t png_magic[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
        NSString *picked_prefix = [NSString stringWithFormat:@"picked|agent|%@/", drops];

        // 1. File URLs.
        NSPasteboard *pb_files = [NSPasteboard pasteboardWithUniqueName];
        [pb_files writeObjects:@[ [NSURL fileURLWithPath:file] ]];
        expect(sona_paste_board(pb_files), @"paste file URLs handled");
        expect_event([NSString stringWithFormat:@"picked|agent|%@", file]);
        [pb_files releaseGlobally];

        // 2. PNG only.
        NSPasteboard *pb_png = [NSPasteboard pasteboardWithUniqueName];
        [pb_png declareTypes:@[ NSPasteboardTypePNG ] owner:nil];
        [pb_png setData:png_data forType:NSPasteboardTypePNG];
        expect(sona_paste_board(pb_png), @"paste PNG handled");
        NSString *ev_png = next();
        expect([ev_png hasPrefix:picked_prefix] && [ev_png hasSuffix:@".png"],
               [NSString stringWithFormat:@"PNG event %@", ev_png]);
        NSString *png_out = [ev_png substringFromIndex:@"picked|agent|".length];
        NSData *written_png = [NSData dataWithContentsOfFile:png_out];
        expect(written_png.length >= 8 && memcmp(written_png.bytes, png_magic, 8) == 0,
               @"PNG paste writes valid PNG file");
        [pb_png releaseGlobally];

        // 3. TIFF only.
        NSPasteboard *pb_tiff = [NSPasteboard pasteboardWithUniqueName];
        [pb_tiff declareTypes:@[ NSPasteboardTypeTIFF ] owner:nil];
        [pb_tiff setData:tiff_data forType:NSPasteboardTypeTIFF];
        expect(sona_paste_board(pb_tiff), @"paste TIFF handled");
        NSString *ev_tiff = next();
        expect([ev_tiff hasPrefix:picked_prefix] && [ev_tiff hasSuffix:@".png"],
               [NSString stringWithFormat:@"TIFF event %@", ev_tiff]);
        NSString *tiff_out = [ev_tiff substringFromIndex:@"picked|agent|".length];
        NSData *written_tiff = [NSData dataWithContentsOfFile:tiff_out];
        expect(written_tiff.length >= 8 && memcmp(written_tiff.bytes, png_magic, 8) == 0,
               @"TIFF paste writes valid PNG file");
        expect(![tiff_out isEqualToString:png_out], @"pasted images get unique names");
        [pb_tiff releaseGlobally];

        // 4. Text only (not handled).
        NSPasteboard *pb_text = [NSPasteboard pasteboardWithUniqueName];
        [pb_text declareTypes:@[ NSPasteboardTypeString ] owner:nil];
        [pb_text setString:@"hello world" forType:NSPasteboardTypeString];
        expect(!sona_paste_board(pb_text), @"paste text only not handled");
        expect(next() == nil, @"text only emits no event");
        [pb_text releaseGlobally];

        // 5. Image plus ordinary text (not handled).
        NSPasteboard *pb_img_text = [NSPasteboard pasteboardWithUniqueName];
        [pb_img_text declareTypes:@[ NSPasteboardTypePNG, NSPasteboardTypeString ] owner:nil];
        [pb_img_text setData:png_data forType:NSPasteboardTypePNG];
        [pb_img_text setString:@"caption text" forType:NSPasteboardTypeString];
        expect(!sona_paste_board(pb_img_text), @"paste image plus ordinary text not handled");
        expect(next() == nil, @"image plus ordinary text emits no event");
        [pb_img_text releaseGlobally];

        // 6. Image plus http(s) URL text (handled).
        NSPasteboard *pb_img_url = [NSPasteboard pasteboardWithUniqueName];
        [pb_img_url declareTypes:@[ NSPasteboardTypePNG, NSPasteboardTypeString ] owner:nil];
        [pb_img_url setData:png_data forType:NSPasteboardTypePNG];
        [pb_img_url setString:@"https://example.com/photo.png" forType:NSPasteboardTypeString];
        expect(sona_paste_board(pb_img_url), @"paste image plus URL text handled");
        NSString *ev_img_url = next();
        expect([ev_img_url hasPrefix:picked_prefix] && [ev_img_url hasSuffix:@".png"],
               [NSString stringWithFormat:@"image+URL event %@", ev_img_url]);
        [pb_img_url releaseGlobally];

        // 7. Concealed clipboard (not handled, even with file and image data).
        NSPasteboard *pb_concealed = [NSPasteboard pasteboardWithUniqueName];
        [pb_concealed declareTypes:@[ @"org.nspasteboard.ConcealedType", NSPasteboardTypePNG, NSPasteboardTypeFileURL ] owner:nil];
        [pb_concealed setData:png_data forType:NSPasteboardTypePNG];
        [pb_concealed setString:[NSURL fileURLWithPath:file].absoluteString forType:NSPasteboardTypeFileURL];
        expect(!sona_paste_board(pb_concealed), @"concealed clipboard not handled");
        expect(next() == nil, @"concealed clipboard emits no event");
        [pb_concealed releaseGlobally];

        // 8. Files plus text (files win).
        NSPasteboard *pb_files_text = [NSPasteboard pasteboardWithUniqueName];
        [pb_files_text declareTypes:@[ NSPasteboardTypeFileURL, NSPasteboardTypeString ] owner:nil];
        [pb_files_text setString:[NSURL fileURLWithPath:file].absoluteString forType:NSPasteboardTypeFileURL];
        [pb_files_text setString:@"note.txt" forType:NSPasteboardTypeString];
        expect(sona_paste_board(pb_files_text), @"paste files plus text handled");
        expect_event([NSString stringWithFormat:@"picked|agent|%@", file]);
        [pb_files_text releaseGlobally];

        // Shortcut keys: named ones are fixed, characters come from the keyboard layout.
        expect(sona_key_code(@"space") == 49 && sona_key_code(@"f5") == 96, @"named keys");
        expect(sona_key_code(@"v") < 128 && sona_key_code(@"j") != sona_key_code(@"v"), @"character keys");
        expect(sona_key_code(@"") == UINT32_MAX && sona_key_code(@"nothing") == UINT32_MAX, @"no such key");

        // Keys macOS holds, in the shape CopySymbolicHotKeys lists them.
        NSDictionary *(^system_key)(int, int, BOOL) = ^(int code, int mods, BOOL on) {
            return @{ (__bridge NSString *)kHISymbolicHotKeyCode: @(code),
                      (__bridge NSString *)kHISymbolicHotKeyModifiers: @(mods),
                      (__bridge NSString *)kHISymbolicHotKeyEnabled: @(on) };
        };
        NSArray *listed = @[ system_key(49, cmdKey, NO), system_key(49, controlKey, YES) ];
        expect(sona_listed_hotkey(listed, 49, controlKey), @"a shortcut macOS has on is seen");
        expect(!sona_listed_hotkey(listed, 49, cmdKey), @"one switched off is free");
        expect(!sona_listed_hotkey(listed, 49, controlKey | shiftKey) && !sona_listed_hotkey(listed, 9, controlKey),
               @"other keys are free");

        // A key recorded under another layout is named as the Latin one has it. The layouts
        // are only read; the one in use stays.
        TISInputSourceRef (^layout)(NSString *) = ^TISInputSourceRef(NSString *name) {
            NSDictionary *want = @{ (__bridge NSString *)kTISPropertyInputSourceID: name };
            NSArray *found = CFBridgingRelease(TISCreateInputSourceList((__bridge CFDictionaryRef)want, true));
            return found.count ? (TISInputSourceRef)CFRetain((__bridge CFTypeRef)found[0]) : NULL;
        };
        TISInputSourceRef thai = layout(@"com.apple.keylayout.Thai");
        TISInputSourceRef abc = layout(@"com.apple.keylayout.ABC");
        expect(thai && abc, @"Thai and ABC layouts are there to read");
        expect([sona_latin_name(thai, abc, @"อ") isEqualToString:@"v"], @"the Thai V key is v");
        expect([sona_latin_name(abc, abc, @"j") isEqualToString:@"j"], @"a Latin key keeps its name");
        expect(sona_latin_name(thai, abc, @"space") == nil, @"a named key is left alone");
        if (thai) CFRelease(thai);
        if (abc) CFRelease(abc);

        // The clipboard history: only what is copied after the first look, and nothing hidden.
        NSPasteboard *pb_clip = [NSPasteboard pasteboardWithUniqueName];
        NSString *clips = [work stringByAppendingPathComponent:@"clips"];
        uint8_t bytes[1024];
        uint8_t *clip = bytes;
        uint64_t (^copy)(NSArray<NSString *> *, NSString *, uint32_t) = ^uint64_t(NSArray<NSString *> *extra, NSString *text, uint32_t on) {
            [pb_clip declareTypes:[@[ NSPasteboardTypeString ] arrayByAddingObjectsFromArray:extra] owner:nil];
            [pb_clip setString:text forType:NSPasteboardTypeString];
            return sona_clip_from(pb_clip, on, clips, (uint8_t *)clip, 16);
        };
        expect(copy(@[], @"old", 1) == 0, @"what was there already is not taken");
        expect(sona_clip_from(pb_clip, 1, clips, clip, 16) == 0, @"nothing new, nothing read");
        expect(copy(@[], @"hello", 1) == 6 && !memcmp(clip, "thello", 6), @"a copy is read");
        expect(sona_clip_from(pb_clip, 1, clips, clip, 16) == 0, @"and only once");
        expect(copy(@[ @"org.nspasteboard.ConcealedType" ], @"secret", 1) == 0, @"a password is skipped");
        expect(copy(@[ @"org.nspasteboard.TransientType" ], @"passing", 1) == 0, @"passing text is skipped");
        expect(copy(@[ @"org.nspasteboard.AutoGeneratedType" ], @"made", 1) == 0, @"made text is skipped");
        expect(copy(@[], @"longer than sixteen bytes", 1) == 0, @"too long is left out whole");
        expect(copy(@[], @"while off", 0) == 0 && sona_clip_from(pb_clip, 1, clips, clip, 16) == 0,
               @"what was copied while off stays out");

        // A picture is kept as a file, and the same one again is the same file.
        uint64_t (^copy_png)(NSArray<NSString *> *) = ^uint64_t(NSArray<NSString *> *extra) {
            [pb_clip declareTypes:[@[ NSPasteboardTypePNG ] arrayByAddingObjectsFromArray:extra] owner:nil];
            [pb_clip setData:png_data forType:NSPasteboardTypePNG];
            return sona_clip_from(pb_clip, 1, clips, (uint8_t *)clip, sizeof bytes);
        };
        uint64_t got = copy_png(@[]);
        expect(got > 1 && clip[0] == 'i', @"a copied picture is read");
        NSString *kept = [[NSString alloc] initWithBytes:clip + 1 length:got - 1 encoding:NSUTF8StringEncoding];
        expect([kept hasPrefix:clips] && [[NSData dataWithContentsOfFile:kept] isEqualToData:png_data],
               @"and written under the folder");
        expect(copy_png(@[]) == got, @"the same picture again is the same file");
        expect(copy_png(@[ @"org.nspasteboard.ConcealedType" ]) == 0, @"a hidden picture is skipped");
        [pb_clip declareTypes:@[ NSPasteboardTypePNG, NSPasteboardTypeString ] owner:nil];
        [pb_clip setData:png_data forType:NSPasteboardTypePNG];
        [pb_clip setString:@"cell text" forType:NSPasteboardTypeString];
        expect(sona_clip_from(pb_clip, 1, clips, clip, sizeof bytes) == 10 && clip[0] == 't',
               @"a picture with ordinary text is text");
        [pb_clip clearContents];
        sona_put_image(pb_clip, kept);
        expect([[pb_clip dataForType:NSPasteboardTypePNG] isEqualToData:png_data], @"a picture is copied back");
        expect(sona_clip_from(pb_clip, 1, clips, clip, sizeof bytes) == got, @"and read as the same one");
        [pb_clip releaseGlobally];

        // Cmd+V reaches the app through the main menu. The clipboard is a stand-in all the while.
        stand_in = [NSPasteboard pasteboardWithUniqueName];
        Method general = class_getClassMethod(NSPasteboard.class, @selector(generalPasteboard));
        IMP real_general = method_setImplementation(general, (IMP)stand_in_board);
        NSApp.mainMenu = [NSMenu new]; // Blood UI's: the app menu, then Edit
        [NSApp.mainMenu addItem:[NSMenuItem new]];
        [NSApp.mainMenu addItem:[NSMenuItem new]];
        sona_set_paste_attach(1);
        sona_set_paste_attach(1); // again adds nothing
        expect(NSApp.mainMenu.numberOfItems == 3 && NSApp.mainMenu.itemArray[1].hidden,
               @"one hidden menu claims Cmd+V, ahead of Edit");
        NSMenu *claim = NSApp.mainMenu.itemArray[1].submenu;
        NSEvent *cmd_v = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
            modifierFlags:NSEventModifierFlagCommand timestamp:0 windowNumber:panel.windowNumber context:nil
            characters:@"v" charactersIgnoringModifiers:@"v" isARepeat:NO keyCode:9];
        [stand_in clearContents];
        [stand_in setString:@"hello" forType:NSPasteboardTypeString];
        expect(![claim performKeyEquivalent:cmd_v], @"Cmd+V with text is left to the text field");
        expect(next() == nil, @"and attaches nothing");
        [stand_in clearContents];
        [stand_in writeObjects:@[ [NSURL fileURLWithPath:file] ]];
        expect([claim performKeyEquivalent:cmd_v], @"Cmd+V with a file is claimed");
        expect_event([NSString stringWithFormat:@"picked|agent|%@", file]);
        sona_set_paste_attach(0);
        expect(![claim performKeyEquivalent:cmd_v] && next() == nil, @"Cmd+V is left alone without an agent");
        method_setImplementation(general, real_general);
        [stand_in releaseGlobally];

        // A drag off the shelf with no press to start it ends at once.
        sona_drag_file((const uint8_t *)file.UTF8String, strlen(file.UTF8String));
        expect_event(@"dragend|0");

        // Outside an app bundle there is no login item and no updater.
        expect(sona_login_status() == -1, @"no login item outside a bundle");
        expect(sona_updater_status() == -1, @"no updater outside a bundle");

        [board releaseGlobally];
        [NSFileManager.defaultManager removeItemAtPath:work error:nil];
    }
    if (!failures) puts("desktop_mac.m self-test passed");
    return failures ? 1 : 0;
}
