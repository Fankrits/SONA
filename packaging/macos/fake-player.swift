// A stand-in music player for smoke-test.sh: tells macOS it is playing one song with a cover.
//   fake-player COVER.png
import AppKit
import MediaPlayer

let app = NSApplication.shared
app.setActivationPolicy(.accessory)

// macOS only lists a player that answers remote commands.
let commands = MPRemoteCommandCenter.shared()
for command in [commands.playCommand, commands.pauseCommand, commands.togglePlayPauseCommand] {
    command.addTarget { _ in .success }
}

var info: [String: Any] = [
    MPMediaItemPropertyTitle: "Midnight City",
    MPMediaItemPropertyArtist: "M83",
    MPMediaItemPropertyPlaybackDuration: 244.0,
    MPNowPlayingInfoPropertyElapsedPlaybackTime: 72.0,
    MPNowPlayingInfoPropertyPlaybackRate: 1.0,
]
if let cover = NSImage(contentsOfFile: CommandLine.arguments[1]) {
    info[MPMediaItemPropertyArtwork] = MPMediaItemArtwork(boundsSize: cover.size) { _ in cover }
}
MPNowPlayingInfoCenter.default().nowPlayingInfo = info
MPNowPlayingInfoCenter.default().playbackState = .playing
app.run()
