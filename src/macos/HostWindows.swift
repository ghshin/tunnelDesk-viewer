import AppKit
import WebKit

/// 키 가로채기에서 창 관리에 필요한 부분. 테스트에서는 기록만 하는 것으로 바꾼다.
protocol KeyDestination: AnyObject {
    var hostIsMac: Bool { get set }
    var remoteInFront: Bool { get }
    func releaseHeldKeys()
    func setRemoteShowing(_ showing: Bool)
    func setViewerFocused(_ focused: Bool)
}

extension KeyCapture: KeyDestination {}

/// 접속 목록 창과 원격 모니터마다 하나씩 여는 창을 관리하고, 키를 맨 앞 창의 호스트로만 보낸다.
///
/// Windows용은 창마다 프로세스를 따로 띄우지만 macOS에서는 키 가로채기가 앱에 하나뿐이라 한 앱이 모든 창을 맡는다.
final class HostWindows: NSObject {
    let store: HostStore
    let dataStore: WKWebsiteDataStore
    let capture: KeyDestination
    let isKeyWindow: (NSWindow) -> Bool
    private(set) var viewers: [ViewerController] = []
    /// 키를 받는 호스트. 대화 상자나 접속 목록이 앞에 있는 동안에도 눌린 키를 놓을 수 있게 그대로 둔다.
    private(set) weak var active: ViewerController?
    private(set) lazy var list = HostListWindow(store: store, onOpen: { [weak self] in self?.open($0) },
                                                onRename: { [weak self] in self?.showNames() },
                                                onRemove: { [weak self] in self?.remove($0) })
    private var pendingForgets = 0
    private var onForgotten: (() -> Void)?

    init(store: HostStore = HostStore(), dataStore: WKWebsiteDataStore = .default(),
         capture: KeyDestination = KeyCapture.shared, isKeyWindow: @escaping (NSWindow) -> Bool = { $0.isKeyWindow }) {
        self.store = store
        self.dataStore = dataStore
        self.capture = capture
        self.isKeyWindow = isKeyWindow
        super.init()
        for name in [NSWindow.didBecomeKeyNotification, NSWindow.didResignKeyNotification,
                     NSWindow.didMiniaturizeNotification, NSWindow.didDeminiaturizeNotification] {
            NotificationCenter.default.addObserver(self, selector: #selector(focusChanged), name: name, object: nil)
        }
    }

    /// 메뉴가 다룰 창. 접속 목록이 앞에 있으면 없다.
    var focused: ViewerController? { viewers.first(where: \.hasKeyboard) }

    // MARK: - 열기

    func showList() { list.show() }

    func open(_ address: HostAddress) {
        store.markRecent(address.origin) // 직접 골랐을 때만 넣는다. 새로 고침은 지운 호스트를 되살리지 않는다
        let viewer = show(address)
        // 소리가 나던 창을 닫고 다시 골랐으면 이 창에서 소리가 나게 한다. 사용자가 직접 끈 창이 있으면 켜지 않는다.
        if viewers.allSatisfy({ $0.origin != address.origin || $0.isMutedAsExtra }) { viewer.setMuted(false) }
        showNames()
        list.close()
    }

    func openDisplay(_ display: RemoteDisplay, of viewer: ViewerController) {
        guard let address = HostAddress(display.url), address.origin == viewer.origin else { return }
        // 아직 어느 모니터인지 정해지지 않은 창이면 그 창에서 연다. 새 창을 열면 두 창이 같은 모니터가 될 수 있다.
        if viewer.isDisplayUnknown, window(showing: display.url) == nil { viewer.connect(address) } else { show(address) }
        showNames()
    }

    /// 주소에 맞는 창을 앞으로 가져오거나 새로 연다.
    @discardableResult
    private func show(_ address: HostAddress) -> ViewerController {
        let url = HostAddress.reloadURL(address.url, origin: address.origin)
        let namesDisplay = url != address.origin + "/"
        let sameHost = viewers.filter { $0.origin == address.origin }
        let found = namesDisplay
            ? window(showing: url) ?? sameHost.first { $0.isDisplayUnknown && !$0.isRemoteShowing }
            : sameHost.first { $0 === active } ?? sameHost.first(where: \.isRemoteShowing) ?? sameHost.first
        guard let viewer = found else {
            // 같은 호스트의 창이 이미 있으면 소리가 겹쳐 나지 않게 끈 채 연다.
            let viewer = ViewerController(origin: address.origin, isMutedAsExtra: !sameHost.isEmpty, owner: self)
            viewers.append(viewer)
            viewer.show()
            viewer.connect(address)
            return viewer
        }
        viewer.show()
        let carriesPasscode = address.url != url
        if carriesPasscode || (namesDisplay && viewer.url != url) { viewer.connect(address) } else if !viewer.isRemoteShowing { viewer.reload() }
        return viewer
    }

    /// 같은 모니터를 두 창에서 열면 접속 화면이 먼저 연 창을 끊으므로 이미 열린 창을 찾는다.
    /// 접속 화면에서 모니터를 바꾸면 끊긴 창과 나오는 창의 주소가 같을 수 있어, 나오는 창을 먼저 고른다.
    private func window(showing url: String) -> ViewerController? {
        let opened = viewers.filter { $0.url == url }
        return opened.first(where: \.isRemoteShowing) ?? opened.first
    }

    func viewerClosed(_ viewer: ViewerController) {
        if active === viewer { capture.releaseHeldKeys() } // 이 호스트로 보낼 수 있을 때 먼저 뗀다
        viewers.removeAll { $0 === viewer }
        if active === viewer { active = nil }
        syncCapture()
    }

    // MARK: - 이름

    func viewer(_ viewer: ViewerController, learnedName name: String) {
        store.learnName(name, of: viewer.origin)
        showNames()
    }

    func showNames() {
        viewers.forEach { $0.showTitle(host: store.label(of: $0.origin)) }
        list.refresh()
    }

    // MARK: - 키를 받을 호스트

    func viewerStateChanged() { syncCapture() }

    @objc private func focusChanged() {
        syncCapture()
        DispatchQueue.main.async { [weak self] in self?.syncCapture() } // 어느 창이 앞인지 정해진 뒤 한 번 더
    }

    private func syncCapture() {
        let focused = focused
        if let focused, focused !== active {
            capture.releaseHeldKeys() // 누른 채 창을 바꿔도 이전 호스트에 키가 남지 않게 한다
            active = focused
        }
        capture.hostIsMac = active?.hostIsMac ?? false
        capture.setRemoteShowing(active?.isRemoteShowing ?? false)
        capture.setViewerFocused(focused != nil)
        focused?.presentAlerts()
    }

    // MARK: - 로그인

    func signOut(_ viewer: ViewerController) {
        if viewer.confirmSignOut() { forgetLogin(of: viewer.origin) }
    }

    private func remove(_ origin: String) {
        forgetLogin(of: origin)
        store.remove(origin)
        showNames()
    }

    /// 로그인 쿠키에는 접속 코드가 들어 있고 캐시에도 코드가 든 주소가 남을 수 있다.
    /// 쿠키는 이 호스트의 것만, 접속에 필요 없는 캐시는 모두 지운다.
    func forgetLogin(of origin: String) {
        pendingForgets += 1
        let host = Self.cookieHost(URL(string: origin)?.host)
        let cookies = dataStore.httpCookieStore
        cookies.getAllCookies { [self] all in
            let group = DispatchGroup()
            for cookie in all where Self.cookieHost(cookie.domain) == host {
                group.enter()
                cookies.delete(cookie) { group.leave() }
            }
            group.enter()
            dataStore.removeData(ofTypes: [WKWebsiteDataTypeDiskCache, WKWebsiteDataTypeMemoryCache], modifiedSince: .distantPast) { group.leave() }
            group.notify(queue: .main) { [self] in
                viewers.filter { $0.origin == origin }.forEach { $0.reload() } // 다시 열어야 연결이 끊긴다
                pendingForgets -= 1
                if pendingForgets == 0 { onForgotten?() }
            }
        }
    }

    private static func cookieHost(_ name: String?) -> String {
        (name ?? "").trimmingCharacters(in: CharacterSet(charactersIn: ".[]")).lowercased()
    }

    /// 지우는 중에 앱이 끝나면 접속 코드가 든 쿠키가 남을 수 있다. 지울 것이 없으면 true, 있으면 다 지운 뒤 부른다.
    func finishForgetting(_ completion: @escaping () -> Void) -> Bool {
        if pendingForgets == 0 { return true }
        onForgotten = completion
        return false
    }
}
