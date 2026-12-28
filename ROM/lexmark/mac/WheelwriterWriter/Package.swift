// swift-tools-version:5.7
// Wheelwriter Writer: a small WYSIWYG word processor that prints on the
// Wheelwriter through the RP2350 interface board.
//
//   swift build -c release      (needs the Xcode command-line tools)
//   ./make_app.sh               (wraps the binary as WheelwriterWriter.app)
import PackageDescription

let package = Package(
    name: "WheelwriterWriter",
    platforms: [.macOS(.v12)],
    targets: [
        .executableTarget(name: "WheelwriterWriter", path: "Sources/WheelwriterWriter"),
    ]
)
