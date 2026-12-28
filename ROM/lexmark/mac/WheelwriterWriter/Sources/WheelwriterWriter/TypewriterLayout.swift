// TypewriterLayout.swift - reads the editor's own layout and lists every
// character and image dot at its position on paper.
import AppKit

enum TypewriterLayout {
    /// Every strike in the document, in carrier/paper units. Lines come from
    /// the text view's layout, so the printout wraps exactly as the screen.
    /// Text lines are 32 units (1/6 inch) apart; a line holding an image is
    /// as tall as the image. Text sits 24 units below the top of its line.
    static func strikes(in textView: NSTextView, defaultWheel: Wheel) -> [Strike] {
        guard let lm = textView.layoutManager, let tc = textView.textContainer,
              let ts = textView.textStorage, ts.length > 0 else { return [] }
        lm.ensureLayout(for: tc)
        let text = ts.string as NSString
        var strikes: [Strike] = []
        var yTop = 0

        lm.enumerateLineFragments(forGlyphRange: lm.glyphRange(for: tc)) { rect, _, _, glyphRange, _ in
            let charRange = lm.characterRange(forGlyphRange: glyphRange, actualGlyphRange: nil)
            var imageUnits = 0
            ts.enumerateAttribute(.attachment, in: charRange) { value, _, _ in
                if let a = value as? DotImageAttachment { imageUnits = max(imageUnits, a.rows * dotDY) }
            }
            let lineHeight = max(lineUnits, imageUnits)
            let baseline = yTop + lineHeight - 8

            var g = glyphRange.location
            while g < NSMaxRange(glyphRange) {
                defer { g += 1 }
                let ci = lm.characterIndexForGlyph(at: g)
                guard ci < ts.length else { continue }
                let xPoints = rect.minX + lm.location(forGlyphAt: g).x
                let x = Int((xPoints * unitsPerInchX / pointsPerInch).rounded())
                let attrs = ts.attributes(at: ci, effectiveRange: nil)

                if let image = attrs[.attachment] as? DotImageAttachment {
                    for (r, row) in image.bitmap.enumerated() {
                        for (c, on) in row.enumerated() where on {
                            strikes.append(Strike(x: x + c * dotDX, y: yTop + r * dotDY,
                                                  code: EBCDIC.period, wheel: nil))
                        }
                    }
                    continue
                }

                let charRangeOne = text.rangeOfComposedCharacterSequence(at: ci)
                guard charRangeOne.location == ci else { continue }   // second glyph of one character
                let s = text.substring(with: charRangeOne)
                guard let ch = s.first, !ch.isNewline else { continue }
                let style = Style(attributes: attrs) ?? Style(wheel: defaultWheel)
                let wheel = style.wheel.rawValue

                if style.underline {
                    strikes.append(Strike(x: x, y: baseline, code: EBCDIC.underscore, wheel: wheel))
                }
                guard let code = EBCDIC.code(for: ch) else { continue }   // spaces, tabs, unprintable
                strikes.append(Strike(x: x, y: baseline, code: code, wheel: wheel))
                if style.bold {
                    // Typewriter bold: strike again 1/120 inch to the right.
                    strikes.append(Strike(x: x + 1, y: baseline, code: code, wheel: wheel))
                }
            }
            yTop += lineHeight
        }
        return strikes
    }
}
