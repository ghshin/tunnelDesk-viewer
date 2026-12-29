import Foundation
import ViewerCore

struct SavedHost: Equatable {
    let origin: String // 접속 코드가 든 주소는 넣지 않는다
    let name: String

    var label: String { HostRules.text(origin.withWide { origin in name.withWide { viewerHostLabel(origin, $0) } }) }
}

/// 접속 목록을 이 Mac의 앱 설정에 둔다. 규칙은 src/core/HostList.h에 있다.
final class HostStore {
    private static let hostsKey = "Hosts"
    private static let legacyAddressKey = "Address" // 목록이 생기기 전에 마지막 주소 하나를 저장하던 값
    private let defaults: UserDefaults

    init(defaults: UserDefaults = .standard) { self.defaults = defaults }

    var hosts: [SavedHost] {
        HostRules.text(saved.withWide { viewerHostsClean($0) }).split(separator: "\n").map { line in
            let fields = line.split(separator: "\t", maxSplits: 1, omittingEmptySubsequences: false).map(String.init)
            return SavedHost(origin: fields[0], name: fields.count > 1 ? fields[1] : "")
        }
    }

    func label(of origin: String) -> String { (hosts.first { $0.origin == origin } ?? SavedHost(origin: origin, name: "")).label }

    func markRecent(_ origin: String) { change { hosts in origin.withWide { viewerHostsWithRecent(hosts, $0) } } }
    func remove(_ origin: String) { change { hosts in origin.withWide { viewerHostsWithout(hosts, $0) } } }
    func rename(_ origin: String, to name: String) { setName(name, of: origin, byUser: true) }
    /// 호스트가 알려 준 이름. 사용자가 정한 이름은 바꾸지 않는다.
    func learnName(_ name: String, of origin: String) { setName(name, of: origin, byUser: false) }

    private func setName(_ name: String, of origin: String, byUser: Bool) {
        change { hosts in origin.withWide { origin in name.withWide { viewerHostsWithName(hosts, origin, $0, byUser) } } }
    }

    private var saved: String {
        (defaults.stringArray(forKey: Self.hostsKey) ?? [defaults.string(forKey: Self.legacyAddressKey) ?? ""]).joined(separator: "\n")
    }

    private func change(_ rule: (UnsafePointer<wchar_t>) -> UnsafeMutablePointer<wchar_t>?) {
        let lines = HostRules.text(saved.withWide(rule)).split(separator: "\n").map(String.init)
        guard lines != defaults.stringArray(forKey: Self.hostsKey) else { return } // 호스트가 같은 이름을 되풀이해 보내도 쓰지 않는다
        defaults.set(lines, forKey: Self.hostsKey)
        defaults.removeObject(forKey: Self.legacyAddressKey) // 목록에서 지운 주소가 남지 않게 한다
    }
}

/// C 연결부의 글자를 Swift 글자로 바꾼다.
private enum HostRules {
    static func text(_ wide: UnsafeMutablePointer<wchar_t>?) -> String {
        guard let wide else { return "" }
        defer { viewerFreeText(wide) }
        var result = String.UnicodeScalarView()
        for i in 0..<wcslen(wide) { result.append(Unicode.Scalar(UInt32(bitPattern: wide[i])) ?? "\u{FFFD}") }
        return String(result)
    }
}

private extension String {
    func withWide<Result>(_ body: (UnsafePointer<wchar_t>) -> Result) -> Result {
        (unicodeScalars.map { wchar_t(bitPattern: $0.value) } + [0]).withUnsafeBufferPointer { body($0.baseAddress!) }
    }
}
