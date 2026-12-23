// cokactail-viewer(https://github.com/kstost/cokactail-viewer, AGPL-3.0, 커밋 2adb4be)의 코드를 2026-12-23에 가져와 고쳤다.
import Darwin
import Foundation

/// Turns off macOS "symbolic hot keys" (Cmd+Tab, Spotlight, Mission Control, Spaces,
/// screenshots, input source switching, ...) while armed, through the private CoreGraphics
/// call AltTab also uses. This backs up the HID tap. Only shortcuts that were enabled are
/// turned off. The ids are persisted (undone at next launch after a hard kill) and kept in
/// a fixed buffer so a crash signal handler can undo them immediately.
enum SymbolicHotKeys {
    fileprivate typealias SetEnabledFn = @convention(c) (UInt32, Bool) -> Int32
    private typealias IsEnabledFn = @convention(c) (UInt32) -> Bool

    private static let skyLight = dlopen("/System/Library/PrivateFrameworks/SkyLight.framework/SkyLight", RTLD_LAZY)

    private static func symbol<T>(_ name: String, as type: T.Type) -> T? {
        var pointer: UnsafeMutableRawPointer?
        if let handle = Self.skyLight { pointer = dlsym(handle, name) }
        if pointer == nil { pointer = dlsym(UnsafeMutableRawPointer(bitPattern: -2), name) } // RTLD_DEFAULT
        guard let pointer else { return nil }
        return unsafeBitCast(pointer, to: type)
    }

    fileprivate static let setEnabledFn = symbol("CGSSetSymbolicHotKeyEnabled", as: SetEnabledFn.self)
    private static let isEnabledFn = symbol("CGSIsSymbolicHotKeyEnabled", as: IsEnabledFn.self)

    /// Every com.apple.symbolichotkeys id, not a hand-picked list: a system shortcut left
    /// out would act on this Mac whenever the tap is not shown a key (Secure Event Input).
    /// Among them: 1, 2 Cmd+Tab; 27 next window; 64, 65 Spotlight; 32-37 Mission Control;
    /// 79-82 and 118-126 Spaces; 60, 61 input sources; 28-31, 184 screenshots; 7-13
    /// keyboard focus; 15-26 zoom and contrast; 52 Dock hiding; 59 VoiceOver; 160 Launchpad;
    /// 162 accessibility panel; 163 Notification Center; 175 Do Not Disturb. Ids that name
    /// no shortcut are harmless to switch off and are switched back on with the rest.
    private static let capacity = 256
    private static let ids: [UInt32] = Array(0..<UInt32(capacity))
    private static let defaultsKey = "disabledSymbolicHotKeys"

    /// Fixed buffer read by the crash handler (no allocation or locks inside a signal handler).
    fileprivate static let crashBuffer = UnsafeMutablePointer<UInt32>.allocate(capacity: capacity)
    fileprivate static var crashCount = 0

    /// Touches the lazily initialised statics so the crash handler never initialises them.
    static func prepare() {
        _ = setEnabledFn
        _ = isEnabledFn
        _ = crashBuffer
        crashCount = 0
    }

    static func disable() {
        guard let setEnabled = Self.setEnabledFn, let isEnabled = Self.isEnabledFn else {
            Log.write("CGSSetSymbolicHotKeyEnabled unavailable (set=\(setEnabledFn != nil) is=\(isEnabledFn != nil))")
            return
        }
        let defaults = UserDefaults.standard
        var disabled = Set(defaults.array(forKey: defaultsKey) as? [Int] ?? [])
        var failed: [UInt32] = []
        for id in ids where isEnabled(id) {
            if setEnabled(id, false) == 0 { disabled.insert(Int(id)) } else { failed.append(id) }
        }
        Log.write("symbolic hot keys disabled count=\(disabled.count) failed=\(failed.count) cmdTabStillEnabled=\(isEnabled(1))")
        defaults.set(Array(disabled), forKey: defaultsKey)
        defaults.synchronize()
        crashCount = 0
        for id in disabled.prefix(capacity) {
            crashBuffer[crashCount] = UInt32(id)
            crashCount += 1
        }
    }

    static func restore() {
        crashCount = 0
        let defaults = UserDefaults.standard
        let disabled = defaults.array(forKey: defaultsKey) as? [Int] ?? []
        guard !disabled.isEmpty else { return }
        guard let setEnabled = Self.setEnabledFn else { return }
        for id in disabled { _ = setEnabled(UInt32(id), true) }
        defaults.removeObject(forKey: defaultsKey)
        defaults.synchronize()
    }

    fileprivate static func restoreFromSignalHandler() {
        guard let setEnabled = setEnabledFn else { return }
        var index = 0
        while index < crashCount {
            _ = setEnabled(crashBuffer[index], true)
            index += 1
        }
        crashCount = 0
    }
}

/// Re-enables system shortcuts on a crash, then lets the crash proceed.
enum CrashGuard {
    static func install() {
        SymbolicHotKeys.prepare()
        for sig in [SIGABRT, SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE] {
            signal(sig, crashGuardSignalHandler)
        }
    }
}

private func crashGuardSignalHandler(_ sig: Int32) {
    SymbolicHotKeys.restoreFromSignalHandler()
    signal(sig, SIG_DFL)
    raise(sig)
}
