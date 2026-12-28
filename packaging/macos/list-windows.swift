// Prints the main display's width, then the bounds of each on-screen window of the process whose
// id is given. The smoke test uses it: unlike a screenshot of them, listing windows needs no Screen Recording permission.
//   swift packaging/macos/list-windows.swift PID
import CoreGraphics
import Foundation

guard CommandLine.arguments.count == 2, let pid = Int(CommandLine.arguments[1]) else {
    fatalError("usage: swift list-windows.swift PID")
}
print("screen", CGDisplayBounds(CGMainDisplayID()).width)
let windows = CGWindowListCopyWindowInfo(.optionOnScreenOnly, kCGNullWindowID) as? [[String: Any]]
for window in windows ?? [] where window[kCGWindowOwnerPID as String] as? Int == pid {
    let bounds = window[kCGWindowBounds as String] as? [String: Double] ?? [:]
    print(bounds["X"] ?? 0, bounds["Y"] ?? 0, bounds["Width"] ?? 0, bounds["Height"] ?? 0)
}
