import AppKit
import Darwin

// A diagnostic frontend for the same native firmware probe; no simulated LCD text.
final class LCDView: NSView {
    var bytes = Array(repeating: 32, count: 32)
    var glyphs = Array(repeating: 0, count: 64)
    override var isFlipped: Bool { true }
    override func draw(_ dirtyRect: NSRect) {
        NSColor(calibratedRed: 0.11, green: 0.19, blue: 0.13, alpha: 1).setFill()
        bounds.fill()
        let ink = NSColor(calibratedRed: 0.65, green: 0.91, blue: 0.40, alpha: 1)
        for row in 0..<2 { for col in 0..<16 {
            let code = bytes[row * 16 + col]
            let x = CGFloat(col) * 36 + 24, y = CGFloat(row) * 58 + 22
            if code < 16 {
                ink.setFill()
                for gy in 0..<8 { for gx in 0..<5 {
                    if glyphs[(code % 8) * 8 + gy] & (1 << (4-gx)) != 0 {
                        NSRect(x: x + CGFloat(gx)*5, y: y + CGFloat(gy)*5, width: 4, height: 4).fill()
                    }
                }}
            } else {
                let text = String(UnicodeScalar(code) ?? "?")
                text.draw(at: NSPoint(x: x, y: y), withAttributes: [.font: NSFont.monospacedSystemFont(ofSize: 36, weight: .medium), .foregroundColor: ink])
            }
        }}
    }
}

final class Harness: NSObject, NSApplicationDelegate {
    let root: String
    let args = CommandLine.arguments
    let traceWindow = NSWindow(contentRect: NSRect(x: 40, y: 110, width: 830, height: 610), styleMask: [.titled, .closable, .miniaturizable, .resizable], backing: .buffered, defer: false)
    let lcdWindow = NSWindow(contentRect: NSRect(x: 890, y: 310, width: 640, height: 375), styleMask: [.titled, .closable, .miniaturizable], backing: .buffered, defer: false)
    let trace = NSTextView()
    let lcd = LCDView(frame: NSRect(x: 8, y: 145, width: 624, height: 148))
    let status = NSTextField(labelWithString: "Ready")
    let counters = NSTextField(labelWithString: "Waiting for firmware")
    let panelButton = NSButton(title: "Multi/Perf", target: nil, action: nil)
    var controls: Pipe?
    var machineReady = false
    var pendingMode: String?
    var closing = false
    var process: Process?
    var buffer = Data()
    var frames = [[String: Any]]()
    var timer: Timer?
    var raw = ""
    var endMessage = "Ready"
    init(root: String) { self.root = root; super.init() }
    func option(_ name: String) -> String? {
        guard let i = args.firstIndex(of: name), i+1 < args.count else { return nil }
        return args[i+1]
    }
    func applicationDidFinishLaunching(_ notification: Notification) {
        NSApp.setActivationPolicy(.regular)
        let menu = NSMenu(); let item = NSMenuItem(); menu.addItem(item)
        let submenu = NSMenu(); submenu.addItem(withTitle: "Quit D-20 Harness", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q"); item.submenu = submenu; NSApp.mainMenu = menu
        traceWindow.title = "D-20 • Firmware boot trace"
        lcdWindow.title = "D-20 • Firmware LCD"
        let content = traceWindow.contentView!
        let run = NSButton(title: "Boot / Reset", target: self, action: #selector(boot))
        run.frame = NSRect(x: 12, y: 568, width: 125, height: 30); run.autoresizingMask = [.minYMargin]; content.addSubview(run)
        let replay = NSButton(title: "Replay LCD", target: self, action: #selector(replayLCD))
        replay.frame = NSRect(x: 145, y: 568, width: 125, height: 30); replay.autoresizingMask = [.minYMargin]; content.addSubview(replay)
        panelButton.target = self; panelButton.action = #selector(testPanel); panelButton.isEnabled = false
        panelButton.frame = NSRect(x: 280, y: 568, width: 155, height: 30); panelButton.autoresizingMask = [.minYMargin]; content.addSubview(panelButton)
        let warm = NSButton(title: "Warm Boot", target: self, action: #selector(warmBoot))
        warm.frame = NSRect(x: 445, y: 568, width: 125, height: 30); warm.autoresizingMask = [.minYMargin]; content.addSubview(warm)
        status.frame = NSRect(x: 14, y: 514, width: 800, height: 46); status.maximumNumberOfLines = 2; status.autoresizingMask = [.width, .minYMargin]; content.addSubview(status)
        let scroll = NSScrollView(frame: NSRect(x: 12, y: 12, width: 806, height: 495)); scroll.hasVerticalScroller = true; scroll.autoresizingMask = [.width, .height]
        trace.frame = NSRect(x: 0, y: 0, width: 806, height: 495); trace.isVerticallyResizable = true; trace.autoresizingMask = [.width]; trace.textContainer?.widthTracksTextView = true
        trace.isEditable = false; trace.drawsBackground = true
        trace.backgroundColor = NSColor(calibratedWhite: 0.07, alpha: 1)
        trace.textColor = NSColor(calibratedWhite: 0.92, alpha: 1)
        trace.textContainerInset = NSSize(width: 10, height: 10)
        trace.font = .monospacedSystemFont(ofSize: 14, weight: .regular); scroll.documentView = trace; content.addSubview(scroll)
        let title = NSTextField(labelWithString: "ROLAND D-20  /  DEVELOPMENT MONITOR")
        title.frame = NSRect(x: 20, y: 325, width: 600, height: 24); title.font = .systemFont(ofSize: 18, weight: .semibold)
        lcdWindow.contentView!.addSubview(title); lcdWindow.contentView!.addSubview(lcd)
        counters.frame = NSRect(x: 20, y: 12, width: 605, height: 124); counters.maximumNumberOfLines = 0; counters.font = .monospacedSystemFont(ofSize: 12, weight: .regular); lcdWindow.contentView!.addSubview(counters)
        traceWindow.makeKeyAndOrderFront(nil); lcdWindow.orderFront(nil); NSApp.activate(ignoringOtherApps: true)
        if let capture = option("--smoke-test") {
            do { for line in try String(contentsOfFile: capture, encoding: .utf8).components(separatedBy: "\n") where !line.isEmpty { consume(line) } }
            catch { append("Capture error: \(error)") }
            DispatchQueue.main.asyncAfter(deadline: .now()+0.3) { self.snapshot(); self.writeStatus(); NSApp.terminate(nil) }
        } else { boot() }
    }
    func append(_ line: String) {
        trace.textStorage?.append(NSAttributedString(string: line + "\n", attributes: [.font: NSFont.monospacedSystemFont(ofSize: 14, weight: .regular), .foregroundColor: NSColor(calibratedWhite: 0.92, alpha: 1)]))
        trace.scrollToEndOfDocument(nil)
    }
    func consume(_ line: String) {
        guard let data = line.data(using: .utf8), let event = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any], let kind = event["type"] as? String else { append(line); return }
        if kind == "state" { frames.append(event); show(event) }
        else if kind == "event" { append(String(format: "[%@] PC %04X  %@", event["board"] as? String ?? "?", event["pc"] as? Int ?? 0, event["message"] as? String ?? "")) }
        else if kind == "ready" {
            machineReady = pendingMode == nil && !closing; panelButton.isEnabled = machineReady
            endMessage = event["message"] as? String ?? "Ready"
            status.stringValue = endMessage; saveCapture(); writeStatus()
        }
        else if kind == "end" { endMessage = event["message"] as? String ?? "Capture complete"; status.stringValue = endMessage; append(endMessage) }
    }
    func show(_ state: [String: Any]) {
        if let bytes = state["lcd"] as? [Int], bytes.count == 32 { lcd.bytes = bytes }
        if let glyphs = state["glyphs"] as? [Int], glyphs.count == 64 { lcd.glyphs = glyphs }
        lcd.needsDisplay = true
        counters.stringValue = String(format: "t = %d ms   A/B PC %04X   C PC %04X   bank %02X\nSerial A/B → C: %d bytes   C → A/B: %d bytes\nInstructions: A/B %d   C %d", state["time_ms"] as? Int ?? 0, state["ab_pc"] as? Int ?? 0, state["c_pc"] as? Int ?? 0, state["bank"] as? Int ?? 0, state["ab_to_c"] as? Int ?? 0, state["c_to_ab"] as? Int ?? 0, state["ab_instructions"] as? Int ?? 0, state["c_instructions"] as? Int ?? 0)
        counters.stringValue += "\nTimer 0: \(state["timer_overflows"] as? Int ?? 0) overflows / \(state["timer_irqs"] as? Int ?? 0) IRQs"
        counters.stringValue += "\nCSI/O: \(state["csio_irqs"] as? Int ?? 0) IRQs   LCD DMA: \(state["lcd_dma_bytes"] as? Int ?? 0) bytes"
        counters.stringValue += "\nA/B Timer1: \(state["ab_timer_overflows"] as? Int ?? 0) overflows / \(state["ab_timer_handlers"] as? Int ?? 0) handlers"
        counters.stringValue += "\nBattery ADC: \(state["battery_adc"] as? Int ?? 0)   Factory init: \(state["factory_initializations"] as? Int ?? 0)"
        counters.stringValue += "\nMIDI OUT (internal sink): \(state["midi_tx_bytes"] as? Int ?? 0) bytes"
    }
    @objc func boot() { start(mode: "cold") }
    @objc func testPanel() {
        guard machineReady, process != nil else { return }
        machineReady = false; panelButton.isEnabled = false; timer?.invalidate()
        status.stringValue = "Pressing Multi/Perf on the current machine…"
        send("tap")
    }
    func send(_ command: String) {
        do { try controls?.fileHandleForWriting.write(contentsOf: Data((command + "\n").utf8)) }
        catch { status.stringValue = "Control failed: \(error)" }
    }
    func saveCapture() { try? raw.write(toFile: root + "/build/last-boot.jsonl", atomically: true, encoding: .utf8) }
    @objc func warmBoot() { start(mode: "warm") }
    func start(mode: String) {
        guard process == nil else { pendingMode = mode; panelButton.isEnabled = false; send("quit"); return }
        machineReady = false; panelButton.isEnabled = false
        timer?.invalidate(); frames.removeAll(); raw = ""; buffer.removeAll(); trace.string = ""; endMessage = "Running original reset vectors…"; status.stringValue = endMessage
        lcd.bytes = Array(repeating: 32, count: 32); lcd.glyphs = Array(repeating: 0, count: 64); lcd.needsDisplay = true
        let task = Process(); task.executableURL = URL(fileURLWithPath: "/usr/bin/env"); task.currentDirectoryURL = URL(fileURLWithPath: root)
        let home = FileManager.default.homeDirectoryForCurrentUser.path
        task.arguments = ["python3", "-m", "tools.probe", "--firmware-dir", option("--firmware-dir") ?? home + "/Downloads/Roland D-20 firmware new mainboard 1.12(1.11)", "--wave-dir", option("--wave-dir") ?? home + "/Downloads/Roland D-20 ROMS (w-o control)", "--runner", "build/mainboard-probe", "--reset-runner", "build/reset-probe", "--events", "--interactive"]
        if mode == "warm" { task.arguments?.append("--warm") }
        let input = Pipe(); controls = input; task.standardInput = input
        let pipe = Pipe(); task.standardOutput = pipe; task.standardError = pipe; process = task
        // Read on a worker queue, process complete lines and EOF in order on main.
        DispatchQueue.global().async {
            do {
                try task.run()
                while true {
                    let chunk = pipe.fileHandleForReading.availableData
                    if chunk.isEmpty { break }
                    DispatchQueue.main.async { self.receive(chunk) }
                }
                task.waitUntilExit()
                DispatchQueue.main.async {
                    if !self.buffer.isEmpty { self.consume(String(decoding: self.buffer, as: UTF8.self)); self.buffer.removeAll() }
                    self.process = nil; self.controls = nil; self.machineReady = false; self.panelButton.isEnabled = false
                    if task.terminationStatus != 0 { self.endMessage = "Probe failed (exit \(task.terminationStatus)); see trace."; self.status.stringValue = self.endMessage }
                    self.saveCapture(); self.writeStatus()
                    if let next = self.pendingMode, !self.closing { self.pendingMode = nil; self.start(mode: next) }
                }
            } catch { DispatchQueue.main.async { self.process = nil; self.status.stringValue = "Launch failed: \(error)"; self.append("\(error)"); self.writeStatus() } }
        }
    }
    func receive(_ chunk: Data) {
        raw += String(decoding: chunk, as: UTF8.self); buffer.append(chunk)
        while let index = buffer.firstIndex(of: 10) {
            consume(String(decoding: buffer[..<index], as: UTF8.self)); buffer.removeSubrange(...index)
        }
    }
    @objc func replayLCD() {
        guard machineReady, !frames.isEmpty else { return }
        timer?.invalidate(); panelButton.isEnabled = false; var index = 0; status.stringValue = "Replaying captured firmware LCD states…"
        timer = Timer.scheduledTimer(withTimeInterval: 0.04, repeats: true) { timer in
            self.show(self.frames[index]); index += 1
            if index == self.frames.count { timer.invalidate(); self.status.stringValue = self.endMessage; self.panelButton.isEnabled = self.machineReady }
        }
    }
    func writeStatus() {
        let object: [String: Any] = ["trace_visible": traceWindow.isVisible, "lcd_visible": lcdWindow.isVisible, "frames": frames.count, "machine_ready": machineReady, "status": endMessage, "lcd": lcd.bytes, "last_state": frames.last ?? [:]]
        if let data = try? JSONSerialization.data(withJSONObject: object, options: [.prettyPrinted, .sortedKeys]) { try? data.write(to: URL(fileURLWithPath: root + "/build/harness-status.json")) }
    }
    func snapshot() {
        for (name, window) in [("lcd", lcdWindow), ("trace", traceWindow)] {
            guard let view = window.contentView, let rep = view.bitmapImageRepForCachingDisplay(in: view.bounds) else { continue }
            view.cacheDisplay(in: view.bounds, to: rep)
            try? rep.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: root + "/build/harness-smoke-\(name).png"))
        }
    }
    func applicationWillTerminate(_ notification: Notification) { closing = true; timer?.invalidate(); if process?.isRunning == true { process?.terminate() } }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
}
let arguments = CommandLine.arguments
let repo: String
if let i = arguments.firstIndex(of: "--repo"), i+1 < arguments.count { repo = arguments[i+1] }
else { repo = Bundle.main.bundleURL.deletingLastPathComponent().deletingLastPathComponent().path }
signal(SIGPIPE, SIG_IGN)
let app = NSApplication.shared
let delegate = Harness(root: repo)
NSApplication.shared.delegate = delegate
NSApplication.shared.run()
