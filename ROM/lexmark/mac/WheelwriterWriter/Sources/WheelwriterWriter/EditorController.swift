// EditorController.swift - the document window: editor, toolbar, files and
// printing.
import AppKit
import UniformTypeIdentifiers

final class EditorController: NSObject, NSTextViewDelegate, NSTextStorageDelegate, NSWindowDelegate {
    let window: NSWindow
    let textView: NSTextView
    private let wheelPopup = NSPopUpButton(frame: .zero, pullsDown: false)
    private let boldButton = NSButton(title: "B", target: nil, action: nil)
    private let underlineButton = NSButton(title: "U", target: nil, action: nil)
    private let status = NSTextField(labelWithString: "")
    private let keysControl = NSSegmentedControl(labels: ["Off", "Full", "Half"], trackingMode: .selectOne,
                                                 target: nil, action: nil)
    private let keys = KeyListener()
    private var keysMode: KeyListener.Mode?

    private var style = Style(wheel: .prestigeElite12)
    private let margin: CGFloat = 48
    private var textWidthInches = defaultTextWidthInches
    private var fileURL: URL?
    private var normalizing = false
    private var printing = false
    private var dirty = false { didSet { window.isDocumentEdited = dirty } }

    static let docType = UTType(filenameExtension: "wwdoc") ?? .data

    override init() {
        let margin: CGFloat = 48
        let width = defaultTextWidthInches * pointsPerInch

        // TextKit 1 stack, so the layout manager is the one we read when printing.
        let storage = NSTextStorage()
        let layout = NSLayoutManager()
        storage.addLayoutManager(layout)
        let container = NSTextContainer(size: NSSize(width: width, height: .greatestFiniteMagnitude))
        container.lineFragmentPadding = 0
        container.widthTracksTextView = false
        layout.addTextContainer(container)

        let tv = NSTextView(frame: NSRect(x: 0, y: 0, width: width + 2 * margin, height: 900), textContainer: container)
        tv.textContainerInset = NSSize(width: margin, height: margin)
        tv.isVerticallyResizable = true
        tv.isHorizontallyResizable = false
        tv.minSize = NSSize(width: width + 2 * margin, height: 0)
        tv.maxSize = NSSize(width: width + 2 * margin, height: .greatestFiniteMagnitude)
        tv.autoresizingMask = []
        tv.isRichText = true
        tv.importsGraphics = true
        tv.allowsUndo = true
        tv.usesFindBar = true
        tv.isIncrementalSearchingEnabled = true
        tv.isAutomaticQuoteSubstitutionEnabled = false
        tv.isAutomaticDashSubstitutionEnabled = false
        tv.isAutomaticTextReplacementEnabled = false
        tv.isAutomaticSpellingCorrectionEnabled = false
        tv.backgroundColor = .white
        tv.insertionPointColor = .black
        textView = tv

        let scroll = NSScrollView()
        scroll.hasVerticalScroller = true
        scroll.hasHorizontalScroller = true
        scroll.drawsBackground = true
        scroll.backgroundColor = NSColor(white: 0.85, alpha: 1)
        scroll.documentView = tv
        scroll.translatesAutoresizingMaskIntoConstraints = false

        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: width + 2 * margin + 24, height: 820),
                          styleMask: [.titled, .closable, .miniaturizable, .resizable],
                          backing: .buffered, defer: false)
        super.init()

        tv.delegate = self
        storage.delegate = self
        tv.typingAttributes = style.typingAttributes

        // Toolbar row.
        wheelPopup.addItems(withTitles: Wheel.allCases.map(\.rawValue))
        wheelPopup.target = self
        wheelPopup.action = #selector(wheelChosen(_:))
        boldButton.setButtonType(.pushOnPushOff)
        boldButton.font = NSFont.boldSystemFont(ofSize: 13)
        boldButton.target = self
        boldButton.action = #selector(toggleBold(_:))
        underlineButton.setButtonType(.pushOnPushOff)
        underlineButton.attributedTitle = NSAttributedString(string: "U", attributes: [
            .underlineStyle: NSUnderlineStyle.single.rawValue, .font: NSFont.systemFont(ofSize: 13)])
        underlineButton.target = self
        underlineButton.action = #selector(toggleUnderline(_:))
        let imageButton = NSButton(title: "Insert Image…", target: self, action: #selector(insertImage(_:)))
        let printButton = NSButton(title: "Print on Wheelwriter…", target: self, action: #selector(printDocument(_:)))
        status.textColor = .secondaryLabelColor
        keysControl.selectedSegment = 0
        keysControl.target = self
        keysControl.action = #selector(keysModeChosen(_:))
        keysControl.toolTip = "Type on the Wheelwriter into this document. Full: the typewriter also types. Half: it stays silent."
        let keysLabel = NSTextField(labelWithString: "Typewriter keys:")
        let bar = NSStackView(views: [wheelPopup, boldButton, underlineButton, imageButton,
                                      keysLabel, keysControl, status, printButton])
        bar.orientation = .horizontal
        bar.spacing = 8
        bar.setHuggingPriority(.defaultLow, for: .horizontal)
        status.setContentHuggingPriority(.defaultLow, for: .horizontal)
        bar.edgeInsets = NSEdgeInsets(top: 6, left: 10, bottom: 6, right: 10)
        bar.translatesAutoresizingMaskIntoConstraints = false

        let content = NSView()
        content.addSubview(bar)
        content.addSubview(scroll)
        NSLayoutConstraint.activate([
            bar.topAnchor.constraint(equalTo: content.topAnchor),
            bar.leadingAnchor.constraint(equalTo: content.leadingAnchor),
            bar.trailingAnchor.constraint(equalTo: content.trailingAnchor),
            scroll.topAnchor.constraint(equalTo: bar.bottomAnchor),
            scroll.leadingAnchor.constraint(equalTo: content.leadingAnchor),
            scroll.trailingAnchor.constraint(equalTo: content.trailingAnchor),
            scroll.bottomAnchor.constraint(equalTo: content.bottomAnchor),
        ])
        window.contentView = content
        window.delegate = self
        window.minSize = NSSize(width: 520, height: 300)
        updateTitle()
        refreshControls()

        keys.onKey = { [weak self] key in self?.typewriterKey(key) }
        keys.onStatus = { [weak self] s in self?.status.stringValue = s }
    }

    // MARK: Typing on the typewriter

    @objc func keysModeChosen(_ sender: Any?) {
        switch keysControl.selectedSegment {
        case 1: keysMode = .full
        case 2: keysMode = .half
        default: keysMode = nil
        }
        if let m = keysMode { keys.start(m) } else { keys.stop(); status.stringValue = "" }
    }

    /// Stop listening (the board goes back to full duplex). Called on quit.
    func stopTypewriterKeys() { keys.stop() }

    /// A key typed on the typewriter, inserted at the cursor in the current style.
    private func typewriterKey(_ key: TypewriterKey) {
        switch key {
        case .text(let s):
            let attrs = Style(attributes: textView.typingAttributes).map(\.typingAttributes) ?? style.typingAttributes
            textView.insertText(NSAttributedString(string: s, attributes: attrs),
                                replacementRange: textView.selectedRange())
        case .deleteBackward: textView.deleteBackward(nil)
        case .left: textView.moveLeft(nil)
        case .right: textView.moveRight(nil)
        case .up: textView.moveUp(nil)
        case .down: textView.moveDown(nil)
        }
        textView.scrollRangeToVisible(textView.selectedRange())
    }

    // MARK: Styles

    private func styleAtSelection() -> Style {
        let r = textView.selectedRange()
        if r.length > 0, r.location < textView.textStorage!.length,
           let s = Style(attributes: textView.textStorage!.attributes(at: r.location, effectiveRange: nil)) {
            return s
        }
        return Style(attributes: textView.typingAttributes) ?? style
    }

    private func refreshControls() {
        let s = styleAtSelection()
        wheelPopup.selectItem(withTitle: s.wheel.rawValue)
        boldButton.state = s.bold ? .on : .off
        underlineButton.state = s.underline ? .on : .off
    }

    /// Apply a style change to the selection, or to what is typed next.
    private func restyle(_ change: (inout Style) -> Void) {
        let ts = textView.textStorage!
        let ranges = textView.selectedRanges.map(\.rangeValue).filter { $0.length > 0 }
        if ranges.isEmpty {
            var s = Style(attributes: textView.typingAttributes) ?? style
            change(&s)
            style = s
            textView.typingAttributes = s.typingAttributes
        } else {
            for r in ranges where textView.shouldChangeText(in: r, replacementString: nil) {
                ts.beginEditing()
                ts.enumerateAttributes(in: r) { a, sub, _ in
                    var s = Style(attributes: a) ?? style
                    change(&s)
                    ts.addAttributes(s.attributes, range: sub)
                }
                ts.endEditing()
                textView.didChangeText()
            }
            var s = styleAtSelection()
            change(&s)
            style = s
        }
        refreshControls()
    }

    @objc func wheelChosen(_ sender: Any?) {
        guard let title = wheelPopup.titleOfSelectedItem, let w = Wheel(rawValue: title) else { return }
        restyle { $0.wheel = w }
    }

    @objc func setWheel(_ sender: NSMenuItem) {
        guard let w = Wheel(rawValue: sender.title) else { return }
        restyle { $0.wheel = w }
    }

    @objc func toggleBold(_ sender: Any?) {
        let on = !styleAtSelection().bold
        restyle { $0.bold = on }
    }

    @objc func toggleUnderline(_ sender: Any?) {
        let on = !styleAtSelection().underline
        restyle { $0.underline = on }
    }

    // MARK: Keeping the text in typewriter styles

    func textStorage(_ ts: NSTextStorage, didProcessEditing mask: NSTextStorageEditActions,
                     range: NSRange, changeInLength delta: Int) {
        guard mask.contains(.editedCharacters), !normalizing else { return }
        normalize(ts, around: range)
    }

    /// Pasted or loaded text gets a typewriter style; pasted pictures become
    /// dot images; paragraphs with an image may grow taller than one line.
    private func normalize(_ ts: NSTextStorage, around range: NSRange) {
        normalizing = true
        defer { normalizing = false }
        let text = ts.string as NSString
        let start = min(range.location, text.length)
        let end = min(NSMaxRange(range), text.length)
        let para = text.paragraphRange(for: NSRange(location: start, length: end - start))
        guard para.length > 0 else { return }
        let fallback = Style(attributes: textView.typingAttributes) ?? style
        ts.enumerateAttributes(in: para) { a, r, _ in
            if let att = a[.attachment] as? NSTextAttachment, !(att is DotImageAttachment) {
                let data = att.fileWrapper?.regularFileContents ?? att.image?.tiffRepresentation
                if let d = data, let dot = DotImageAttachment(fileData: d) {
                    ts.addAttribute(.attachment, value: dot, range: r)
                } else {
                    ts.removeAttribute(.attachment, range: r)
                }
            }
            if let s = Style(attributes: a) {
                if (a[.font] as? NSFont) != s.wheel.displayFont { ts.addAttributes(s.attributes, range: r) }
            } else {
                ts.addAttributes(fallback.attributes, range: r)
            }
        }
        text.enumerateSubstrings(in: para, options: [.byParagraphs, .substringNotRequired]) { _, _, enclosing, _ in
            let hasImage = ts.containsAttachments(in: enclosing)
            ts.addAttribute(.paragraphStyle, value: hasImage ? imageParagraphStyle : textParagraphStyle,
                            range: enclosing)
        }
    }

    // MARK: Delegates

    func textDidChange(_ notification: Notification) { dirty = true }

    func textViewDidChangeSelection(_ notification: Notification) { refreshControls() }

    func windowShouldClose(_ sender: NSWindow) -> Bool { confirmDiscard() }

    // MARK: Images

    @objc func insertImage(_ sender: Any?) {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = [.image]
        panel.message = "Each pixel prints as one period, about 1/40 inch apart."
        guard panel.runModal() == .OK, let url = panel.url else { return }
        guard let data = try? Data(contentsOf: url), let att = DotImageAttachment(fileData: data) else {
            alert("That image could not be read.", info: url.lastPathComponent); return
        }
        let widthInches = CGFloat(att.columns * dotDX) / unitsPerInchX
        if widthInches > textWidthInches {
            alert("This image is \(String(format: "%.1f", widthInches)) inches wide",
                  info: "It is wider than the \(String(format: "%.1f", textWidthInches))-inch page width and will run past the right margin. Shrink it (\(Int(textWidthInches * unitsPerInchX) / dotDX) pixels wide at most), or widen the page (Format > Page Width…).")
        }
        // On its own line, so the image paragraph can be as tall as the image.
        let r = textView.selectedRange()
        let text = textView.string as NSString
        let atLineStart = r.location == 0 || text.character(at: r.location - 1) == 10
        let piece = NSMutableAttributedString()
        if !atLineStart { piece.append(NSAttributedString(string: "\n", attributes: style.typingAttributes)) }
        let image = NSMutableAttributedString(attachment: att)
        image.addAttributes(style.attributes, range: NSRange(location: 0, length: image.length))
        piece.append(image)
        piece.append(NSAttributedString(string: "\n", attributes: style.typingAttributes))
        textView.insertText(piece, replacementRange: r)
    }

    // MARK: Page width

    /// Set the width of the typing area; text rewraps to match.
    private func applyTextWidth(_ inches: CGFloat) {
        textWidthInches = inches
        let width = inches * pointsPerInch
        textView.textContainer?.containerSize = NSSize(width: width, height: .greatestFiniteMagnitude)
        let total = width + 2 * margin
        textView.minSize = NSSize(width: total, height: 0)
        textView.maxSize = NSSize(width: total, height: .greatestFiniteMagnitude)
        textView.setFrameSize(NSSize(width: total, height: textView.frame.height))
        if window.frame.width < total + 24 {
            var f = window.frame
            f.size.width = min(total + 24, NSScreen.main?.visibleFrame.width ?? total + 24)
            window.setFrame(f, display: true)
        }
    }

    @objc func setPageWidth(_ sender: Any?) {
        let a = NSAlert()
        a.messageText = "Page Width"
        a.informativeText = "Width of the typing area, in inches (\(String(format: "%.0f", textWidthRange.lowerBound)) to \(String(format: "%.0f", textWidthRange.upperBound))). 6.5 inches fits 8.5-inch paper with 1-inch margins; that is 78 characters at 12 pitch, 65 at 10 pitch. New documents use the width you set last."
        let field = NSTextField(string: String(format: "%.2f", textWidthInches))
        field.frame = NSRect(x: 0, y: 0, width: 80, height: 24)
        a.accessoryView = field
        a.addButton(withTitle: "OK")
        a.addButton(withTitle: "Cancel")
        a.window.initialFirstResponder = field
        guard a.runModal() == .alertFirstButtonReturn else { return }
        guard let v = Double(field.stringValue.trimmingCharacters(in: .whitespaces)),
              textWidthRange.contains(CGFloat(v)) else {
            alert("Enter a width from \(String(format: "%.0f", textWidthRange.lowerBound)) to \(String(format: "%.0f", textWidthRange.upperBound)) inches.")
            return
        }
        applyTextWidth(CGFloat(v))
        defaultTextWidthInches = CGFloat(v)
        dirty = true
    }

    // MARK: Files

    private struct DocRun: Codable {
        var text: String?
        var wheel: String?
        var bold: Bool?
        var underline: Bool?
        var image: String?          // base64 of the original image file
    }
    private struct DocFile: Codable {
        var format = "wheelwriter-writer"
        var version = 1
        var runs: [DocRun]
        var textWidthInches: Double?    // absent in files from before Page Width
    }

    @objc func newDocument(_ sender: Any?) {
        guard confirmDiscard() else { return }
        applyTextWidth(defaultTextWidthInches)
        load(NSAttributedString(string: ""), url: nil)
    }

    @objc func openDocument(_ sender: Any?) {
        guard confirmDiscard() else { return }
        let panel = NSOpenPanel()
        panel.allowedContentTypes = [EditorController.docType, .plainText]
        guard panel.runModal() == .OK, let url = panel.url else { return }
        do {
            let data = try Data(contentsOf: url)
            if url.pathExtension.lowercased() == "wwdoc" {
                let doc = try JSONDecoder().decode(DocFile.self, from: data)
                let out = NSMutableAttributedString()
                for run in doc.runs {
                    if let b64 = run.image, let d = Data(base64Encoded: b64), let att = DotImageAttachment(fileData: d) {
                        let s = NSMutableAttributedString(attachment: att)
                        s.addAttributes(style.attributes, range: NSRange(location: 0, length: s.length))
                        out.append(s)
                    } else if let t = run.text {
                        let s = Style(wheel: Wheel(rawValue: run.wheel ?? "") ?? .prestigeElite12,
                                      bold: run.bold ?? false, underline: run.underline ?? false)
                        out.append(NSAttributedString(string: t, attributes: s.attributes))
                    }
                }
                applyTextWidth(doc.textWidthInches.map { CGFloat($0) } ?? 6.5)
                load(out, url: url)
            } else {
                let t = String(decoding: data, as: UTF8.self)
                load(NSAttributedString(string: t, attributes: style.attributes), url: nil)
            }
        } catch {
            alert("Could not open \(url.lastPathComponent).", info: error.localizedDescription)
        }
    }

    private func load(_ s: NSAttributedString, url: URL?) {
        let ts = textView.textStorage!
        normalizing = true
        ts.setAttributedString(s)
        normalizing = false
        normalize(ts, around: NSRange(location: 0, length: ts.length))
        textView.undoManager?.removeAllActions()
        textView.setSelectedRange(NSRange(location: 0, length: 0))
        fileURL = url
        dirty = false
        updateTitle()
        refreshControls()
    }

    @objc func saveDocument(_ sender: Any?) {
        if let url = fileURL { write(to: url) } else { saveDocumentAs(sender) }
    }

    @objc func saveDocumentAs(_ sender: Any?) {
        let panel = NSSavePanel()
        panel.allowedContentTypes = [EditorController.docType]
        panel.nameFieldStringValue = fileURL?.lastPathComponent ?? "Untitled.wwdoc"
        guard panel.runModal() == .OK, var url = panel.url else { return }
        if url.pathExtension.lowercased() != "wwdoc" { url.appendPathExtension("wwdoc") }
        write(to: url)
    }

    @discardableResult
    private func write(to url: URL) -> Bool {
        let ts = textView.textStorage!
        var runs: [DocRun] = []
        ts.enumerateAttributes(in: NSRange(location: 0, length: ts.length)) { a, r, _ in
            if let att = a[.attachment] as? DotImageAttachment {
                runs.append(DocRun(image: att.fileData.base64EncodedString()))
            } else {
                let s = Style(attributes: a) ?? style
                runs.append(DocRun(text: (ts.string as NSString).substring(with: r), wheel: s.wheel.rawValue,
                                   bold: s.bold, underline: s.underline))
            }
        }
        do {
            let enc = JSONEncoder()
            enc.outputFormatting = [.prettyPrinted]
            try enc.encode(DocFile(runs: runs, textWidthInches: Double(textWidthInches)))
                .write(to: url, options: .atomic)
            fileURL = url
            dirty = false
            updateTitle()
            return true
        } catch {
            alert("Could not save.", info: error.localizedDescription)
            return false
        }
    }

    func confirmDiscard() -> Bool {
        guard dirty else { return true }
        let a = NSAlert()
        a.messageText = "Save changes to \(fileURL?.lastPathComponent ?? "Untitled")?"
        a.addButton(withTitle: "Save")
        a.addButton(withTitle: "Cancel")
        a.addButton(withTitle: "Don't Save")
        switch a.runModal() {
        case .alertFirstButtonReturn:
            saveDocument(nil)
            return !dirty
        case .alertThirdButtonReturn:
            return true
        default:
            return false
        }
    }

    private func updateTitle() {
        window.title = fileURL?.deletingPathExtension().lastPathComponent ?? "Untitled"
        window.representedURL = fileURL
    }

    // MARK: Printing

    private var installedWheel: Wheel {
        get { Wheel(rawValue: UserDefaults.standard.string(forKey: "installedWheel") ?? "") ?? .prestigeElite12 }
        set { UserDefaults.standard.set(newValue.rawValue, forKey: "installedWheel") }
    }

    private var linesPerPage: Int {
        get { let n = UserDefaults.standard.integer(forKey: "linesPerPage"); return n > 0 ? n : 54 }
        set { UserDefaults.standard.set(newValue, forKey: "linesPerPage") }
    }

    @objc func printDocument(_ sender: Any?) {
        guard !printing else { return }
        let strikes = TypewriterLayout.strikes(in: textView, defaultWheel: style.wheel)
        guard !strikes.isEmpty else { alert("There is nothing to print."); return }

        // Confirm the wheel that is on the typewriter, and the page length.
        let a = NSAlert()
        a.messageText = "Print on the Wheelwriter"
        a.informativeText = "Put the paper in with the first line at the printing point. Printing starts on that line."
        let wheelBox = NSPopUpButton(frame: NSRect(x: 0, y: 30, width: 260, height: 26), pullsDown: false)
        wheelBox.addItems(withTitles: Wheel.allCases.map(\.rawValue))
        wheelBox.selectItem(withTitle: installedWheel.rawValue)
        let wheelLabel = NSTextField(labelWithString: "Printwheel on the typewriter now:")
        wheelLabel.frame = NSRect(x: 0, y: 58, width: 260, height: 18)
        let linesLabel = NSTextField(labelWithString: "Lines per sheet:")
        linesLabel.frame = NSRect(x: 0, y: 4, width: 110, height: 18)
        let linesField = NSTextField(string: String(linesPerPage))
        linesField.frame = NSRect(x: 112, y: 0, width: 60, height: 24)
        let box = NSView(frame: NSRect(x: 0, y: 0, width: 260, height: 78))
        [wheelLabel, wheelBox, linesLabel, linesField].forEach { box.addSubview($0) }
        a.accessoryView = box
        a.addButton(withTitle: "Print")
        a.addButton(withTitle: "Cancel")
        guard a.runModal() == .alertFirstButtonReturn else { return }
        if let w = Wheel(rawValue: wheelBox.titleOfSelectedItem ?? "") { installedWheel = w }
        if let n = Int(linesField.stringValue), n > 0 { linesPerPage = n }

        let plan = makePlan(strikes: strikes, installedWheel: installedWheel.rawValue,
                            pageUnits: linesPerPage * lineUnits)
        // The key listener and the printer share the board's port.
        let resumeKeys = keysMode
        keys.stop()
        guard let port = Board.findPort() else {
            alert(BoardError.noPort.localizedDescription)
            if let m = resumeKeys { keys.start(m) }
            return
        }

        // Progress sheet.
        let sheet = NSPanel(contentRect: NSRect(x: 0, y: 0, width: 360, height: 110),
                            styleMask: [.titled], backing: .buffered, defer: false)
        let label = NSTextField(labelWithString: "Printing…")
        label.frame = NSRect(x: 20, y: 72, width: 320, height: 18)
        let bar = NSProgressIndicator(frame: NSRect(x: 20, y: 46, width: 320, height: 20))
        bar.isIndeterminate = false
        bar.minValue = 0
        bar.maxValue = Double(max(plan.totalCalls, 1))
        let cancelBox = CancelFlag()
        let cancel = NSButton(title: "Cancel", target: cancelBox, action: #selector(CancelFlag.cancel(_:)))
        cancel.frame = NSRect(x: 260, y: 8, width: 80, height: 30)
        [label, bar, cancel].forEach { sheet.contentView?.addSubview($0) }
        window.beginSheet(sheet)
        printing = true
        status.stringValue = ""

        let runner = PrintRunner()
        runner.isCancelled = { cancelBox.isSet }
        runner.progress = { done, total in
            DispatchQueue.main.async {
                bar.doubleValue = Double(done)
                label.stringValue = "Printing… \(done * 100 / max(total, 1))%"
            }
        }
        runner.askWheel = { [weak self] wheel in
            DispatchQueue.main.sync {
                let q = NSAlert()
                q.messageText = "Change the printwheel to \(wheel)"
                q.informativeText = "Fit the \(wheel) wheel, then click Continue. Printing goes back over the same lines."
                q.addButton(withTitle: "Continue")
                q.addButton(withTitle: "Cancel Printing")
                let ok = q.runModal() == .alertFirstButtonReturn
                if ok, let w = Wheel(rawValue: wheel) { self?.installedWheel = w }
                return ok
            }
        }
        runner.askSheet = { n in
            DispatchQueue.main.sync {
                let q = NSAlert()
                q.messageText = "Put in sheet \(n)"
                q.informativeText = "Line the paper up with the first line at the printing point, then click Continue."
                q.addButton(withTitle: "Continue")
                q.addButton(withTitle: "Cancel Printing")
                return q.runModal() == .alertFirstButtonReturn
            }
        }

        DispatchQueue.global(qos: .userInitiated).async {
            var failure: Error?
            do {
                let board = try Board(path: port)
                try runner.run(plan, on: board)
            } catch {
                failure = error
            }
            // The editor lives as long as the app, so a strong capture is fine.
            DispatchQueue.main.async {
                self.window.endSheet(sheet)
                self.printing = false
                if let m = resumeKeys { self.keys.start(m) }
                if let e = failure {
                    if case BoardError.cancelled = e { self.status.stringValue = "Printing cancelled" }
                    else { self.alert("Printing stopped.", info: e.localizedDescription) }
                } else {
                    self.status.stringValue = "Printed \(strikes.count) strikes"
                }
            }
        }
    }

    // MARK: Helpers

    private func alert(_ message: String, info: String = "") {
        let a = NSAlert()
        a.messageText = message
        a.informativeText = info
        a.runModal()
    }
}

/// Set from the progress sheet's Cancel button; read from the print thread.
final class CancelFlag: NSObject {
    private let lock = NSLock()
    private var value = false
    var isSet: Bool { lock.lock(); defer { lock.unlock() }; return value }
    @objc func cancel(_ sender: Any?) { lock.lock(); value = true; lock.unlock() }
}
