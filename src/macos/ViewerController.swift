// 창 관리와 이동 규칙의 일부는 cokactail-viewer(https://github.com/kstost/cokactail-viewer, AGPL-3.0)를 고쳐 썼다.
import AppKit
import ViewerCore
import WebKit

struct HostAddress {
    let url: String
    let origin: String

    init?(_ text: String) {
        var url = [CChar](repeating: 0, count: Int(VIEWER_MAX_ADDRESS))
        var origin = url
        guard viewerParseAddress(text, &url, &origin) else { return nil }
        self.url = String(cString: url)
        self.origin = String(cString: origin)
    }

    /// 다시 열 주소. 보던 원격 모니터만 남기고 접속 코드는 버린다.
    static func reloadURL(_ current: String, origin: String) -> String {
        var url = [CChar](repeating: 0, count: Int(VIEWER_MAX_ADDRESS))
        return viewerReloadUrl(current, origin, &url) ? String(cString: url) : origin + "/"
    }
}

struct RemoteDisplay: Equatable {
    let url: String
    let label: String

    private static let maxCount = 16
    private static let maxLabel = 128

    /// 접속 화면이 보낸 (번호, 이름)의 나열. 믿을 수 없는 값이라 형식이 다른 번호는 버린다.
    static func list(_ fields: [String], origin: String) -> [RemoteDisplay] {
        stride(from: 0, to: min(fields.count, 2 * maxCount) - 1, by: 2).compactMap { i in
            var url = [CChar](repeating: 0, count: Int(VIEWER_MAX_ADDRESS))
            guard viewerDisplayUrl(origin, fields[i], &url) else { return nil }
            let label = fields[i + 1].unicodeScalars.filter { $0.properties.generalCategory != .control }.prefix(maxLabel)
            return RemoteDisplay(url: String(cString: url), label: String(String.UnicodeScalarView(label)))
        }
    }
}

/// 창 하나와 그 창이 보는 원격 모니터 하나. 여러 창 사이의 일은 HostWindows가 맡는다.
final class ViewerController: NSObject, WKNavigationDelegate, WKUIDelegate, WKDownloadDelegate, NSWindowDelegate, WKScriptMessageHandler {
    let window: NSWindow
    let webView: WKWebView
    let origin: String
    /// 이 창이 보는 원격 모니터의 주소. 접속 코드는 들어 있지 않다.
    private(set) var url: String
    private(set) var displays: [RemoteDisplay] = []
    private(set) var isMuted: Bool
    /// 같은 호스트의 두 번째 창이라 소리를 끈 채 열었고, 그 뒤로 소리를 바꾼 적이 없다.
    private(set) var isMutedAsExtra: Bool
    var isDisplayUnknown: Bool { url == origin + "/" }
    private var urlObservation: NSKeyValueObservation?
    private(set) var isRemoteShowing = false
    private(set) var hostIsMac = false
    private weak var owner: HostWindows?
    private var pasteAllowedUntil: TimeInterval = 0
    private var loadFailure: String? // 아직 알리지 않은 연결 실패
    private var downloadFailures: [String] = []
    private var retryAlert: NSAlert?
    private var lastPageCrash: TimeInterval = -.infinity
    /// 붙여넣기 키를 누른 뒤 화면이 클립보드를 요청할 때까지 허용하는 시간.
    private static let pasteWindow: TimeInterval = 1
    private static let crashWindow: TimeInterval = 15
    private static let maxClipboardBytes = 16 * 1024 * 1024

    init(origin: String, isMutedAsExtra: Bool, owner: HostWindows) {
        self.origin = origin
        self.isMutedAsExtra = isMutedAsExtra
        isMuted = isMutedAsExtra
        url = origin + "/"
        self.owner = owner
        let configuration = WKWebViewConfiguration()
        configuration.websiteDataStore = owner.dataStore
        configuration.mediaTypesRequiringUserActionForPlayback = []
        configuration.preferences.isElementFullscreenEnabled = true
        configuration.preferences.javaScriptCanOpenWindowsAutomatically = false
        let frame = NSRect(x: 0, y: 0, width: 1280, height: 800)
        webView = WKWebView(frame: frame, configuration: configuration)
        window = NSWindow(contentRect: frame, styleMask: [.titled, .closable, .miniaturizable, .resizable],
                          backing: .buffered, defer: false)
        super.init()

        let content = configuration.userContentController
        content.add(WeakMessageHandler(self), name: "viewer")
        content.add(WeakMessageHandler(self), name: "trvStats")
        for script in [StreamMonitor.script, Self.focusFix, Self.bridgeScript] {
            content.addUserScript(WKUserScript(source: script, injectionTime: .atDocumentStart, forMainFrameOnly: true))
        }
        webView.navigationDelegate = self
        webView.uiDelegate = self
        webView.allowsMagnification = false
        // 접속 화면에서 모니터를 바꾸면 주소만 바뀐다. 새로 고쳐도 보던 모니터가 나오게 기억한다.
        urlObservation = webView.observe(\.url) { [weak self] webView, _ in
            guard let self, let current = webView.url?.absoluteString, viewerIsSameOrigin(current, self.origin) else { return }
            self.url = HostAddress.reloadURL(current, origin: self.origin)
            self.owner?.showNames()
        }

        window.contentView = webView
        window.delegate = self
        window.isReleasedWhenClosed = false
        window.collectionBehavior.insert(.fullScreenPrimary)
        window.center()
        // 창의 위치는 한 창만 저장할 수 있다. 나머지는 저장된 위치에서 조금 옮겨 연다.
        if !window.setFrameAutosaveName(Self.frameName) {
            window.setFrameUsingName(Self.frameName)
            window.setFrameOrigin(NSPoint(x: window.frame.minX + Self.cascadeOffset, y: window.frame.minY - Self.cascadeOffset))
        }
    }

    private static let frameName = "ViewerWindow"
    private static let cascadeOffset: CGFloat = 28
    static var bridgeURL = Bundle.main.url(forResource: "page-bridge", withExtension: "js")

    private static let bridgeScript: String = {
        guard let url = bridgeURL, let script = try? String(contentsOf: url, encoding: .utf8) else {
            fatalError("page-bridge.js가 앱 안에 없습니다.")
        }
        return script
    }()

    /// WebKit은 포커스가 없는 입력칸에 setSelectionRange()를 쓰면 포커스를 옮겨 접속 코드 입력을 막는다.
    private static let focusFix = """
    document.addEventListener('DOMContentLoaded', () => {
      const field = document.getElementById('softKeyboard');
      const original = field?.setSelectionRange;
      if (original) field.setSelectionRange = (...args) => {
        if (document.activeElement === field) original.apply(field, args);
      };
    });
    """

    // MARK: - 연결

    func show() {
        if window.isMiniaturized { window.deminiaturize(nil) }
        window.makeKeyAndOrderFront(nil)
        window.makeFirstResponder(webView)
    }

    /// 접속 코드가 든 주소는 한 번만 쓴다. 다시 열 때는 코드가 없는 주소를 연다.
    func connect(_ address: HostAddress) {
        guard address.origin == origin, let url = URL(string: address.url) else { return }
        loadFailure = nil
        if let sheet = retryAlert?.window { sheet.sheetParent?.endSheet(sheet) } // 목록에서 다시 골랐다
        self.url = HostAddress.reloadURL(address.url, origin: origin)
        displays = [] // 새 화면이 다시 알려 준다. 로그아웃한 뒤 예전 목록이 메뉴에 남지 않게 한다
        setRemoteShowing(false)
        webView.load(URLRequest(url: url))
        window.makeFirstResponder(webView)
    }

    func reload() { HostAddress(url).map(connect) }

    func setMuted(_ muted: Bool) {
        isMuted = muted
        isMutedAsExtra = false
        postMute()
    }

    private func postMute() { post("mute\t\(isMuted ? 1 : 0)") }

    func showTitle(host: String) {
        let display = displays.count > 1 ? displays.first { $0.url == url }?.label : nil
        window.title = [host, display].compactMap { $0 }.joined(separator: " - ")
    }

    func confirmSignOut() -> Bool {
        let alert = NSAlert()
        alert.messageText = Strings.signOutConfirm
        alert.informativeText = Strings.signOutHint
        alert.addButton(withTitle: Strings.signOut)
        alert.addButton(withTitle: Strings.cancel)
        return ask(alert) == .alertFirstButtonReturn
    }

    private func setRemoteShowing(_ showing: Bool) {
        isRemoteShowing = showing
        owner?.viewerStateChanged()
    }

    private func ask(_ alert: NSAlert) -> NSApplication.ModalResponse {
        KeyCapture.shared.beginSuspend("dialog")
        defer { KeyCapture.shared.endSuspend("dialog") }
        return alert.runModal()
    }

    // MARK: - 화면과 주고받기

    func send(_ forward: ViewerForward) {
        let name = String(cString: viewerKeyCodeName(forward.code))
        post("key\t\(forward.down ? "down" : "up")\t\(name)\t\(forward.modifiers)\t\(forward.repeat ? 1 : 0)")
    }

    /// 여러 호스트에 접속해 있어도 맨 앞의 원격 화면만 이 Mac의 클립보드를 쓴다.
    private var isInFront: Bool { owner?.active === self && hasKeyboard && owner?.capture.remoteInFront == true }

    func allowPaste() { pasteAllowedUntil = ProcessInfo.processInfo.systemUptime + Self.pasteWindow }

    func sendCtrlAltDel() {
        guard isInFront else { return }
        for key in ["down\tControlLeft\t2", "down\tAltLeft\t6", "down\tDelete\t6", "up\tDelete\t6", "up\tAltLeft\t2", "up\tControlLeft\t0"] {
            post("key\t\(key)\t0")
        }
    }

    private func post(_ message: String) {
        guard let data = try? JSONEncoder().encode([message]), let json = String(data: data, encoding: .utf8) else { return }
        webView.evaluateJavaScript("window.__viewerReceive?.(\(json)[0])", completionHandler: nil)
    }

    func userContentController(_ controller: WKUserContentController, didReceive message: WKScriptMessage) {
        let source = message.frameInfo.securityOrigin
        guard message.frameInfo.isMainFrame, viewerIsSameOrigin(Self.text(of: source), origin) else { return }
        if message.name == "trvStats" {
            if let body = message.body as? [String: Any], let line = body["line"] as? String { Log.write(String(line.prefix(1200))) }
            return
        }
        guard let text = message.body as? String else { return }
        let parts = text.split(separator: "\t", maxSplits: 2, omittingEmptySubsequences: false).map(String.init)
        switch (parts[0], parts.count) {
        case ("state", 3):
            hostIsMac = parts[2] == "mac"
            postMute() // 새로 연 화면은 소리가 켜져 있다
            setRemoteShowing(parts[1] == "remote")
        case ("displays", _):
            displays = RemoteDisplay.list(text.split(separator: "\t", omittingEmptySubsequences: false).dropFirst().map(String.init), origin: origin)
            owner?.showNames()
        case ("host", 2...):
            owner?.viewer(self, learnedName: parts.dropFirst().joined(separator: " "))
        case ("write", 3):
            let allowed = isInFront && parts[2].utf8.count <= Self.maxClipboardBytes
            if allowed {
                NSPasteboard.general.clearContents()
                NSPasteboard.general.setString(parts[2], forType: .string)
            }
            post("clipboard\t\(parts[1])\t\(allowed ? "ok" : "denied")\t")
        case ("read", 2):
            let allowed = isInFront && ProcessInfo.processInfo.systemUptime <= pasteAllowedUntil
            let copied = allowed ? NSPasteboard.general.string(forType: .string) ?? "" : ""
            post("clipboard\t\(parts[1])\t\(allowed ? "ok" : "denied")\t\(copied.utf8.count <= Self.maxClipboardBytes ? copied : "")")
        default: break
        }
    }

    private static func text(of origin: WKSecurityOrigin) -> String {
        "\(origin.`protocol`)://\(origin.host)" + (origin.port == 0 ? "" : ":\(origin.port)")
    }

    // MARK: - 창

    /// 이 창이 키를 받는지. 화면이 전체 화면을 요청하면 webView는 다른 창으로 옮겨진다.
    var hasKeyboard: Bool {
        guard let owner, !window.isMiniaturized else { return false }
        return owner.isKeyWindow(window) || webView.window.map(owner.isKeyWindow) == true
    }

    func windowWillClose(_ notification: Notification) {
        window.setFrameAutosaveName("") // 다음에 여는 창이 위치를 이어서 저장한다
        owner?.viewerClosed(self) // 화면을 비우기 전에 눌린 키를 뗀다
        // 다른 창이 남아 있으면 앱이 끝나지 않는다. 화면을 비워 원격 연결을 바로 끊는다.
        webView.stopLoading()
        webView.loadHTMLString("", baseURL: nil)
    }

    func showStatus(_ status: KeyCapture.Status) {
        switch status {
        case .needsPermission: window.subtitle = "⚠︎ " + Strings.needsPermission
        case .secureInputBlocked: window.subtitle = "⚠︎ " + Strings.secureInput(KeyCapture.shared.secureInputHolder)
        default: window.subtitle = ""
        }
    }

    // MARK: - 이동

    func webView(_ webView: WKWebView, decidePolicyFor action: WKNavigationAction,
                 decisionHandler: @escaping (WKNavigationActionPolicy) -> Void) {
        if action.shouldPerformDownload { return decisionHandler(.download) }
        guard let url = action.request.url, action.targetFrame?.isMainFrame ?? true,
              !viewerIsSameOrigin(url.absoluteString, origin), url.scheme != "about", url.scheme != "blob" else {
            return decisionHandler(.allow)
        }
        if action.navigationType == .linkActivated { openExternally(url) }
        decisionHandler(.cancel)
    }

    func webView(_ webView: WKWebView, decidePolicyFor response: WKNavigationResponse,
                 decisionHandler: @escaping (WKNavigationResponsePolicy) -> Void) {
        let disposition = (response.response as? HTTPURLResponse)?.value(forHTTPHeaderField: "Content-Disposition") ?? ""
        let isAttachment = disposition.lowercased().hasPrefix("attachment")
        decisionHandler(isAttachment || !response.canShowMIMEType ? .download : .allow)
    }

    func webView(_ webView: WKWebView, createWebViewWith configuration: WKWebViewConfiguration,
                 for action: WKNavigationAction, windowFeatures: WKWindowFeatures) -> WKWebView? {
        if action.navigationType == .linkActivated, let url = action.request.url { openExternally(url) }
        return nil
    }

    private func openExternally(_ url: URL) {
        // 원격 화면의 링크가 다른 앱이나 파일을 열지 못하게 웹 주소만 연다.
        if url.scheme == "https" || url.scheme == "http" { NSWorkspace.shared.open(url) }
    }

    func webView(_ webView: WKWebView, didCommit navigation: WKNavigation!) { setRemoteShowing(false) }
    func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) { post("state?") }
    func webView(_ webView: WKWebView, didFail navigation: WKNavigation!, withError error: Error) { loadFailed(error) }
    func webView(_ webView: WKWebView, didFailProvisionalNavigation navigation: WKNavigation!, withError error: Error) { loadFailed(error) }

    func webViewWebContentProcessDidTerminate(_ webView: WKWebView) {
        setRemoteShowing(false)
        let now = ProcessInfo.processInfo.systemUptime
        defer { lastPageCrash = now }
        // 연달아 죽으면 끝없이 다시 열지 않고 물어본다.
        if now - lastPageCrash < Self.crashWindow { askRetry("") } else { reload() }
    }

    private func loadFailed(_ error: Error) {
        let error = error as NSError
        // 취소하거나 다운로드로 바뀐 이동은 실패가 아니다.
        let isCancelled = error.domain == NSURLErrorDomain && error.code == NSURLErrorCancelled
        let becameDownload = error.domain == "WebKitErrorDomain" && error.code == 102
        if isCancelled || becameDownload { return post("state?") } // 화면은 그대로이므로 키 전달을 이어 간다
        setRemoteShowing(false)
        askRetry(error.localizedDescription)
    }

    private func askRetry(_ reason: String) {
        loadFailure = reason
        presentAlerts()
    }

    /// 실패를 이 창에 붙여 알린다. 다른 호스트를 쓰는 중이면 키를 빼앗지 않게 이 창이 앞에 올 때까지 미룬다.
    func presentAlerts() {
        guard hasKeyboard, let parent = webView.window, parent.attachedSheet == nil else { return }
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.window.preventsApplicationTerminationWhenModal = false
        if let reason = loadFailure {
            loadFailure = nil
            alert.messageText = Strings.loadFailed
            alert.informativeText = [Strings.loadFailedHint, reason].filter { !$0.isEmpty }.joined(separator: "\n\n")
            [Strings.retry, Strings.otherHost, Strings.cancel].forEach { alert.addButton(withTitle: $0) }
            retryAlert = alert
            alert.beginSheetModal(for: parent) { [weak self] response in
                self?.retryAlert = nil
                DispatchQueue.main.async { // 시트가 닫힌 뒤에 창을 바꾼다
                    if response == .alertFirstButtonReturn { self?.reload() }
                    if response == .alertSecondButtonReturn { self?.owner?.showList() }
                }
            }
        } else if !downloadFailures.isEmpty {
            alert.messageText = Strings.downloadFailed
            alert.informativeText = downloadFailures.removeFirst()
            alert.beginSheetModal(for: parent)
        }
    }

    // MARK: - 파일

    func webView(_ webView: WKWebView, navigationAction: WKNavigationAction, didBecome download: WKDownload) { download.delegate = self }
    func webView(_ webView: WKWebView, navigationResponse: WKNavigationResponse, didBecome download: WKDownload) { download.delegate = self }

    func download(_ download: WKDownload, decideDestinationUsing response: URLResponse, suggestedFilename: String,
                  completionHandler: @escaping (URL?) -> Void) {
        let folder = FileManager.default.urls(for: .downloadsDirectory, in: .userDomainMask)[0]
        let proposed = (suggestedFilename as NSString).lastPathComponent
        let name = ["", ".", "..", "/"].contains(proposed) ? "download" : proposed
        let base = (name as NSString).deletingPathExtension, type = (name as NSString).pathExtension
        var destination = folder.appendingPathComponent(name)
        var number = 2
        while FileManager.default.fileExists(atPath: destination.path) {
            destination = folder.appendingPathComponent(type.isEmpty ? "\(base) \(number)" : "\(base) \(number).\(type)")
            number += 1
        }
        completionHandler(destination)
    }

    func downloadDidFinish(_ download: WKDownload) { NSApp.requestUserAttention(.informationalRequest) }

    func download(_ download: WKDownload, didFailWithError error: Error, resumeData: Data?) {
        downloadFailures.append(error.localizedDescription)
        presentAlerts()
    }

    func webView(_ webView: WKWebView, runOpenPanelWith parameters: WKOpenPanelParameters, initiatedByFrame frame: WKFrameInfo,
                 completionHandler: @escaping ([URL]?) -> Void) {
        let panel = NSOpenPanel()
        panel.allowsMultipleSelection = parameters.allowsMultipleSelection
        panel.canChooseDirectories = parameters.allowsDirectories
        KeyCapture.shared.beginSuspend("open panel")
        panel.begin { response in
            KeyCapture.shared.endSuspend("open panel")
            completionHandler(response == .OK ? panel.urls : nil)
        }
    }
}

/// WKUserContentController가 처리기를 강하게 잡아 서로 놓지 못하는 것을 막는다.
private final class WeakMessageHandler: NSObject, WKScriptMessageHandler {
    private weak var target: WKScriptMessageHandler?
    init(_ target: WKScriptMessageHandler) { self.target = target }
    func userContentController(_ controller: WKUserContentController, didReceive message: WKScriptMessage) {
        target?.userContentController(controller, didReceive: message)
    }
}
