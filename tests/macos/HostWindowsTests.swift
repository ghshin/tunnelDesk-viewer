import AppKit
import Network
import WebKit
import XCTest
@testable import TunnelDeskViewer

/// 가짜 호스트 하나에 이름이 다른 주소(127.0.0.1, localhost)로 접속해 두 호스트처럼 쓴다.
final class HostWindowsTests: XCTestCase {
    private let suite = "TunnelDeskViewerTests.HostWindows"
    private var defaults: UserDefaults!
    private var store: HostStore!
    private var windows: HostWindows!
    private var server: FakeHost!
    private var capture: FakeCapture!
    private var keyWindow: NSWindow?
    private var first: HostAddress { HostAddress("http://127.0.0.1:\(server.port)")! }
    private var second: HostAddress { HostAddress("http://localhost:\(server.port)")! }

    override func setUpWithError() throws {
        ViewerController.bridgeURL = URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent().appendingPathComponent("../../src/core/page-bridge.js")
        _ = NSApplication.shared
        defaults = UserDefaults(suiteName: suite)
        defaults.removePersistentDomain(forName: suite)
        store = HostStore(defaults: defaults)
        server = try FakeHost()
        capture = FakeCapture()
        windows = HostWindows(store: store, dataStore: .nonPersistent(), capture: capture, isKeyWindow: { [unowned self] in $0 === keyWindow })
        capture.onRelease = { [unowned self] in windows.active?.origin }
    }

    override func tearDown() {
        keyWindow = nil
        windows.viewers.forEach { $0.window.close() }
        windows.list.close()
        server.stop()
        defaults.removePersistentDomain(forName: suite)
    }

    private func wait(_ what: String, _ condition: @escaping () -> Bool) {
        let end = Date().addingTimeInterval(10)
        while !condition() && Date() < end { RunLoop.main.run(until: Date().addingTimeInterval(0.02)) }
        XCTAssertTrue(condition(), what)
    }

    private func focus(_ window: NSWindow?) {
        keyWindow = window
        NotificationCenter.default.post(name: NSWindow.didBecomeKeyNotification, object: window)
    }

    private func openBoth() {
        windows.open(first)
        windows.open(second)
        wait("원격 화면이 나온다") { self.windows.viewers.allSatisfy(\.isRemoteShowing) }
    }

    private func copyOnHost(_ viewer: ViewerController, _ text: String) -> String {
        var answer: String?
        viewer.webView.callAsyncJavaScript("try { await navigator.clipboard.writeText(text); return 'ok' } catch { return 'denied' }",
                                           arguments: ["text": text], in: nil, in: .page) { answer = (try? $0.get()) as? String }
        wait("복사 요청에 답한다") { answer != nil }
        return answer ?? ""
    }

    private func cookieHosts() -> Set<String> {
        var hosts: Set<String>?
        windows.dataStore.httpCookieStore.getAllCookies { hosts = Set($0.map(\.domain)) }
        wait("쿠키를 읽는다") { hosts != nil }
        return hosts ?? []
    }

    func testEachHostHasOneWindowAndTheHostNamesIt() {
        windows.open(first)
        windows.open(second)
        XCTAssertEqual(windows.viewers.map(\.origin), [first.origin, second.origin])
        wait("원격 화면이 나온다") { self.windows.viewers.allSatisfy(\.isRemoteShowing) }
        wait("호스트가 알려 준 이름이 제목이 된다") { self.windows.viewers.allSatisfy { $0.window.title == "FAKE-PC" } }
        XCTAssertTrue(windows.viewers.allSatisfy(\.hostIsMac))

        let loads = server.pageLoads
        windows.open(first)
        XCTAssertEqual(windows.viewers.count, 2)
        XCTAssertEqual(store.hosts.map(\.origin), [first.origin, second.origin])
        RunLoop.main.run(until: Date().addingTimeInterval(0.3))
        XCTAssertEqual(server.pageLoads, loads, "보고 있는 원격 화면을 끊지 않는다")
    }

    func testAnAddressWithAPasscodeSignsInAgainInTheSameWindow() {
        windows.open(first)
        wait("원격 화면이 나온다") { self.windows.viewers[0].isRemoteShowing }
        windows.open(HostAddress(first.origin + "/t/A3K9M7")!)
        wait("접속 코드가 든 주소를 연다") { self.server.paths.contains("/t/A3K9M7") }
        XCTAssertEqual(windows.viewers.count, 1)
        XCTAssertEqual(store.hosts.map(\.origin), [first.origin])
        XCTAssertFalse((defaults.stringArray(forKey: "Hosts") ?? []).joined().contains("A3K9M7"))
    }

    func testForgettingOneHostKeepsTheOtherSignedIn() {
        windows.open(first)
        windows.open(second)
        wait("원격 화면이 나온다") { self.windows.viewers.allSatisfy(\.isRemoteShowing) }
        XCTAssertEqual(cookieHosts(), ["127.0.0.1", "localhost"])
        let loads = server.pageLoads
        var isDone = false
        windows.forgetLogin(of: first.origin)
        XCTAssertFalse(windows.finishForgetting { isDone = true }, "지우는 중에는 앱이 끝나지 않고 기다린다")
        wait("로그인을 다 지운다") { isDone }
        wait("로그아웃한 창만 새로 고친다") { self.server.pageLoads == loads + 1 }
        XCTAssertTrue(server.lastPageHost.hasPrefix("127.0.0.1"))
        XCTAssertFalse(server.lastPageHadCookie)
        XCTAssertTrue(cookieHosts().contains("localhost"))
        XCTAssertTrue(windows.finishForgetting {}, "지울 것이 없으면 바로 끝난다")
    }

    func testClosingAWindowDisconnectsOnlyThatHost() {
        windows.open(first)
        windows.open(second)
        wait("원격 화면이 나온다") { self.windows.viewers.allSatisfy(\.isRemoteShowing) }
        let closed = windows.viewers[0].webView
        windows.viewers[0].window.close()
        XCTAssertEqual(windows.viewers.map(\.origin), [second.origin])
        var body: String?
        wait("닫은 창의 원격 화면이 끝난다") {
            closed.evaluateJavaScript("document.body.innerHTML") { result, _ in body = result as? String }
            return body == ""
        }
        XCTAssertTrue(windows.viewers[0].isRemoteShowing)
        XCTAssertNil(closed.window.flatMap { $0.isVisible ? $0 : nil })
    }

    func testTheListShowsHostsAndOpensTheSelectedOne() throws {
        [first.origin, second.origin].forEach(store.markRecent)
        store.rename(second.origin, to: "회사")
        windows.showList()
        let content = try XCTUnwrap(windows.list.window.contentView)
        let table = try XCTUnwrap(descendants(of: content).compactMap { $0 as? NSTableView }.first)
        XCTAssertEqual(table.numberOfRows, 2)
        XCTAssertEqual(table.selectedRow, 0)
        let name = try XCTUnwrap((table.view(atColumn: 0, row: 0, makeIfNecessary: true) as? NSTableCellView)?.textField)
        XCTAssertEqual(name.stringValue, "회사")

        table.selectRowIndexes([1], byExtendingSelection: false)
        let connect = descendants(of: content).compactMap { $0 as? NSButton }.first { $0.title == Strings.connect }
        try XCTUnwrap(connect).performClick(nil)
        XCTAssertEqual(windows.viewers.map(\.origin), [first.origin])
        XCTAssertFalse(windows.list.window.isVisible)
        XCTAssertEqual(store.hosts.map(\.origin), [first.origin, second.origin])
    }

    func testRenamingInTheListChangesTheWindowTitle() throws {
        windows.open(first)
        wait("호스트가 알려 준 이름이 나온다") { self.windows.viewers[0].window.title == "FAKE-PC" }
        windows.showList()
        let table = try XCTUnwrap(descendants(of: windows.list.window.contentView!).compactMap { $0 as? NSTableView }.first)
        table.editColumn(0, row: 0, with: nil, select: true)
        let editor = try XCTUnwrap(windows.list.window.firstResponder as? NSTextView)
        editor.insertText("회사 PC", replacementRange: NSRange(location: 0, length: editor.string.utf16.count))
        editor.doCommand(by: #selector(NSResponder.insertNewline(_:)))
        XCTAssertEqual(store.hosts.first?.name, "회사 PC")
        XCTAssertEqual(windows.viewers[0].window.title, "회사 PC")
        XCTAssertTrue(windows.list.window.isVisible, "이름을 고치는 Enter는 연결하지 않는다")

        table.editColumn(0, row: 0, with: nil, select: true)
        let second = try XCTUnwrap(windows.list.window.firstResponder as? NSTextView)
        second.insertText("취소할 이름", replacementRange: NSRange(location: 0, length: second.string.utf16.count))
        second.doCommand(by: #selector(NSResponder.cancelOperation(_:)))
        XCTAssertEqual(store.hosts.first?.name, "회사 PC")
        XCTAssertTrue(windows.list.window.isVisible, "이름을 고치는 Esc는 창을 닫지 않는다")
    }

    func testSwitchingWindowsReleasesKeysOnThePreviousHostFirst() {
        openBoth()
        let (a, b) = (windows.viewers[0], windows.viewers[1])
        focus(a.window)
        XCTAssertTrue(windows.active === a && capture.focused && capture.remoteShowing)
        capture.released.removeAll()
        focus(b.window)
        XCTAssertEqual(capture.released, [first.origin])
        XCTAssertTrue(windows.active === b)
        focus(windows.list.window)
        XCTAssertFalse(capture.focused, "목록이 앞에 있으면 키를 가로채지 않는다")
        XCTAssertTrue(windows.active === b, "누른 키의 뗌은 원래 호스트로 간다")
    }

    func testClosingTheActiveWindowReleasesItsKeysAndForgetsIt() {
        openBoth()
        let a = windows.viewers[0]
        focus(a.window)
        capture.released.removeAll()
        a.window.close() // 닫히는 동안에도 아직 키를 받는 창이다
        XCTAssertEqual(capture.released, [first.origin])
        XCTAssertNil(windows.active)
        XCTAssertFalse(capture.focused || capture.remoteShowing)
    }

    func testOnlyTheHostInFrontMayWriteTheClipboard() {
        // 이 Mac의 클립보드를 건드리지 않게 거절되는 경우만 확인한다.
        openBoth()
        let (a, b) = (windows.viewers[0], windows.viewers[1])
        focus(a.window)
        XCTAssertEqual(copyOnHost(b, "뒤 창"), "denied")
        focus(windows.list.window)
        XCTAssertEqual(copyOnHost(a, "목록이 앞"), "denied")
    }

    func testAFailureWaitsUntilItsWindowIsInFront() {
        openBoth()
        let (a, b) = (windows.viewers[0], windows.viewers[1])
        focus(b.window)
        let failure = NSError(domain: NSURLErrorDomain, code: NSURLErrorTimedOut)
        a.webView(a.webView, didFailProvisionalNavigation: nil, withError: failure)
        XCTAssertNil(a.window.attachedSheet)
        XCTAssertTrue(capture.focused && capture.remoteShowing, "다른 호스트로 가는 키를 멈추지 않는다")
        focus(a.window)
        wait("앞에 오면 알린다") { a.window.attachedSheet != nil }
        XCTAssertNil(b.window.attachedSheet)
        windows.open(first) // 목록에서 다시 골랐다
        wait("다시 연결하면 알림이 닫힌다") { a.window.attachedSheet == nil && a.isRemoteShowing }
    }

    func testTheTypedNameStaysWithItsHostWhenConnectingWhileEditing() throws {
        [first.origin, second.origin].forEach(store.markRecent) // 목록 순서: second, first
        windows.showList()
        let content = try XCTUnwrap(windows.list.window.contentView)
        let table = try XCTUnwrap(descendants(of: content).compactMap { $0 as? NSTableView }.first)
        table.selectRowIndexes([1], byExtendingSelection: false)
        table.editColumn(0, row: 1, with: nil, select: true)
        let editor = try XCTUnwrap(windows.list.window.firstResponder as? NSTextView)
        editor.insertText("회사 PC", replacementRange: NSRange(location: 0, length: editor.string.utf16.count))
        store.learnName("SECOND", of: second.origin)
        windows.showNames() // 고치는 중에 다른 호스트가 이름을 알려 왔다
        XCTAssertEqual(editor.string, "회사 PC")
        let connect = descendants(of: content).compactMap { $0 as? NSButton }.first { $0.title == Strings.connect }
        try XCTUnwrap(connect).performClick(nil)
        XCTAssertEqual(windows.viewers.map(\.origin), [first.origin])
        XCTAssertEqual(store.hosts, [SavedHost(origin: first.origin, name: "회사 PC"), SavedHost(origin: second.origin, name: "SECOND")])
    }

    private func descendants(of view: NSView) -> [NSView] { [view] + view.subviews.flatMap(descendants) }
}

private final class FakeCapture: KeyDestination {
    var hostIsMac = false
    var remoteInFront: Bool { remoteShowing }
    var onRelease: () -> String? = { nil }
    private(set) var remoteShowing = false
    private(set) var focused = false
    var released: [String] = []
    func releaseHeldKeys() { released.append(onRelease() ?? "없음") }
    func setRemoteShowing(_ showing: Bool) { remoteShowing = showing }
    func setViewerFocused(_ focused: Bool) { self.focused = focused }
}

/// 접속 화면의 상태만 흉내 내는 HTTP 서버.
private final class FakeHost {
    private let listener: NWListener
    private let lock = NSLock()
    private var requests: [(path: String, host: String, hasCookie: Bool)] = []
    var port: UInt16 { listener.port!.rawValue }
    private var pages: [(path: String, host: String, hasCookie: Bool)] {
        lock.withLock { requests.filter { $0.path == "/" || $0.path.hasPrefix("/t/") } }
    }
    var paths: [String] { pages.map(\.path) }
    var pageLoads: Int { pages.count }
    var lastPageHost: String { pages.last?.host ?? "" }
    var lastPageHadCookie: Bool { pages.last?.hasCookie ?? false }

    private static let page = """
    <!doctype html><div id="viewer">remote</div><div id="connection" hidden></div>
    <script>window.__trInitialStatus = { platform: 'macos', name: 'FAKE-PC', displays: [] };</script>
    """

    init() throws {
        listener = try NWListener(using: .tcp)
        let ready = DispatchSemaphore(value: 0)
        listener.stateUpdateHandler = { if case .ready = $0 { ready.signal() } }
        listener.newConnectionHandler = { [weak self] connection in
            connection.start(queue: .global())
            connection.receive(minimumIncompleteLength: 1, maximumLength: 65536) { data, _, _, _ in
                let lines = String(decoding: data ?? Data(), as: UTF8.self).components(separatedBy: "\r\n")
                let header = { (name: String) in lines.first { $0.lowercased().hasPrefix(name + ":") }.map { String($0.dropFirst(name.count + 2)) } }
                let path = lines[0].split(separator: " ").dropFirst().first.map(String.init) ?? ""
                self?.lock.withLock { self?.requests.append((path, header("host") ?? "", header("cookie") != nil)) }
                let answer = "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nSet-Cookie: tr_direct=x; Path=/; Max-Age=600\r\n"
                    + "Content-Length: \(Self.page.utf8.count)\r\nConnection: close\r\n\r\n\(Self.page)"
                connection.send(content: Data(answer.utf8), completion: .contentProcessed { _ in connection.cancel() })
            }
        }
        listener.start(queue: .global())
        ready.wait()
    }

    func stop() { listener.cancel() }
}
