// cokactail-viewer(https://github.com/kstost/cokactail-viewer, AGPL-3.0, 커밋 2adb4be)의 코드를 2026-12-23에 가져와 고쳤다.
import ViewerCore

/// macOS의 키 번호를 공통 규칙이 쓰는 이름으로 바꾼다.
enum MacKeys {
    static let capsLock: Int64 = 57
    /// CapsLockRemap이 Caps Lock 대신 알려주게 하는 F20.
    static let capsLockStandIn: Int64 = 90

    static let names: [Int64: String] = [
        0: "KeyA", 1: "KeyS", 2: "KeyD", 3: "KeyF", 4: "KeyH", 5: "KeyG", 6: "KeyZ", 7: "KeyX", 8: "KeyC",
        9: "KeyV", 10: "IntlBackslash", 11: "KeyB", 12: "KeyQ", 13: "KeyW", 14: "KeyE", 15: "KeyR", 16: "KeyY",
        17: "KeyT", 18: "Digit1", 19: "Digit2", 20: "Digit3", 21: "Digit4", 22: "Digit6", 23: "Digit5",
        24: "Equal", 25: "Digit9", 26: "Digit7", 27: "Minus", 28: "Digit8", 29: "Digit0", 30: "BracketRight",
        31: "KeyO", 32: "KeyU", 33: "BracketLeft", 34: "KeyI", 35: "KeyP", 36: "Enter", 37: "KeyL", 38: "KeyJ",
        39: "Quote", 40: "KeyK", 41: "Semicolon", 42: "Backslash", 43: "Comma", 44: "Slash", 45: "KeyN",
        46: "KeyM", 47: "Period", 48: "Tab", 49: "Space", 50: "Backquote", 51: "Backspace", 53: "Escape",
        54: "MetaRight", 55: "MetaLeft", 56: "ShiftLeft", 58: "AltLeft", 59: "ControlLeft", 60: "ShiftRight",
        61: "AltRight", 62: "ControlRight", 63: "Fn", 64: "F17", 65: "NumpadDecimal", 67: "NumpadMultiply",
        69: "NumpadAdd", 71: "NumLock", 72: "AudioVolumeUp", 73: "AudioVolumeDown", 74: "AudioVolumeMute",
        75: "NumpadDivide", 76: "NumpadEnter", 78: "NumpadSubtract", 79: "F18", 80: "F19", 81: "NumpadEqual",
        82: "Numpad0", 83: "Numpad1", 84: "Numpad2", 85: "Numpad3", 86: "Numpad4", 87: "Numpad5", 88: "Numpad6",
        89: "Numpad7", 90: "F20", 91: "Numpad8", 92: "Numpad9", 93: "IntlYen", 94: "IntlRo", 95: "NumpadComma",
        96: "F5", 97: "F6", 98: "F7", 99: "F3", 100: "F8", 101: "F9", 102: "Lang2", 103: "F11", 104: "Lang1",
        105: "F13", 106: "F16", 107: "F14", 109: "F10", 110: "ContextMenu", 111: "F12", 113: "F15", 114: "Insert",
        115: "Home", 116: "PageUp", 117: "Delete", 118: "F4", 119: "End", 120: "F2", 121: "PageDown", 122: "F1",
        123: "ArrowLeft", 124: "ArrowRight", 125: "ArrowDown", 126: "ArrowUp",
    ]

    /// NX_KEYTYPE_* 미디어 키. 밝기처럼 호스트가 모르는 키는 없다.
    static let mediaNames: [Int: String] = [
        0: "AudioVolumeUp", 1: "AudioVolumeDown", 7: "AudioVolumeMute", 16: "MediaPlayPause",
        17: "MediaTrackNext", 18: "MediaTrackPrevious", 19: "MediaTrackNext", 20: "MediaTrackPrevious",
    ]
    private static let mediaKeyBase: UInt32 = 0x1000

    /// Caps Lock은 원격의 한영 전환(Lang1)으로 보낸다.
    static func input(keyCode: Int64, down: Bool, timeMs: UInt32, capsLockRemapped: Bool) -> ViewerKeyInput {
        let isCapsLock = keyCode == capsLock || (capsLockRemapped && keyCode == capsLockStandIn)
        return ViewerKeyInput(
            physicalKey: UInt32(truncatingIfNeeded: keyCode),
            code: viewerFindKeyCode(isCapsLock ? "Lang1" : names[keyCode] ?? ""),
            down: down,
            // 바꾸지 않은 Caps Lock은 누를 때 한 번만 알려준다.
            sendsKeyUp: keyCode != capsLock,
            timeMs: timeMs
        )
    }

    static func mediaInput(nxKey: Int, down: Bool, timeMs: UInt32) -> ViewerKeyInput {
        ViewerKeyInput(physicalKey: mediaKeyBase + UInt32(truncatingIfNeeded: nxKey),
                       code: viewerFindKeyCode(mediaNames[nxKey] ?? ""), down: down, sendsKeyUp: true, timeMs: timeMs)
    }

    private struct ModifierBits {
        let group: UInt64
        let own: UInt64
        let pair: UInt64
    }

    /// CGEventFlags의 종류 비트와 NX_DEVICE*KEYMASK의 왼쪽/오른쪽 비트.
    private static let modifierBits: [Int64: ModifierBits] = [
        55: ModifierBits(group: 0x10_0000, own: 0x0008, pair: 0x0018),
        54: ModifierBits(group: 0x10_0000, own: 0x0010, pair: 0x0018),
        56: ModifierBits(group: 0x02_0000, own: 0x0002, pair: 0x0006),
        60: ModifierBits(group: 0x02_0000, own: 0x0004, pair: 0x0006),
        58: ModifierBits(group: 0x08_0000, own: 0x0020, pair: 0x0060),
        61: ModifierBits(group: 0x08_0000, own: 0x0040, pair: 0x0060),
        59: ModifierBits(group: 0x04_0000, own: 0x0001, pair: 0x2001),
        62: ModifierBits(group: 0x04_0000, own: 0x2000, pair: 0x2001),
        63: ModifierBits(group: 0x80_0000, own: 0x80_0000, pair: 0x80_0000),
    ]

    /// flagsChanged 뒤에 그 수정자가 눌려 있는지. 수정자가 아니면 nil.
    static func modifierIsDown(keyCode: Int64, flags: UInt64, wasDown: Bool) -> Bool? {
        guard let bits = modifierBits[keyCode] else { return nil }
        if flags & bits.group == 0 { return false }
        if flags & bits.own != 0 { return true }
        if flags & bits.pair != 0 { return false } // 반대쪽만 눌려 있다
        return !wasDown // 좌우를 구분하지 않는 키보드
    }
}
