// Wheels.swift - printwheels, the screen scale, and text styles.
import AppKit
import CoreText

/// Screen scale: one inch of paper is 96 points on screen.
let pointsPerInch: CGFloat = 96
let unitsPerInchX: CGFloat = 120          // carrier units
let unitsPerInchY: CGFloat = 192          // paper-feed units (32 = 1/6 inch)
let lineUnits = 32                        // single spacing
let linePoints = pointsPerInch / 6        // 16 pt per line on screen
/// Width of the typing area for new documents (Format > Page Width…);
/// 6.5 in = 8.5 in paper with 1 in margins. Each document stores its own.
var defaultTextWidthInches: CGFloat {
    get { let v = UserDefaults.standard.double(forKey: "textWidthInches"); return v > 0 ? CGFloat(v) : 6.5 }
    set { UserDefaults.standard.set(Double(newValue), forKey: "textWidthInches") }
}
let textWidthRange: ClosedRange<CGFloat> = 1.0...13.0   // up to a wide platen

/// Image dots: one period per pixel, 3 x 5 units apart (about 1/40 inch
/// each way), the same spacing as wwraster.py.
let dotDX = 3
let dotDY = 5

enum Wheel: String, CaseIterable {
    case prestigeElite12 = "Prestige Elite 12P"
    case courier12 = "Courier 12 12P"
    case courier10 = "Courier 10"
    case courier10DPPC = "Courier 10 DP PC"
    case ocrA = "OCR-A"
    case script12 = "Script 12P"

    /// Character width in carrier units: 10 for 12 pitch, 12 for 10 pitch.
    var pitchUnits: Int {
        switch self {
        case .courier10, .courier10DPPC, .ocrA: return 12
        default: return 10
        }
    }

    /// Screen fonts to try, best match first. The real wheel faces are rarely
    /// installed, so most are stand-ins. Whatever font is used, every
    /// character is drawn exactly as wide as the wheel's on paper (see
    /// displayFont), so lines wrap on screen as they print.
    private var fontCandidates: [String] {
        switch self {
        case .prestigeElite12: return ["PrestigeEliteStd-Bd", "Prestige Elite Std", "PrestigeElite", "Prestige", "AndaleMono", "Menlo-Regular"]
        case .courier12, .courier10: return ["Courier", "CourierNewPSMT", "Menlo-Regular"]
        case .courier10DPPC: return ["CourierNewPSMT", "Courier", "Menlo-Regular"]
        case .ocrA: return ["OCRAStd", "OCR A Std", "OCR-A", "OCRA", "OCR A Extended", "OCRAExtended", "Menlo-Regular"]
        // IBM Script is an upright, single-weight handwriting face.
        // Bitstream's Script 12 Pitch (loaded by FontLoader), else a stand-in.
        case .script12: return ["Script12PitchBT-Roman", "Script 12 Pitch", "Noteworthy-Light", "Chalkboard", "BradleyHandITCTT-Bold", "Courier-Oblique"]
        }
    }

    /// Width of one character on screen.
    var advancePoints: CGFloat { CGFloat(pitchUnits) * pointsPerInch / unitsPerInchX }

    private static var fontCache: [Wheel: NSFont] = [:]

    /// The screen font: the first installed candidate. A monospaced font is
    /// sized so its own character width matches the wheel's (that is how
    /// typewriter fonts such as Script 12 Pitch are designed); any other font
    /// is sized like a typewriter face of this pitch. Either way every
    /// glyph's advance is then fixed to exactly one character width.
    var displayFont: NSFont {
        if let f = Wheel.fontCache[self] { return f }
        var font = NSFont.userFixedPitchFont(ofSize: advancePoints / 0.6) ?? NSFont.systemFont(ofSize: 12)
        for name in fontCandidates {
            guard let probe = NSFont(name: name, size: 100) else { continue }
            var size = advancePoints / 0.6
            if probe.isFixedPitch {
                let w = NSAttributedString(string: String(repeating: "M", count: 10),
                                           attributes: [.font: probe]).size().width / 10
                if w > 0 { size = 100 * advancePoints / w }
            }
            let desc = NSFontDescriptor(fontAttributes: [
                .name: name,
                .fixedAdvance: NSNumber(value: Double(advancePoints)),
            ])
            if let f = NSFont(descriptor: desc, size: size) { font = f; break }
        }
        Wheel.fontCache[self] = font
        return font
    }
}

/// Makes fonts shipped with the app usable without installing them:
/// every .otf/.ttf in the app's Resources/Fonts folder (see make_app.sh), or,
/// when run with `swift run`, in the "Script 12 Pitch" and "Fonts" folders
/// next to Package.swift.
enum FontLoader {
    static func registerBundledFonts() {
        var dirs: [URL] = []
        if let res = Bundle.main.resourceURL { dirs.append(res.appendingPathComponent("Fonts")) }
        let cwd = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
        dirs.append(cwd.appendingPathComponent("Script 12 Pitch"))
        dirs.append(cwd.appendingPathComponent("Fonts"))
        for dir in dirs {
            guard let walker = FileManager.default.enumerator(at: dir, includingPropertiesForKeys: nil) else { continue }
            for case let url as URL in walker where ["otf", "ttf"].contains(url.pathExtension.lowercased()) {
                CTFontManagerRegisterFontsForURL(url as CFURL, .process, nil)
            }
        }
    }
}

extension NSAttributedString.Key {
    static let wwWheel = NSAttributedString.Key("wwWheel")
    static let wwBold = NSAttributedString.Key("wwBold")
}

/// Paragraph styles: text lines are exactly one typewriter line tall;
/// paragraphs holding an image grow to fit it.
let textParagraphStyle: NSParagraphStyle = {
    let p = NSMutableParagraphStyle()
    p.minimumLineHeight = linePoints
    p.maximumLineHeight = linePoints
    p.lineBreakMode = .byWordWrapping
    p.tabStops = []
    p.defaultTabInterval = 8 * 10 * pointsPerInch / unitsPerInchX   // every 8 columns at 12 pitch
    return p
}()

let imageParagraphStyle: NSParagraphStyle = {
    let p = textParagraphStyle.mutableCopy() as! NSMutableParagraphStyle
    p.maximumLineHeight = 0
    return p
}()

struct Style: Equatable {
    var wheel: Wheel
    var bold: Bool
    var underline: Bool

    init(wheel: Wheel, bold: Bool = false, underline: Bool = false) {
        self.wheel = wheel; self.bold = bold; self.underline = underline
    }

    init?(attributes a: [NSAttributedString.Key: Any]) {
        guard let raw = a[.wwWheel] as? String, let w = Wheel(rawValue: raw) else { return nil }
        wheel = w
        bold = (a[.wwBold] as? Bool) ?? false
        underline = ((a[.underlineStyle] as? Int) ?? 0) != 0
    }

    /// Character attributes (no paragraph style).
    var attributes: [NSAttributedString.Key: Any] {
        [
            .font: wheel.displayFont,
            .wwWheel: wheel.rawValue,
            .wwBold: bold,
            // Bold is drawn by outlining the glyphs, which keeps every
            // character exactly as wide as on paper.
            .strokeWidth: bold ? -4.0 : 0.0,
            .underlineStyle: underline ? NSUnderlineStyle.single.rawValue : 0,
            .foregroundColor: NSColor.black,
            .ligature: 0,
        ]
    }

    var typingAttributes: [NSAttributedString.Key: Any] {
        var a = attributes
        a[.paragraphStyle] = textParagraphStyle
        return a
    }
}
