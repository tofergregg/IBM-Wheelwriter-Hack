// KeyListener.swift - receives keystrokes typed on the Wheelwriter.
//
// The board reports every key the typewriter reads as a "#K" line (rpc
// module version 2 and later):
//   #K char a          a character key (Shift applied)
//   #K key return      a function key: space, tab, return, backspace,
//                      correct, up, down, left, right
//   #K code+h fn=88    a Code combination (ignored here)
// "halfduplex on" makes the board swallow keys (they are reported but the
// typewriter does not act on them); "halfduplex off" restores normal typing.
import Foundation

enum TypewriterKey: Equatable {
    case text(String)
    case deleteBackward
    case left, right, up, down

    /// The key a "#K" line reports, or nil for anything else.
    static func parse(_ line: String) -> TypewriterKey? {
        guard line.hasPrefix("#K ") else { return nil }
        let rest = line.dropFirst(3)
        if rest.hasPrefix("char "), let c = rest.dropFirst(5).first { return .text(String(c)) }
        guard rest.hasPrefix("key ") else { return nil }
        switch rest.dropFirst(4) {
        case "space": return .text(" ")
        case "tab": return .text("\t")
        case "return": return .text("\n")
        case "backspace", "correct": return .deleteBackward
        case "left": return .left
        case "right": return .right
        case "up": return .up
        case "down": return .down
        default: return nil
        }
    }
}

final class KeyListener {
    enum Mode { case full, half }

    /// Called on the main thread.
    var onKey: (TypewriterKey) -> Void = { _ in }
    var onStatus: (String) -> Void = { _ in }

    private let lock = NSLock()
    private var stopRequested = false
    private var finished: DispatchSemaphore?

    var isRunning: Bool { lock.lock(); defer { lock.unlock() }; return finished != nil }

    func start(_ mode: Mode) {
        stop()
        let done = DispatchSemaphore(value: 0)
        lock.lock(); stopRequested = false; finished = done; lock.unlock()
        let thread = Thread { [weak self] in
            self?.loop(mode)
            done.signal()
        }
        thread.name = "Wheelwriter keys"
        thread.start()
    }

    /// Stop listening and put the board back in full duplex. Waits (briefly)
    /// for the port to be released, so printing can open it next.
    func stop() {
        lock.lock()
        let done = finished
        stopRequested = true
        finished = nil
        lock.unlock()
        _ = done?.wait(timeout: .now() + 2)
    }

    private var shouldStop: Bool { lock.lock(); defer { lock.unlock() }; return stopRequested }

    private func status(_ s: String) { DispatchQueue.main.async { self.onStatus(s) } }

    private func loop(_ mode: Mode) {
        var announcedWaiting = false
        while !shouldStop {
            guard let port = Board.findPort() else {
                if !announcedWaiting { status("Waiting for the board…"); announcedWaiting = true }
                Thread.sleep(forTimeInterval: 0.5)
                continue
            }
            announcedWaiting = false
            do {
                let board = try Board(path: port)
                try board.send(mode == .half ? "halfduplex on" : "halfduplex off")
                status(mode == .half ? "Typewriter keys: half duplex (typewriter silent)"
                                     : "Typewriter keys: full duplex")
                while !shouldStop {
                    guard let line = try board.readLine(timeout: 0.25) else { continue }
                    if let key = TypewriterKey.parse(line) {
                        DispatchQueue.main.async { self.onKey(key) }
                    }
                }
                try? board.send("halfduplex off")
            } catch {
                // Usually the board rebooting (the typewriter was switched off).
                status("Board disconnected; reconnecting…")
                Thread.sleep(forTimeInterval: 0.5)
            }
        }
    }
}
