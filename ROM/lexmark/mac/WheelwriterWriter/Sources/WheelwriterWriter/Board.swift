// Board.swift - the USB serial link to the RP2350 interface board, and the
// print runner that feeds it a plan.
import Foundation
#if canImport(Darwin)
import Darwin
#else
import Glibc
#endif

public enum BoardError: LocalizedError {
    case noPort
    case open(String)
    case io(String)
    case board(String)
    case timeout(Int, Int)
    case cancelled

    public var errorDescription: String? {
        switch self {
        case .noPort: return "No Wheelwriter board found. Is it plugged in, and is no other program (screen, wwterm) using it?"
        case .open(let s): return "Could not open the board's serial port: \(s)"
        case .io(let s): return "Serial port error: \(s)"
        case .board(let s): return "The board reported an error: \(s)"
        case .timeout(let done, let total): return "No answer from the typewriter after \(done) of \(total) steps. Is the typewriter on, and was it switched on with the board connected?"
        case .cancelled: return "Printing was cancelled."
        }
    }
}

public final class Board {
    private let fd: Int32
    private var buffer = [UInt8]()

    /// The first /dev/cu.usbmodem* device (macOS), or /dev/ttyACM* (Linux).
    public static func findPort() -> String? {
        let names = (try? FileManager.default.contentsOfDirectory(atPath: "/dev")) ?? []
        let hits = names.filter { $0.hasPrefix("cu.usbmodem") || $0.hasPrefix("ttyACM") }.sorted()
        return hits.first.map { "/dev/" + $0 }
    }

    public init(path: String) throws {
        fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK)
        if fd < 0 { throw BoardError.open(String(cString: strerror(errno))) }
        var t = termios()
        tcgetattr(fd, &t)
        cfmakeraw(&t)
        cfsetispeed(&t, speed_t(B115200))
        cfsetospeed(&t, speed_t(B115200))
        t.c_cflag |= tcflag_t(CLOCAL | CREAD)
        tcsetattr(fd, TCSANOW, &t)
        tcflush(fd, TCIOFLUSH)
    }

    deinit { close(fd) }

    public func send(_ line: String) throws {
        var bytes = Array((line + "\n").utf8)
        while !bytes.isEmpty {
            let n = bytes.withUnsafeBytes { write(fd, $0.baseAddress, $0.count) }
            if n > 0 { bytes.removeFirst(n); continue }
            if n < 0 && errno != EAGAIN && errno != EINTR { throw BoardError.io(String(cString: strerror(errno))) }
            var p = pollfd(fd: fd, events: Int16(POLLOUT), revents: 0)
            _ = poll(&p, 1, 100)
        }
    }

    /// The next line from the board, or nil after `timeout` seconds.
    public func readLine(timeout: TimeInterval) throws -> String? {
        let deadline = Date().addingTimeInterval(timeout)
        while true {
            if let nl = buffer.firstIndex(of: 10) {
                let line = String(decoding: buffer[..<nl], as: UTF8.self)
                buffer.removeSubrange(...nl)
                return line.trimmingCharacters(in: .whitespacesAndNewlines)
            }
            let left = deadline.timeIntervalSinceNow
            if left <= 0 { return nil }
            var p = pollfd(fd: fd, events: Int16(POLLIN), revents: 0)
            let r = poll(&p, 1, Int32(min(left, 0.25) * 1000))
            if r < 0 && errno != EINTR { throw BoardError.io(String(cString: strerror(errno))) }
            if r > 0 {
                if p.revents & Int16(POLLHUP | POLLERR) != 0 { throw BoardError.io("the board disconnected") }
                var chunk = [UInt8](repeating: 0, count: 512)
                let n = chunk.withUnsafeMutableBytes { read(fd, $0.baseAddress, $0.count) }
                if n > 0 { buffer.append(contentsOf: chunk[0..<n]) }
                else if n == 0 { throw BoardError.io("the board disconnected") }
            }
        }
    }

    /// Send calls with up to `window` in flight, waiting for every "#C" reply.
    public func run(_ calls: [Call], window: Int = 32,
                    progress: (Int) -> Void, cancelled: () -> Bool) throws {
        var sent = 0, done = 0
        while done < calls.count {
            while sent < calls.count && sent - done < window && !cancelled() {
                try send(calls[sent].line); sent += 1
            }
            if cancelled() && done == sent { throw BoardError.cancelled }
            guard let line = try readLine(timeout: 30) else { throw BoardError.timeout(done, calls.count) }
            if line.hasPrefix("#ERR") { throw BoardError.board(line) }
            if line.hasPrefix("#C") {
                if line.contains("timeout") { throw BoardError.timeout(done, calls.count) }
                done += 1
                progress(done)
            }
        }
    }
}

/// Runs a plan, stopping for wheel changes and new sheets.
public final class PrintRunner {
    /// Ask the user to fit a wheel; return false to cancel the job.
    public var askWheel: (String) -> Bool = { _ in true }
    /// Ask the user for sheet n; return false to cancel the job.
    public var askSheet: (Int) -> Bool = { _ in true }
    /// Called with (calls done, total calls).
    public var progress: (Int, Int) -> Void = { _, _ in }
    public var isCancelled: () -> Bool = { false }

    public init() {}

    public func run(_ plan: Plan, on board: Board) throws {
        let total = plan.totalCalls
        var base = 0
        for step in plan.steps {
            if isCancelled() { throw BoardError.cancelled }
            switch step {
            case .changeWheel(let w):
                if !askWheel(w) { throw BoardError.cancelled }
            case .newSheet(let n):
                if !askSheet(n) { throw BoardError.cancelled }
            case .calls(let calls):
                let start = base
                try board.run(calls, progress: { self.progress(start + $0, total) }, cancelled: isCancelled)
                base += calls.count
            }
        }
    }
}
