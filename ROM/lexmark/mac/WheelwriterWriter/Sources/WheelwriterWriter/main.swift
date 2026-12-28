// main.swift - application start-up and menus.
import AppKit

final class AppDelegate: NSObject, NSApplicationDelegate {
    var editor: EditorController!

    func applicationDidFinishLaunching(_ notification: Notification) {
        FontLoader.registerBundledFonts()
        // The built app carries its icon in the bundle; under `swift run`,
        // use AppIcon.png from the package folder.
        if Bundle.main.object(forInfoDictionaryKey: "CFBundleIconFile") == nil,
           let icon = NSImage(contentsOfFile: FileManager.default.currentDirectoryPath + "/AppIcon.png") {
            NSApp.applicationIconImage = icon
        }
        editor = EditorController()
        NSApp.mainMenu = buildMenu()
        editor.window.center()
        editor.window.makeKeyAndOrderFront(nil)
        editor.window.makeFirstResponder(editor.textView)
        NSApp.activate(ignoringOtherApps: true)
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }

    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        editor.confirmDiscard() ? .terminateNow : .terminateCancel
    }

    func applicationWillTerminate(_ notification: Notification) {
        editor.stopTypewriterKeys()      // leaves the typewriter in full duplex
    }

    private func item(_ title: String, _ action: Selector?, _ key: String = "",
                      _ mods: NSEvent.ModifierFlags = .command, target: AnyObject? = nil) -> NSMenuItem {
        let i = NSMenuItem(title: title, action: action, keyEquivalent: key)
        i.keyEquivalentModifierMask = mods
        i.target = target
        return i
    }

    private func buildMenu() -> NSMenu {
        let main = NSMenu()
        let e = editor!

        let app = NSMenu(title: "Wheelwriter Writer")
        app.addItem(item("About Wheelwriter Writer", #selector(NSApplication.orderFrontStandardAboutPanel(_:))))
        app.addItem(.separator())
        app.addItem(item("Hide Wheelwriter Writer", #selector(NSApplication.hide(_:)), "h"))
        app.addItem(item("Quit Wheelwriter Writer", #selector(NSApplication.terminate(_:)), "q"))

        let file = NSMenu(title: "File")
        file.addItem(item("New", #selector(EditorController.newDocument(_:)), "n", target: e))
        file.addItem(item("Open…", #selector(EditorController.openDocument(_:)), "o", target: e))
        file.addItem(.separator())
        file.addItem(item("Close", #selector(NSWindow.performClose(_:)), "w"))
        file.addItem(item("Save", #selector(EditorController.saveDocument(_:)), "s", target: e))
        file.addItem(item("Save As…", #selector(EditorController.saveDocumentAs(_:)), "s", [.command, .shift], target: e))
        file.addItem(.separator())
        file.addItem(item("Print on Wheelwriter…", #selector(EditorController.printDocument(_:)), "p", target: e))

        let edit = NSMenu(title: "Edit")
        edit.addItem(item("Undo", Selector(("undo:")), "z"))
        edit.addItem(item("Redo", Selector(("redo:")), "z", [.command, .shift]))
        edit.addItem(.separator())
        edit.addItem(item("Cut", #selector(NSText.cut(_:)), "x"))
        edit.addItem(item("Copy", #selector(NSText.copy(_:)), "c"))
        edit.addItem(item("Paste", #selector(NSText.paste(_:)), "v"))
        edit.addItem(item("Select All", #selector(NSText.selectAll(_:)), "a"))
        edit.addItem(.separator())
        let find = item("Find…", #selector(NSTextView.performFindPanelAction(_:)), "f")
        find.tag = Int(NSTextFinder.Action.showFindInterface.rawValue)
        edit.addItem(find)
        let next = item("Find Next", #selector(NSTextView.performFindPanelAction(_:)), "g")
        next.tag = Int(NSTextFinder.Action.nextMatch.rawValue)
        edit.addItem(next)

        let format = NSMenu(title: "Format")
        let wheels = NSMenu(title: "Printwheel")
        for w in Wheel.allCases {
            wheels.addItem(item(w.rawValue, #selector(EditorController.setWheel(_:)), target: e))
        }
        let wheelsItem = NSMenuItem(title: "Printwheel", action: nil, keyEquivalent: "")
        wheelsItem.submenu = wheels
        format.addItem(wheelsItem)
        format.addItem(item("Bold", #selector(EditorController.toggleBold(_:)), "b", target: e))
        format.addItem(item("Underline", #selector(EditorController.toggleUnderline(_:)), "u", target: e))
        format.addItem(.separator())
        format.addItem(item("Page Width…", #selector(EditorController.setPageWidth(_:)), target: e))
        format.addItem(.separator())
        format.addItem(item("Insert Image…", #selector(EditorController.insertImage(_:)), "i", [.command, .shift], target: e))

        let window = NSMenu(title: "Window")
        window.addItem(item("Minimize", #selector(NSWindow.performMiniaturize(_:)), "m"))
        NSApp.windowsMenu = window

        for (title, menu) in [("Wheelwriter Writer", app), ("File", file), ("Edit", edit),
                              ("Format", format), ("Window", window)] {
            let top = NSMenuItem(title: title, action: nil, keyEquivalent: "")
            top.submenu = menu
            main.addItem(top)
        }
        return main
    }
}

let app = NSApplication.shared
let delegate = AppDelegate()
app.delegate = delegate
app.setActivationPolicy(.regular)
app.run()
