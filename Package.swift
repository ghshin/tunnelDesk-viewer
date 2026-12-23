// swift-tools-version: 5.10
import PackageDescription

// macOS용. Windows는 CMakeLists.txt를 쓴다.
let package = Package(
    name: "TunnelDeskViewer",
    platforms: [.macOS(.v13)],
    targets: [
        .target(name: "ViewerCore", path: "src/core", exclude: ["page-bridge.js"]),
        .executableTarget(name: "TunnelDeskViewer", dependencies: ["ViewerCore"], path: "src/macos",
                          linkerSettings: [.linkedFramework("AppKit"), .linkedFramework("WebKit"), .linkedFramework("Carbon")]),
        .testTarget(name: "TunnelDeskViewerTests", dependencies: ["TunnelDeskViewer", "ViewerCore"], path: "tests/macos"),
    ],
    cxxLanguageStandard: .cxx20
)
