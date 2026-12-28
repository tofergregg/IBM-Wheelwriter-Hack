// Planner.swift - turns positioned strikes into typewriter calls.
// Foundation only, so the logic can be tested without AppKit.
//
// Units (Wheelwriter 30 Series II, measured 2026-12-14):
//   horizontal: 1/120 inch (12 pitch = 10 units per character)
//   vertical:   about 1/192 inch (single spacing = 32 units = 1/6 inch)
//
// Calls go to the board as "call 6b AX BX CX DX" (hex), one INT 6Bh each:
//   AH=07 print a character: AL = EBCDIC code, CL = escapement afterwards,
//         CH=1 = no escapement, DH=80h escape right, DH=90h escape left
//   AH=09 AL=2 move the carrier to absolute position CX
//   AH=0A paper feed DX units: AL=80h forward, AL=00h reverse
import Foundation

/// One character struck at an absolute position. `wheel` nil = any wheel
/// (image dots use the period, which every wheel has).
public struct Strike: Equatable {
    public var x: Int
    public var y: Int
    public var code: UInt8
    public var wheel: String?
    public init(x: Int, y: Int, code: UInt8, wheel: String?) {
        self.x = x; self.y = y; self.code = code; self.wheel = wheel
    }
}

public struct Call: Equatable {
    public var ax: UInt16
    public var cx: UInt16 = 0
    public var dx: UInt16 = 0
    public init(ax: UInt16, cx: UInt16 = 0, dx: UInt16 = 0) { self.ax = ax; self.cx = cx; self.dx = dx }
    /// The board command for this call.
    public var line: String { "call 6b " + String(ax, radix: 16) + " 0 " + String(cx, radix: 16) + " " + String(dx, radix: 16) }

    static func move(to x: Int) -> Call { Call(ax: 0x0902, cx: UInt16(clamping: max(0, x))) }
    static func feed(_ units: Int) -> Call {
        units >= 0 ? Call(ax: 0x0A80, dx: UInt16(clamping: units)) : Call(ax: 0x0A00, dx: UInt16(clamping: -units))
    }
    static func strike(_ code: UInt8, escape: Int) -> Call {
        if escape == 0 { return Call(ax: 0x0700 | UInt16(code), cx: 0x0100, dx: 0x8000) }
        return Call(ax: 0x0700 | UInt16(code), cx: UInt16(abs(escape)), dx: escape > 0 ? 0x8000 : 0x9000)
    }
}

public enum Step: Equatable {
    case calls([Call])
    /// Stop and ask for this printwheel.
    case changeWheel(String)
    /// Stop and ask for a new sheet (page number, from 1).
    case newSheet(Int)
}

public struct Plan {
    public var steps: [Step]
    public var totalCalls: Int { steps.reduce(0) { n, s in if case .calls(let c) = s { return n + c.count }; return n } }
    public var wheelChanges: Int { steps.filter { if case .changeWheel = $0 { return true }; return false }.count }
}

/// Plan a print job.
/// - strikes: every character and dot, in document coordinates.
/// - installedWheel: the wheel on the typewriter when printing starts.
/// - pageUnits: printable length of a sheet (vertical units).
/// The first row of each page prints on the line the carriage is on when the
/// page starts. On each page, all strikes for one wheel are printed (rows
/// top to bottom, alternating direction), then the paper is rolled back for
/// the next wheel, so each wheel is changed at most once per page.
public func makePlan(strikes: [Strike], installedWheel: String, pageUnits: Int, maxEscape: Int = 14) -> Plan {
    guard let minY = strikes.map(\.y).min() else { return Plan(steps: []) }
    var steps: [Step] = []
    var installed = installedWheel
    let pageSize = max(pageUnits, 1)
    let pages = Dictionary(grouping: strikes.enumerated(), by: { ($0.element.y - minY) / pageSize })

    for (pageIndex, key) in pages.keys.sorted().enumerated() {
        // Keep document order (enumerated offset) as the tie-breaker.
        let page = pages[key]!.sorted { ($0.element.y, $0.element.x, $0.offset) < ($1.element.y, $1.element.x, $1.offset) }
        if pageIndex > 0 { steps.append(.newSheet(pageIndex + 1)) }
        var curY = page.first!.element.y
        var curX: Int? = nil

        // Wheels in order of first use, the installed one first.
        var wheels: [String] = []
        for s in page { if let w = s.element.wheel, !wheels.contains(w) { wheels.append(w) } }
        if wheels.isEmpty { wheels = [installed] }
        if let i = wheels.firstIndex(of: installed) { wheels.remove(at: i); wheels.insert(installed, at: 0) }
        let anyWheel = wheels[0]   // image dots print with the first wheel

        for wheel in wheels {
            if wheel != installed { steps.append(.changeWheel(wheel)); installed = wheel }
            var calls: [Call] = []
            let group = page.filter { ($0.element.wheel ?? anyWheel) == wheel }
            var rows: [(y: Int, strikes: [Strike])] = []
            for s in group {
                if rows.last?.y == s.element.y { rows[rows.count - 1].strikes.append(s.element) }
                else { rows.append((s.element.y, [s.element])) }
            }
            for row in rows {
                if row.y != curY { calls.append(.feed(row.y - curY)); curY = row.y }
                // Start from whichever end of the row is nearer the carriage.
                var seq = row.strikes
                if let cx = curX, abs(cx - seq.last!.x) < abs(cx - seq.first!.x) {
                    seq = reversedKeepingOverstrikeOrder(seq)
                }
                for (k, s) in seq.enumerated() {
                    if curX != s.x { calls.append(.move(to: s.x)); curX = s.x }
                    if k + 1 < seq.count {
                        let n = seq[k + 1].x
                        let d = n - s.x
                        if d != 0 && abs(d) <= maxEscape && n >= 0 {
                            calls.append(.strike(s.code, escape: d)); curX = n
                            continue
                        }
                    }
                    calls.append(.strike(s.code, escape: 0))
                }
            }
            steps.append(.calls(calls))
        }
        // Leave the paper one line below the last row, carrier at the margin.
        let lastY = page.last!.element.y
        steps.append(.calls([.feed(lastY + 32 - curY), .move(to: 0)]))
    }
    return Plan(steps: steps)
}

/// Reverse a row for right-to-left printing, but keep strikes that share a
/// position (an underscore and its character) in their original order.
func reversedKeepingOverstrikeOrder(_ row: [Strike]) -> [Strike] {
    var groups: [[Strike]] = []
    for s in row {
        if groups.last?.first?.x == s.x { groups[groups.count - 1].append(s) } else { groups.append([s]) }
    }
    return groups.reversed().flatMap { $0 }
}

/// ASCII to EBCDIC code page 500, the typewriter's own character code.
public enum EBCDIC {
    static let table: [UInt8] = [   // ASCII 20h-7Eh
        0x40, 0x4f, 0x7f, 0x7b, 0x5b, 0x6c, 0x50, 0x7d, 0x4d, 0x5d, 0x5c, 0x4e,
        0x6b, 0x60, 0x4b, 0x61, 0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7,
        0xf8, 0xf9, 0x7a, 0x5e, 0x4c, 0x7e, 0x6e, 0x6f, 0x7c, 0xc1, 0xc2, 0xc3,
        0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6,
        0xd7, 0xd8, 0xd9, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0x4a,
        0xe0, 0x5a, 0x5f, 0x6d, 0x79, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
        0x88, 0x89, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0xa2,
        0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xc0, 0xbb, 0xd0, 0xa1,
    ]
    public static let underscore: UInt8 = 0x6D
    public static let period: UInt8 = 0x4B

    /// EBCDIC for a printable character; nil for spaces and anything the
    /// typewriter cannot print. Typographic quotes and dashes become ASCII.
    public static func code(for ch: Character) -> UInt8? {
        let mapped: Character
        switch ch {
        case "\u{2018}", "\u{2019}", "\u{201A}", "\u{2032}": mapped = "'"
        case "\u{201C}", "\u{201D}", "\u{201E}", "\u{2033}": mapped = "\""
        case "\u{2010}", "\u{2011}", "\u{2012}", "\u{2013}", "\u{2014}", "\u{2212}": mapped = "-"
        default: mapped = ch
        }
        guard let a = mapped.asciiValue, a > 0x20, a < 0x7F else { return nil }
        return table[Int(a) - 0x20]
    }
}
