import XCTest
@testable import TunnelDeskViewer

final class HostStoreTests: XCTestCase {
    private let suite = "TunnelDeskViewerTests.HostStore"
    private var defaults: UserDefaults!
    private var store: HostStore!
    private let office = "http://10.0.0.2:7445", mac = "http://10.0.0.3:7445"

    override func setUp() {
        defaults = UserDefaults(suiteName: suite)
        defaults.removePersistentDomain(forName: suite)
        store = HostStore(defaults: defaults)
    }

    override func tearDown() { defaults.removePersistentDomain(forName: suite) }

    func testStartsEmpty() { XCTAssertEqual(store.hosts, []) }

    func testPutsTheLastChosenHostFirstWithoutDuplicates() {
        [office, mac, office].forEach(store.markRecent)
        XCTAssertEqual(store.hosts.map(\.origin), [office, mac])
        XCTAssertEqual(HostStore(defaults: defaults).hosts, store.hosts) // 앱을 다시 켜도 남는다
    }

    func testTheHostsOwnNameNeverReplacesTheUsersName() {
        store.markRecent(office)
        XCTAssertEqual(store.label(of: office), "10.0.0.2:7445")
        store.learnName("OFFICE-PC", of: office)
        XCTAssertEqual(store.label(of: office), "OFFICE-PC")
        store.rename(office, to: "  회사 \u{1F5A5}\n PC ")
        store.learnName("OFFICE-PC", of: office)
        XCTAssertEqual(store.label(of: office), "회사 \u{1F5A5}  PC")
        store.rename(office, to: "")
        XCTAssertEqual(store.label(of: office), "10.0.0.2:7445")
    }

    func testDoesNotRememberAHostThatWasRemoved() {
        [office, mac].forEach(store.markRecent)
        store.remove(office)
        store.learnName("OFFICE-PC", of: office)
        XCTAssertEqual(store.hosts.map(\.origin), [mac])
    }

    func testMovesTheSingleAddressOfEarlierVersionsIntoTheList() {
        defaults.set(office, forKey: "Address")
        XCTAssertEqual(store.hosts.map(\.origin), [office])
        store.remove(office)
        XCTAssertEqual(store.hosts, [])
        XCTAssertNil(defaults.string(forKey: "Address")) // 지운 주소가 되살아나지 않는다
    }

    func testIgnoresDamagedLinesAndPasscodes() {
        defaults.set(["garbage", "http://10.0.0.2:7445/t/A3K9M7\tOffice", "\(mac)\tMac"], forKey: "Hosts")
        XCTAssertEqual(store.hosts, [SavedHost(origin: mac, name: "Mac")])
    }
}
