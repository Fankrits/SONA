// Moves the pointer to a point counted from the top left of the main display.
//   swift move-pointer.swift X Y
import CoreGraphics
import Foundation

let target = CGPoint(x: Double(CommandLine.arguments[1])!, y: Double(CommandLine.arguments[2])!)
// Two events, so a view under the pointer sees it arrive and then move.
for offset in [3.0, 0.0] {
    CGEvent(mouseEventSource: nil, mouseType: .mouseMoved,
            mouseCursorPosition: CGPoint(x: target.x + offset, y: target.y),
            mouseButton: .left)!.post(tap: .cghidEventTap)
    Thread.sleep(forTimeInterval: 0.2)
}
// Shows in the log whether the system accepted the events.
let now = CGEvent(source: nil)!.location
print("pointer at \(now.x) \(now.y), may post events: \(CGPreflightPostEventAccess())")
