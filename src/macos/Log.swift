import os

/// 문제를 찾을 때만 쓰는 기록. 누른 키, 클립보드, 접속 코드는 남기지 않는다.
/// 보기: log stream --level debug --predicate 'subsystem == "io.github.ghshin.tunneldesk-viewer"'
enum Log {
    private static let logger = Logger(subsystem: "io.github.ghshin.tunneldesk-viewer", category: "viewer")
    static func write(_ line: String) { logger.debug("\(line, privacy: .public)") }
}
