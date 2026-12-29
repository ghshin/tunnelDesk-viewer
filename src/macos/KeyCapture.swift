// cokactail-viewer(https://github.com/kstost/cokactail-viewer, AGPL-3.0, 커밋 2adb4be)의 코드를 2026-12-23에 가져와 고쳤다.
import AppKit
import ApplicationServices
import Carbon
import Darwin
import ViewerCore

/// Takes the keyboard away from macOS while the remote screen is in front.
///
/// "Armed" means: Accessibility granted, this app frontmost, the viewer window has the
/// keyboard (it is the key window, so not minimized or behind another window of this app),
/// the viewer is showing the remote screen (not the access-token form), and no local dialog
/// of this app is open. While armed, a HID-level event tap consumes every keyboard event (keys, modifiers,
/// Caps Lock, Fn, media keys) before WindowServer acts on it, and the shared rules decide what to
/// forward to the host. The single exception is ⌃⌥⇧⎋: it hands the keyboard back to macOS
/// and hides the app; activating the app again re-arms capture.
///
/// Secure Event Input (a focused password field, here or in another app) hides ordinary keys
/// from every event tap. Those keys then arrive as normal events of this app, where a menu
/// shortcut such as ⌘Q would act on this Mac. A local event monitor is the second line: it
/// sees every key event of this app before any menu or view does, and sends it down the
/// same path as the tap. Whatever the tap already consumed never gets that far.
///
/// All state is touched on the main thread: the tap's run loop source lives on the main run
/// loop, and every other caller is main-thread UI code.
final class KeyCapture: @unchecked Sendable {
    static let shared = KeyCapture()
    static let releaseChordLabel = "⌃⌥⇧⎋"

    enum Status {
        case needsPermission
        case secureInputBlocked
        case armed
        case localScreen
        case released
        case inactive
    }

    var onForward: ((ViewerForward) -> Void)?
    /// 붙여넣기 키를 보냈다. 화면이 곧 이 Mac의 클립보드를 요청한다.
    var onPaste: (() -> Void)?
    /// The release chord was pressed: give focus back to macOS.
    var onRelease: (() -> Void)?
    var onStateChange: (() -> Void)?

    private(set) var armed = false
    private(set) var secureInputBlocked = false
    /// The app holding Secure Event Input, when it is not this one.
    private(set) var secureInputHolder: String?
    var tapInstalled: Bool { tap != nil }
    /// The page shows the remote screen and this app is in front.
    var remoteInFront: Bool { appActive && remoteShowing }

    private let router = viewerRouterCreate()
    /// 수정자가 눌려 있는지. macOS는 누름과 뗌을 같은 이벤트로 알려준다.
    private var modifiersDown = Set<Int64>()
    private var pressTimes: [UInt32: UInt32] = [:]
    private var capsLockRemapped = false
    var hostIsMac = false
    private let capsLockRemap = CapsLockRemap { Log.write($0) }
    private var appActive = false
    private var remoteShowing = false
    private var viewerFocused = false
    private var released = false
    private var suspendCount = 0
    private var tap: CFMachPort?
    private var runLoopSource: CFRunLoopSource?
    private var localMonitor: Any?
    /// How often Secure Event Input was taken back from this app's own web view since
    /// capture was last armed (a bound, in case it keeps coming back).
    private var secureInputReleases = 0

    private static let systemDefinedType: UInt32 = 14 // NX_SYSDEFINED
    private static let auxControlButtonsSubtype: Int16 = 8 // NX_SUBTYPE_AUX_CONTROL_BUTTONS

    var status: Status {
        if tap == nil { return .needsPermission }
        if armed { return secureInputBlocked ? .secureInputBlocked : .armed }
        if released { return .released }
        if appActive && viewerFocused && (!remoteShowing || suspendCount > 0) { return .localScreen }
        return .inactive
    }

    private init() {}

    // MARK: - Lifecycle

    /// Installs the event tap once Accessibility permission is granted.
    @discardableResult
    func installTapIfPossible(prompt: Bool) -> Bool {
        if tap != nil { return true }
        let options = ["AXTrustedCheckOptionPrompt": prompt] as CFDictionary
        guard AXIsProcessTrustedWithOptions(options) else {
            if prompt { Log.write("accessibility not granted: event tap not installed, keys stay local") }
            return false
        }

        guard let created = createTap() else {
            Log.write("event tap creation failed (HID and session)")
            return false
        }
        Log.write("event tap installed at \(created.atHID ? "HID" : "session") level, appActive=\(appActive)")
        let source = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, created.port, 0)
        CFRunLoopAddSource(CFRunLoopGetMain(), source, .commonModes)
        CGEvent.tapEnable(tap: created.port, enable: appActive)
        tap = created.port
        runLoopSource = source
        update()
        return true
    }

    private func createTap() -> (port: CFMachPort, atHID: Bool)? {
        let mask = (CGEventMask(1) << CGEventType.keyDown.rawValue)
            | (CGEventMask(1) << CGEventType.keyUp.rawValue)
            | (CGEventMask(1) << CGEventType.flagsChanged.rawValue)
            | (CGEventMask(1) << Self.systemDefinedType)
        let refcon = Unmanaged.passUnretained(self).toOpaque()
        // The HID tap sits where events enter WindowServer, before any system shortcut is
        // matched. The session tap is a fallback; system shortcuts are also switched off
        // while armed (SymbolicHotKeys), so either way macOS does not act on them.
        if let port = CGEvent.tapCreate(tap: .cghidEventTap, place: .headInsertEventTap, options: .defaultTap,
                                        eventsOfInterest: mask, callback: keyCaptureTapCallback, userInfo: refcon) {
            return (port, true)
        }
        if let port = CGEvent.tapCreate(tap: .cgSessionEventTap, place: .headInsertEventTap, options: .defaultTap,
                                        eventsOfInterest: mask, callback: keyCaptureTapCallback, userInfo: refcon) {
            return (port, false)
        }
        return nil
    }

    /// Taps at one location are called newest first. Another app that installed a keyboard
    /// tap after this one (a launcher, a window manager) would see each key before this app
    /// and could act on it. Every time this app comes to the front, put a fresh tap at the
    /// head and retire the old one. If the new one cannot be made, the old one stays.
    private func reinsertTapAtHead() {
        guard let old = tap, let oldSource = runLoopSource, let created = createTap() else { return }
        CFRunLoopRemoveSource(CFRunLoopGetMain(), oldSource, .commonModes)
        CGEvent.tapEnable(tap: old, enable: false)
        CFMachPortInvalidate(old)
        let source = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, created.port, 0)
        CFRunLoopAddSource(CFRunLoopGetMain(), source, .commonModes)
        tap = created.port
        runLoopSource = source
        if !created.atHID { Log.write("event tap reinserted at session level (HID level refused)") }
    }

    /// Catches the keys the tap is not shown (Secure Event Input) before AppKit acts on them.
    func installLocalMonitor() {
        guard localMonitor == nil else { return }
        let mask: NSEvent.EventTypeMask = [.keyDown, .keyUp, .flagsChanged, .systemDefined]
        localMonitor = NSEvent.addLocalMonitorForEvents(matching: mask) { [unowned self] event in
            self.handleLocal(event) ? nil : event
        }
    }

    /// Periodic check: re-enables a tap macOS switched off and notices Secure Event Input
    /// (another app's secure keyboard entry blinds every event tap).
    func checkHealth() {
        if let port = tap, appActive, !CGEvent.tapIsEnabled(tap: port) {
            CGEvent.tapEnable(tap: port, enable: true)
        }
        var blocked = IsSecureEventInputEnabled()
        if blocked && armed && secureInputReleases < 16 && Self.secureInputOwnerPID() == getpid() {
            // WebKit switches Secure Event Input on for the host's password field, in this
            // process, and can leave it on after the sign-in form is gone. On the remote
            // screen nothing is typed into this Mac, and while it is on the tap cannot see
            // ordinary keys: another app's global shortcut (a window manager's ⌃⌥←, say)
            // would then act on this Mac. It is this process's own switch, so turn it off.
            _ = DisableSecureEventInput()
            secureInputReleases += 1
            blocked = IsSecureEventInputEnabled()
            Log.write("secure event input was held by this app's web view on the remote screen: released (\(secureInputReleases)), now \(blocked ? "still on" : "off")")
        }
        if blocked != secureInputBlocked {
            Log.write("secure event input \(blocked ? "ON (keys reach the app instead of the tap) owner: " + Self.secureInputOwner() : "off")")
            secureInputBlocked = blocked
            secureInputHolder = blocked ? Self.secureInputHolderName() : nil
            onStateChange?()
        }
    }

    /// The process that switched Secure Event Input on, for the log.
    private static func secureInputOwnerPID() -> pid_t? {
        guard let session = CGSessionCopyCurrentDictionary() as? [String: Any],
              let number = session["kCGSSessionSecureInputPID"] as? NSNumber else { return nil }
        return number.int32Value
    }

    private static func secureInputHolderName() -> String? {
        guard let pid = secureInputOwnerPID(), pid != getpid() else { return nil }
        return NSRunningApplication(processIdentifier: pid)?.localizedName
    }

    private static func secureInputOwner() -> String {
        guard let pid = secureInputOwnerPID() else { return "unknown" }
        if pid == getpid() { return "pid=\(pid) (this app)" }
        return "pid=\(pid) app=\(NSRunningApplication(processIdentifier: pid)?.localizedName ?? "?")"
    }

    /// The tap only runs while this app is frontmost: other apps' keystrokes never pass
    /// through this process. Going to the back first lets go of everything held on the host.
    func setAppActive(_ active: Bool) {
        let cameToFront = active && !appActive
        if active != appActive { Log.write("app \(active ? "active" : "inactive")") }
        appActive = active
        if active {
            released = false
            if cameToFront { reinsertTapAtHead() }
        } else {
            // 앱을 떠나면 탭이 꺼져 뗌을 볼 수 없으므로 모두 잊는다.
            var outcome = ViewerOutcome()
            viewerRouterReset(router, &outcome)
            forwards(of: outcome).forEach { onForward?($0) }
            modifiersDown.removeAll()
            pressTimes.removeAll()
        }
        if let port = tap {
            CGEvent.tapEnable(tap: port, enable: active)
        }
        update()
    }

    /// Whether the page shows the remote screen (reported by the page bridge).
    func setRemoteShowing(_ showing: Bool) {
        if showing != remoteShowing { Log.write("remote screen \(showing ? "showing" : "not showing")") }
        remoteShowing = showing
        update()
    }

    /// Whether the window that shows the page is the key window. A minimized viewer, or one
    /// behind another window of this app, must not take keys the user cannot see land.
    func setViewerFocused(_ focused: Bool) {
        guard focused != viewerFocused else { return }
        Log.write("viewer window \(focused ? "has" : "lost") the keyboard")
        viewerFocused = focused
        update()
    }

    /// Lets go of every key held on the host. Call before `onForward` starts to go to another host.
    /// The rest of a key still held by hand is swallowed.
    func releaseHeldKeys() {
        var outcome = ViewerOutcome()
        viewerRouterReleaseHeld(router, &outcome)
        forwards(of: outcome).forEach { onForward?($0) }
    }

    /// Hands the keyboard to a local dialog (connect sheet, open panel, alert) while it is open.
    func beginSuspend(_ reason: String) {
        suspendCount += 1
        Log.write("local dialog opened: \(reason) (suspend=\(suspendCount))")
        update()
    }

    func endSuspend(_ reason: String) {
        suspendCount = max(0, suspendCount - 1)
        Log.write("local dialog closed: \(reason) (suspend=\(suspendCount))")
        update()
    }

    /// Restores system shortcuts. Call on quit.
    func shutdown() {
        armed = false
        SymbolicHotKeys.restore()
        capsLockRemap.disable()
        capsLockRemap.finish()
    }

    /// Re-enables shortcuts a previous run left disabled (crash or force quit).
    func restoreLeftovers() {
        SymbolicHotKeys.restore()
        capsLockRemap.removeLeftover()
    }

    private func update() {
        let shouldArm = tap != nil && appActive && viewerFocused && remoteShowing && suspendCount == 0 && !released
        if shouldArm != armed {
            Log.write("armed=\(shouldArm) (tap=\(tap != nil) appActive=\(appActive) viewerFocused=\(viewerFocused) remoteShowing=\(remoteShowing) suspend=\(suspendCount) released=\(released))")
            armed = shouldArm
            if shouldArm {
                remapCapsLock()
                SymbolicHotKeys.disable()
                secureInputReleases = 0
                checkHealth()
            } else {
                SymbolicHotKeys.restore()
                capsLockRemap.disable()
            }
        }
        onStateChange?()
    }

    /// Keeps this Mac from acting on Caps Lock, unless the key is set not to switch input
    /// sources here: then consuming its events is enough.
    private func remapCapsLock() {
        let setting = UserDefaults.standard.object(forKey: "TISRomanSwitchState") as? NSNumber
        guard setting?.boolValue != false else {
            capsLockRemapped = false
            return
        }
        capsLockRemapped = true
        capsLockRemap.enable { [weak self] done in
            DispatchQueue.main.async { self?.capsLockRemapped = done }
        }
    }

    private func releaseToMacOS() {
        Log.write("release chord: handing keyboard back to macOS")
        released = true
        update()
        onRelease?()
    }

    // MARK: - Event handling

    fileprivate func handle(type: CGEventType, event: CGEvent) -> Unmanaged<CGEvent>? {
        let pass = Unmanaged.passUnretained(event)
        if type == .tapDisabledByTimeout || type == .tapDisabledByUserInput {
            Log.write("event tap disabled by macOS (\(type == .tapDisabledByTimeout ? "timeout" : "user input")), re-enabling=\(appActive)")
            if let port = tap, appActive { CGEvent.tapEnable(tap: port, enable: true) }
            return pass
        }

        let flags = event.flags.rawValue
        let keyCode = event.getIntegerValueField(.keyboardEventKeycode)
        let consumed: Bool
        switch type {
        case .keyDown:
            consumed = key(keyCode, down: true, isRepeat: event.getIntegerValueField(.keyboardEventAutorepeat) != 0)
        case .keyUp:
            consumed = key(keyCode, down: false, isRepeat: false)
        case .flagsChanged:
            consumed = flagsChanged(keyCode, flags: flags)
        default:
            // 전원 버튼 같은 다른 시스템 이벤트는 그대로 보낸다.
            guard type.rawValue == Self.systemDefinedType, let nsEvent = NSEvent(cgEvent: event),
                  let media = Self.mediaKey(from: nsEvent) else { return pass }
            consumed = process(media)
        }
        return consumed ? nil : pass
    }

    /// A key event that reached this app instead of being consumed by the tap. True if it
    /// was taken (sent to the host or dropped) and must not be dispatched any further.
    private func handleLocal(_ event: NSEvent) -> Bool {
        if event.type == .systemDefined { // 이 종류의 이벤트에서 keyCode를 읽으면 앱이 죽는다
            guard armed, let media = Self.mediaKey(from: event) else { return false }
            return process(media)
        }
        // 탭이 이미 내 Mac의 키로 넘긴 것은 로그인 칸이나 대화 상자에 맡긴다.
        guard armed || viewerRouterOwns(router, UInt32(event.keyCode)) else { return false }
        let keyCode = Int64(event.keyCode)
        switch event.type {
        case .keyDown: return key(keyCode, down: true, isRepeat: event.isARepeat)
        case .keyUp: return key(keyCode, down: false, isRepeat: false)
        case .flagsChanged:
            return flagsChanged(keyCode, flags: event.cgEvent?.flags.rawValue ?? UInt64(event.modifierFlags.rawValue))
        default: return false
        }
    }

    private static var nowMs: UInt32 {
        UInt32(truncatingIfNeeded: UInt64(ProcessInfo.processInfo.systemUptime * 1000))
    }

    private func key(_ keyCode: Int64, down: Bool, isRepeat: Bool) -> Bool {
        var input = MacKeys.input(keyCode: keyCode, down: down, timeMs: Self.nowMs, capsLockRemapped: capsLockRemapped)
        // 공통 규칙은 간격으로 자동 반복을 알아보는데 macOS는 첫 반복이 늦을 수 있다. 반복이라고 알려주므로 시각을 맞춘다.
        if isRepeat, let pressed = pressTimes[input.physicalKey] { input.timeMs = pressed }
        pressTimes[input.physicalKey] = down ? input.timeMs : nil
        return process(input)
    }

    private func flagsChanged(_ keyCode: Int64, flags: UInt64) -> Bool {
        if keyCode == MacKeys.capsLock { return key(keyCode, down: true, isRepeat: false) }
        let wasDown = modifiersDown.contains(keyCode)
        guard let isDown = MacKeys.modifierIsDown(keyCode: keyCode, flags: flags, wasDown: wasDown) else { return armed }
        guard isDown != wasDown else { return viewerRouterOwns(router, UInt32(truncatingIfNeeded: keyCode)) }
        if isDown { modifiersDown.insert(keyCode) } else { modifiersDown.remove(keyCode) }
        return key(keyCode, down: isDown, isRepeat: false)
    }

    /// 공통 규칙에 키 하나를 넣는다. 내 Mac이 보지 못하게 했으면 true.
    private func process(_ input: ViewerKeyInput) -> Bool {
        var input = input
        var outcome = ViewerOutcome()
        viewerRouterHandle(router, &input, armed, hostIsMac, &outcome)
        if outcome.paste { onPaste?() }
        forwards(of: outcome).forEach { onForward?($0) }
        if outcome.release { releaseToMacOS() }
        return outcome.consume
    }

    private func forwards(of outcome: ViewerOutcome) -> [ViewerForward] {
        withUnsafeBytes(of: outcome.forwards) { Array($0.bindMemory(to: ViewerForward.self).prefix(Int(outcome.count))) }
    }

    private static func mediaKey(from nsEvent: NSEvent) -> ViewerKeyInput? {
        guard nsEvent.subtype.rawValue == auxControlButtonsSubtype else { return nil }
        let data = nsEvent.data1
        let nxKey = (data & 0xFFFF_0000) >> 16
        let state = (data & 0xFF00) >> 8
        switch state {
        case 0x0A: return MacKeys.mediaInput(nxKey: nxKey, down: true, timeMs: nowMs)
        case 0x0B: return MacKeys.mediaInput(nxKey: nxKey, down: false, timeMs: nowMs)
        default: return nil
        }
    }
}

private func keyCaptureTapCallback(
    proxy: CGEventTapProxy,
    type: CGEventType,
    event: CGEvent,
    refcon: UnsafeMutableRawPointer?
) -> Unmanaged<CGEvent>? {
    guard let refcon else { return Unmanaged.passUnretained(event) }
    let capture = Unmanaged<KeyCapture>.fromOpaque(refcon).takeUnretainedValue()
    return capture.handle(type: type, event: event)
}
