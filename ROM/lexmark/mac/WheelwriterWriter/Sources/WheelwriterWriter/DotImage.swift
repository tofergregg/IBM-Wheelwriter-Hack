// DotImage.swift - images printed one period per pixel.
import AppKit

/// An inline image. Keeps the original file bytes (for saving) and the 1-bit
/// bitmap that gets printed; shows the bitmap on screen as dots at their
/// printed spacing.
final class DotImageAttachment: NSTextAttachment {
    let fileData: Data
    let bitmap: [[Bool]]          // rows top to bottom; true = strike a period

    var columns: Int { bitmap.first?.count ?? 0 }
    var rows: Int { bitmap.count }

    init?(fileData: Data, threshold: UInt8 = 128) {
        guard let bm = DotImageAttachment.makeBitmap(fileData, threshold: threshold) else { return nil }
        self.fileData = fileData
        self.bitmap = bm
        super.init(data: nil, ofType: nil)
        let size = DotImageAttachment.screenSize(columns: bm.first?.count ?? 0, rows: bm.count)
        image = DotImageAttachment.render(bm, size: size)
        bounds = CGRect(origin: .zero, size: size)
    }

    required init?(coder: NSCoder) { fatalError("DotImageAttachment is not archived") }

    static func screenSize(columns: Int, rows: Int) -> NSSize {
        NSSize(width: max(1, CGFloat(columns * dotDX) * pointsPerInch / unitsPerInchX),
               height: max(1, CGFloat(rows * dotDY) * pointsPerInch / unitsPerInchY))
    }

    /// Any image to black and white at its own pixel size: transparent areas
    /// count as white paper, then each pixel is black if darker than threshold.
    static func makeBitmap(_ data: Data, threshold: UInt8) -> [[Bool]]? {
        guard let rep = NSBitmapImageRep(data: data), let cg = rep.cgImage else { return nil }
        let w = cg.width, h = cg.height
        guard w > 0, h > 0 else { return nil }
        var grey = [UInt8](repeating: 255, count: w * h)
        let ok: Bool = grey.withUnsafeMutableBytes { buf in
            guard let ctx = CGContext(data: buf.baseAddress, width: w, height: h, bitsPerComponent: 8,
                                      bytesPerRow: w, space: CGColorSpaceCreateDeviceGray(),
                                      bitmapInfo: CGImageAlphaInfo.none.rawValue) else { return false }
            ctx.setFillColor(gray: 1, alpha: 1)
            ctx.fill(CGRect(x: 0, y: 0, width: w, height: h))
            ctx.interpolationQuality = .none
            ctx.draw(cg, in: CGRect(x: 0, y: 0, width: w, height: h))
            return true
        }
        guard ok else { return nil }
        // Row 0 of the buffer is the top of the image.
        return (0..<h).map { y in (0..<w).map { x in grey[y * w + x] < threshold } }
    }

    static func render(_ bm: [[Bool]], size: NSSize) -> NSImage {
        let cw = CGFloat(dotDX) * pointsPerInch / unitsPerInchX
        let ch = CGFloat(dotDY) * pointsPerInch / unitsPerInchY
        let r = min(cw, ch) * 0.45
        return NSImage(size: size, flipped: true) { _ in
            NSColor.black.setFill()
            for (y, row) in bm.enumerated() {
                for (x, on) in row.enumerated() where on {
                    let cx = (CGFloat(x) + 0.5) * cw, cy = (CGFloat(y) + 0.5) * ch
                    NSBezierPath(ovalIn: NSRect(x: cx - r, y: cy - r, width: 2 * r, height: 2 * r)).fill()
                }
            }
            return true
        }
    }
}
