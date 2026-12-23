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

    static var saved: String {
        get { UserDefaults.standard.string(forKey: "Address") ?? "" }
        set { UserDefaults.standard.set(newValue, forKey: "Address") }
    }
}

final class ViewerController: NSObject, WKNavigationDelegate, WKUIDelegate, WKDownloadDelegate, NSWindowDelegate, WKScriptMessageHandler {
    let window: NSWindow
    let webView: WKWebView
    private var origin = ""
    private var pasteAllowedUntil: TimeInterval = 0
    private var isAsking = false
    private var lastPageCrash: TimeInterval = -.infinity
    /// 붙여넣기 키를 누른 뒤 화면이 클립보드를 요청할 때까지 허용하는 시간.
    private static let pasteWindow: TimeInterval = 1
    private static let crashWindow: TimeInterval = 15
    private static let maxClipboardBytes = 16 * 1024 * 1024

    override init() {
        let configuration = WKWebViewConfiguration()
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

        window.title = "TunnelDesk Viewer"
        window.contentView = webView
        window.delegate = self
        window.isReleasedWhenClosed = false
        window.collectionBehavior.insert(.fullScreenPrimary)
        window.center()
        _ = window.setFrameAutosaveName("ViewerWindow")
        for name in [NSWindow.didBecomeKeyNotification, NSWindow.didResignKeyNotification,
                     NSWindow.didMiniaturizeNotification, NSWindow.didDeminiaturizeNotification] {
            NotificationCenter.default.addObserver(self, selector: #selector(focusChanged), name: name, object: nil)
        }
    }

    private static let bridgeScript: String = {
        guard let url = Bundle.main.url(forResource: "page-bridge", withExtension: "js"),
              let script = try? String(contentsOf: url, encoding: .utf8) else {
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
        window.makeKeyAndOrderFront(nil)
        window.makeFirstResponder(webView)
        updateFocus()
    }

    func connect(_ text: String) {
        guard let address = HostAddress(text), let url = URL(string: address.url) else { return askAddress() }
        origin = address.origin
        HostAddress.saved = address.origin // 접속 코드가 든 주소는 저장하지 않는다
        KeyCapture.shared.setRemoteShowing(false)
        webView.load(URLRequest(url: url))
        window.makeFirstResponder(webView)
    }

    func reload() { connect(origin.isEmpty ? HostAddress.saved : origin) }

    func askAddress() {
        let alert = NSAlert()
        alert.messageText = Strings.addressTitle
        alert.informativeText = Strings.addressHint
        let field = NSTextField(frame: NSRect(x: 0, y: 0, width: 320, height: 24))
        field.stringValue = origin.isEmpty ? HostAddress.saved : origin
        alert.accessoryView = field
        alert.addButton(withTitle: Strings.connect)
        alert.addButton(withTitle: Strings.cancel)
        alert.window.initialFirstResponder = field
        while ask(alert) == .alertFirstButtonReturn {
            if HostAddress(field.stringValue) != nil { return connect(field.stringValue) }
            alert.informativeText = Strings.addressInvalid + "\n" + Strings.addressHint
        }
    }

    func signOut() {
        let alert = NSAlert()
        alert.messageText = Strings.signOutConfirm
        alert.informativeText = Strings.signOutHint
        alert.addButton(withTitle: Strings.pick("로그아웃", "Sign Out"))
        alert.addButton(withTitle: Strings.cancel)
        guard ask(alert) == .alertFirstButtonReturn else { return }
        // 로그인 쿠키에는 접속 코드가 들어 있고 방문 기록에도 남을 수 있어 모두 지운다.
        WKWebsiteDataStore.default().removeData(ofTypes: WKWebsiteDataStore.allWebsiteDataTypes(),
                                                modifiedSince: .distantPast) { [weak self] in self?.reload() }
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

    func allowPaste() { pasteAllowedUntil = ProcessInfo.processInfo.systemUptime + Self.pasteWindow }

    func sendCtrlAltDel() {
        guard KeyCapture.shared.remoteInFront else { return }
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
        let capture = KeyCapture.shared
        switch (parts[0], parts.count) {
        case ("state", 3):
            capture.hostIsMac = parts[2] == "mac"
            capture.setRemoteShowing(parts[1] == "remote")
        case ("write", 3):
            let allowed = capture.remoteInFront && parts[2].utf8.count <= Self.maxClipboardBytes
            if allowed {
                NSPasteboard.general.clearContents()
                NSPasteboard.general.setString(parts[2], forType: .string)
            }
            post("clipboard\t\(parts[1])\t\(allowed ? "ok" : "denied")\t")
        case ("read", 2):
            let allowed = capture.remoteInFront && ProcessInfo.processInfo.systemUptime <= pasteAllowedUntil
            let copied = allowed ? NSPasteboard.general.string(forType: .string) ?? "" : ""
            post("clipboard\t\(parts[1])\t\(allowed ? "ok" : "denied")\t\(copied.utf8.count <= Self.maxClipboardBytes ? copied : "")")
        default: break
        }
    }

    private static func text(of origin: WKSecurityOrigin) -> String {
        "\(origin.`protocol`)://\(origin.host)" + (origin.port == 0 ? "" : ":\(origin.port)")
    }

    // MARK: - 창

    @objc private func focusChanged() {
        updateFocus()
        DispatchQueue.main.async { [weak self] in self?.updateFocus() } // 어느 창이 앞인지 정해진 뒤 한 번 더
    }

    private func updateFocus() {
        let isKey = window.isKeyWindow || webView.window?.isKeyWindow == true
        KeyCapture.shared.setViewerFocused(isKey && !window.isMiniaturized)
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

    func webView(_ webView: WKWebView, didCommit navigation: WKNavigation!) { KeyCapture.shared.setRemoteShowing(false) }
    func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) { post("state?") }
    func webView(_ webView: WKWebView, didFail navigation: WKNavigation!, withError error: Error) { loadFailed(error) }
    func webView(_ webView: WKWebView, didFailProvisionalNavigation navigation: WKNavigation!, withError error: Error) { loadFailed(error) }

    func webViewWebContentProcessDidTerminate(_ webView: WKWebView) {
        KeyCapture.shared.setRemoteShowing(false)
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
        KeyCapture.shared.setRemoteShowing(false)
        askRetry(error.localizedDescription)
    }

    private func askRetry(_ reason: String) {
        guard !isAsking else { return }
        isAsking = true
        DispatchQueue.main.async { [self] in
            defer { isAsking = false }
            let alert = NSAlert()
            alert.alertStyle = .warning
            alert.messageText = Strings.loadFailed
            alert.informativeText = [Strings.loadFailedHint, reason].filter { !$0.isEmpty }.joined(separator: "\n\n")
            alert.addButton(withTitle: Strings.retry)
            alert.addButton(withTitle: Strings.otherAddress)
            alert.addButton(withTitle: Strings.cancel)
            switch ask(alert) {
            case .alertFirstButtonReturn: reload()
            case .alertSecondButtonReturn: askAddress()
            default: break
            }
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
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.messageText = Strings.downloadFailed
        alert.informativeText = error.localizedDescription
        _ = ask(alert)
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
