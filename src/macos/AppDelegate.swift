// 권한 안내와 종료 처리의 일부는 cokactail-viewer(https://github.com/kstost/cokactail-viewer, AGPL-3.0)를 고쳐 썼다.
import AppKit

final class AppDelegate: NSObject, NSApplicationDelegate, NSMenuItemValidation, NSMenuDelegate {
    private let windows = HostWindows()
    private var healthTimer: Timer?
    private var signalSources: [DispatchSourceSignal] = []
    private var permissionAlert: NSAlert?
    private var hasStarted = false
    /// 로그인을 지우는 중에 앱을 끄면 이만큼까지 기다린다.
    private static let forgetTimeout: TimeInterval = 5

    func applicationDidFinishLaunching(_ notification: Notification) {
        let capture = KeyCapture.shared
        capture.restoreLeftovers() // 지난번에 강제로 종료됐다면 꺼 둔 단축키를 되돌린다
        CrashGuard.install()
        restoreShortcutsOnTermination()
        buildMenu()
        capture.onForward = { [weak windows] in windows?.active?.send($0) }
        capture.onPaste = { [weak windows] in windows?.active?.allowPaste() }
        capture.onRelease = { NSApp.hide(nil) }
        capture.onStateChange = { [weak windows] in windows?.viewers.forEach { $0.showStatus(KeyCapture.shared.status) } }
        capture.installTapIfPossible(prompt: true)
        capture.installLocalMonitor()
        healthTimer = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in self?.checkHealth() }
        windows.showList()
        NSApp.activate(ignoringOtherApps: true)
        capture.setAppActive(NSApp.isActive)
        startWhenPermitted()
    }

    func applicationDidBecomeActive(_ notification: Notification) { KeyCapture.shared.setAppActive(true) }
    func applicationDidResignActive(_ notification: Notification) { KeyCapture.shared.setAppActive(false) }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { windows.viewers.isEmpty } // 최소화한 창이 남아 있으면 접속을 이어 간다
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        if windows.finishForgetting({ NSApp.reply(toApplicationShouldTerminate: true) }) { return .terminateNow }
        DispatchQueue.main.asyncAfter(deadline: .now() + Self.forgetTimeout) {
            Log.write("sign-in removal did not finish before quitting")
            let alert = NSAlert()
            alert.alertStyle = .warning
            alert.messageText = Strings.signOutUnfinished
            alert.informativeText = Strings.signOutUnfinishedHint
            alert.runModal()
            NSApp.reply(toApplicationShouldTerminate: true)
        }
        return .terminateLater
    }
    func applicationWillTerminate(_ notification: Notification) { KeyCapture.shared.shutdown() }

    private func checkHealth() {
        let capture = KeyCapture.shared
        if !capture.tapInstalled { capture.installTapIfPossible(prompt: false) }
        capture.checkHealth()
        guard !hasStarted, capture.tapInstalled else { return }
        if let sheet = permissionAlert?.window, let parent = sheet.sheetParent {
            parent.endSheet(sheet) // 닫히면서 이어서 연결한다
        } else {
            startWhenPermitted()
        }
    }

    /// 권한이 없으면 모든 키가 이 Mac에서 동작하므로 연결하지 않고 안내한다.
    private func startWhenPermitted() {
        guard !hasStarted, permissionAlert == nil else { return }
        guard !KeyCapture.shared.tapInstalled else {
            hasStarted = true
            let argument = CommandLine.arguments.dropFirst().first { !$0.hasPrefix("-") && HostAddress($0) != nil }
            if let address = argument.flatMap(HostAddress.init) { return windows.open(address) }
            if windows.store.hosts.isEmpty { windows.list.add() }
            return
        }
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.messageText = Strings.permissionTitle
        alert.informativeText = Strings.permissionHint
        alert.addButton(withTitle: Strings.openSettings)
        alert.addButton(withTitle: Strings.quit)
        permissionAlert = alert
        alert.beginSheetModal(for: windows.list.window) { [weak self] response in
            self?.permissionAlert = nil
            if !KeyCapture.shared.tapInstalled {
                guard response == .alertFirstButtonReturn else { return NSApp.terminate(nil) }
                if let settings = URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility") {
                    NSWorkspace.shared.open(settings)
                }
            }
            DispatchQueue.main.async { self?.startWhenPermitted() }
        }
    }

    private func restoreShortcutsOnTermination() {
        for number in [SIGTERM, SIGINT, SIGHUP] {
            signal(number, SIG_IGN)
            let source = DispatchSource.makeSignalSource(signal: number, queue: .main)
            source.setEventHandler {
                KeyCapture.shared.shutdown()
                exit(0)
            }
            source.resume()
            signalSources.append(source)
        }
    }

    // MARK: - 메뉴. 단축키는 원격 화면이 앞에 있지 않을 때만 동작한다.

    @objc private func showHosts() { windows.showList() }
    @objc private func reload() { windows.focused?.reload() }
    @objc private func signOut() { windows.focused.map(windows.signOut) }
    @objc private func sendCtrlAltDel() { windows.focused?.sendCtrlAltDel() }

    func validateMenuItem(_ item: NSMenuItem) -> Bool { item.action == #selector(showHosts) || windows.focused != nil }

    func menuNeedsUpdate(_ menu: NSMenu) {
        menu.removeAllItems()
        let viewer = windows.focused
        for display in viewer?.displays ?? [] {
            let isCurrent = display.url == viewer?.url
            let item = NSMenuItem(title: display.label, action: isCurrent ? nil : #selector(openDisplay), keyEquivalent: "")
            item.target = self
            item.state = isCurrent ? .on : .off
            item.representedObject = display
            menu.addItem(item)
        }
        if menu.items.isEmpty { menu.addItem(NSMenuItem(title: Strings.noDisplays, action: nil, keyEquivalent: "")) }
        menu.addItem(.separator())
        let mute = NSMenuItem(title: Strings.muteWindow, action: #selector(toggleMute), keyEquivalent: "")
        mute.target = self
        mute.state = viewer?.isMuted == true ? .on : .off
        menu.addItem(mute)
    }

    @objc private func openDisplay(_ item: NSMenuItem) {
        guard let viewer = windows.focused, let display = item.representedObject as? RemoteDisplay else { return }
        windows.openDisplay(display, of: viewer)
    }
    @objc private func toggleMute() { windows.focused.map { $0.setMuted(!$0.isMuted) } }

    private func buildMenu() {
        let menu = NSMenu()
        func add(_ title: String, _ items: [NSMenuItem], delegate: NSMenuDelegate? = nil) {
            let submenu = NSMenu(title: title)
            submenu.delegate = delegate
            items.forEach(submenu.addItem)
            let item = NSMenuItem()
            item.submenu = submenu
            menu.addItem(item)
        }
        func item(_ korean: String, _ english: String, _ action: Selector?, _ key: String = "",
                  _ modifiers: NSEvent.ModifierFlags = .command, target: AnyObject? = nil) -> NSMenuItem {
            let item = NSMenuItem(title: Strings.pick(korean, english), action: action, keyEquivalent: key)
            item.keyEquivalentModifierMask = modifiers
            item.target = target
            return item
        }
        let chord = KeyCapture.releaseChordLabel
        add("TunnelDesk Viewer", [
            item("TunnelDesk Viewer 정보", "About TunnelDesk Viewer", #selector(NSApplication.orderFrontStandardAboutPanel(_:))),
            item("Mac으로 돌아가기: \(chord)", "Return to this Mac: \(chord)", nil),
            .separator(),
            item("가리기", "Hide", #selector(NSApplication.hide(_:)), "h"),
            item("종료", "Quit", #selector(NSApplication.terminate(_:)), "q"),
        ])
        add(Strings.pick("연결", "Connection"), [
            item("접속 목록…", "Hosts…", #selector(showHosts), target: self),
            item("새로 고침", "Reload", #selector(reload), target: self),
            item("로그아웃", "Sign Out", #selector(signOut), target: self),
            .separator(),
            item("Ctrl+Alt+Del 보내기", "Send Ctrl+Alt+Del", #selector(sendCtrlAltDel), target: self),
        ])
        add(Strings.displays, [], delegate: self) // 열 때마다 menuNeedsUpdate가 채운다
        // 주소와 접속 코드 입력칸에서 붙여넣기가 되려면 필요하다.
        add(Strings.pick("편집", "Edit"), [
            item("오려두기", "Cut", #selector(NSText.cut(_:)), "x"),
            item("복사하기", "Copy", #selector(NSText.copy(_:)), "c"),
            item("붙여넣기", "Paste", #selector(NSText.paste(_:)), "v"),
            item("모두 선택", "Select All", #selector(NSText.selectAll(_:)), "a"),
        ])
        add(Strings.pick("윈도우", "Window"), [
            item("최소화", "Minimize", #selector(NSWindow.performMiniaturize(_:)), "m"),
            item("전체 화면", "Full Screen", #selector(NSWindow.toggleFullScreen(_:)), "f", [.command, .control]),
        ])
        NSApp.mainMenu = menu
    }
}
