// Checks desktop_mac.m without showing a window, opening a menu or moving the pointer: drags
// are played by a stand-in NSDraggingInfo. Run it with packaging/macos/selftest.sh.
#import <AppKit/AppKit.h>
#include <poll.h>
#include <sys/stat.h>

int32_t blood_island_start(const uint8_t *drops, uint64_t len);
void blood_island_accept_drops(uint32_t on);
uint64_t blood_island_next_event(uint8_t *out, uint64_t cap);
void blood_island_drag_file(const uint8_t *path, uint64_t len);
uint64_t blood_island_thumbnail(const uint8_t *path, uint64_t len, uint8_t *out, uint64_t cap);
uint64_t blood_island_airdrop_icon(uint8_t *out, uint64_t cap);
int32_t blood_island_login_status(void);
int32_t blood_island_updater_status(void);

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
    uint64_t len = blood_island_next_event(buffer, sizeof buffer);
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
    return blood_island_thumbnail((const uint8_t *)utf8, strlen(utf8), out, cap);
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
        pipe_end = blood_island_start((const uint8_t *)drops.UTF8String, strlen(drops.UTF8String));
        expect(pipe_end >= 0 && !readable(), @"start gives an empty pipe");

        // The window is never ordered front.
        NSPanel *panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 400, 200)
            styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
            backing:NSBackingStoreBuffered defer:NO];
        panel.level = NSStatusWindowLevel;
        WindowDelegate *delegate = [WindowDelegate new];
        panel.delegate = delegate;
        blood_island_accept_drops(1);
        blood_island_accept_drops(1); // again is harmless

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

        blood_island_accept_drops(0);
        expect([window draggingEntered:info] == NSDragOperationNone, @"refused with no drop zone on");
        expect(next() == nil, @"a refused drag makes no event");
        blood_island_accept_drops(1);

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

        drag.draggingSource = [NSClassFromString(@"BloodIslandDragSource") new];
        expect([window draggingEntered:info] == NSDragOperationNone, @"its own tile is refused");
        expect(next() == nil, @"its own tile makes no event");

        // Menu entries become events.
        NSMenuItem *entry = [NSMenuItem new];
        entry.representedObject = @"settings";
        id menu = [NSClassFromString(@"BloodIslandMenu") new];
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
        expect(blood_island_airdrop_icon(pixels, sizeof pixels) == 1, @"AirDrop has an icon");
        expect(pixels[(48 * 96 + 48) * 4 + 3] > 0, @"the AirDrop icon is drawn");
        expect(blood_island_airdrop_icon(pixels, 16) == 0, @"a short buffer is refused for AirDrop icon");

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

        // A drag off the shelf with no press to start it ends at once.
        blood_island_drag_file((const uint8_t *)file.UTF8String, strlen(file.UTF8String));
        expect_event(@"dragend|0");

        // Outside an app bundle there is no login item and no updater.
        expect(blood_island_login_status() == -1, @"no login item outside a bundle");
        expect(blood_island_updater_status() == -1, @"no updater outside a bundle");

        [board releaseGlobally];
        [NSFileManager.defaultManager removeItemAtPath:work error:nil];
    }
    if (!failures) puts("desktop_mac.m self-test passed");
    return failures ? 1 : 0;
}
