import ViewerCore
import XCTest
@testable import TunnelDeskViewer

final class MacKeysTests: XCTestCase {
    private func name(_ keyCode: Int64, remapped: Bool = false) -> String {
        let input = MacKeys.input(keyCode: keyCode, down: true, timeMs: 0, capsLockRemapped: remapped)
        return String(cString: viewerKeyCodeName(input.code))
    }

    func testEveryNameIsKnownToTheSharedRules() {
        for name in Array(MacKeys.names.values) + Array(MacKeys.mediaNames.values) {
            XCTAssertNotEqual(viewerFindKeyCode(name), 0, name)
        }
    }

    func testCapsLockSwitchesTheRemoteLanguage() {
        XCTAssertEqual(name(57), "Lang1")
        XCTAssertEqual(name(90, remapped: true), "Lang1")
        XCTAssertEqual(name(90), "F20")
        XCTAssertFalse(MacKeys.input(keyCode: 57, down: true, timeMs: 0, capsLockRemapped: false).sendsKeyUp)
    }

    func testReadsEachSideOfAModifier() {
        let leftCommand: UInt64 = 0x10_0008, rightCommand: UInt64 = 0x10_0010
        XCTAssertEqual(MacKeys.modifierIsDown(keyCode: 55, flags: leftCommand, wasDown: false), true)
        XCTAssertEqual(MacKeys.modifierIsDown(keyCode: 55, flags: rightCommand, wasDown: true), false)
        XCTAssertEqual(MacKeys.modifierIsDown(keyCode: 55, flags: 0, wasDown: true), false)
        XCTAssertNil(MacKeys.modifierIsDown(keyCode: 0, flags: 0, wasDown: false))
    }

    func testAddressKeepsThePasscodeOutOfTheSavedOrigin() {
        XCTAssertEqual(HostAddress("10.0.0.2")?.url, "http://10.0.0.2:7445/")
        XCTAssertEqual(HostAddress("http://10.0.0.2:7445/t/A3K9M7")?.origin, "http://10.0.0.2:7445")
        XCTAssertNil(HostAddress("file:///etc/hosts"))
        XCTAssertNil(HostAddress("한글"))
    }
}
