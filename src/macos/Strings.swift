import Foundation

/// 한국어와 영어 문구. macOS의 언어에 맞춰 고른다.
enum Strings {
    static let isKorean = Locale.preferredLanguages.first?.hasPrefix("ko") == true
    static func pick(_ korean: String, _ english: String) -> String { isKorean ? korean : english }

    static let connect = pick("연결", "Connect")
    static let cancel = pick("취소", "Cancel")
    static let retry = pick("다시 시도", "Try Again")
    static let addressTitle = pick("호스트에 연결", "Connect to a host")
    static let addressHint = pick("예: 10.0.0.2 (포트를 생략하면 7445)", "Example: 10.0.0.2 (port 7445 if omitted)")
    static let addressInvalid = pick("주소를 확인하세요", "Check the address")
    static let otherAddress = pick("다른 주소…", "Other Address…")
    static let downloadFailed = pick("파일을 받지 못했습니다", "Could not download the file")
    static let loadFailed = pick("호스트에 연결하지 못했습니다", "Could not connect to the host")
    static let loadFailedHint = pick("호스트가 켜져 있고 WireGuard에 연결돼 있는지 확인하세요.",
                                     "Check that it is running and WireGuard is connected.")
    static let signOutConfirm = pick("이 Mac에 저장된 로그인을 지울까요?", "Remove the sign-in saved on this Mac?")
    static let signOutHint = pick("다음에 연결할 때 접속 코드를 다시 입력해야 합니다.", "You will need the passcode again next time.")
    static let permissionTitle = pick("손쉬운 사용 권한이 필요합니다", "Accessibility permission is required")
    static let permissionHint = pick(
        "모든 키를 원격으로 보내는 데 필요합니다. 시스템 설정 → 개인정보 보호 및 보안 → 손쉬운 사용에서 TunnelDesk Viewer를 켜면 자동으로 이어집니다.\n\n이미 켜져 있는데도 이 안내가 나오면 목록에서 지우고 다시 추가하세요. 앱을 새로 빌드하면 이렇게 될 수 있습니다.",
        "It is needed to send every key to the host. Turn on TunnelDesk Viewer in System Settings → Privacy & Security → Accessibility and the app will continue.\n\nIf it is already on, remove it from the list and add it again. This can happen after rebuilding the app.")
    static let openSettings = pick("시스템 설정 열기", "Open System Settings")
    static let quit = pick("종료", "Quit")
    static let needsPermission = pick("손쉬운 사용 권한 필요", "Accessibility permission needed")
    static func secureInput(_ app: String?) -> String {
        let name = app ?? pick("다른 앱", "Another app")
        return pick("\(name)의 보안 입력 때문에 일부 단축키가 이 Mac에서 동작할 수 있음",
                    "Some shortcuts may act on this Mac because of secure input in \(name)")
    }
}
