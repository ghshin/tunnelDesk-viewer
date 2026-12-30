<img src="assets/icon.svg" width="96" height="96" alt="TunnelDesk Viewer" />

# TunnelDesk Viewer

[TunnelDesk](https://github.com/ghshin/tunnelDesk) 호스트에 접속해 **`Alt+Tab`, `Win` 같은 시스템 단축키까지 원격으로 보내는** 앱입니다. Windows용은 동작을 확인했고, macOS용은 개발 중이며, Linux는 구조만 준비했습니다. 화면, 소리, 파일 전송은 호스트의 웹 접속 화면을 그대로 씁니다.

> [!IMPORTANT]
> TailRemote, WireGuard 프로젝트와 관련이 없습니다.

## 설치 (Windows 11 x64)

[Releases](https://github.com/ghshin/tunnelDesk-viewer/releases)에서 압축 파일을 받아 원하는 폴더에 풀고 `TunnelDeskViewer.exe`를 실행합니다. 설치 과정은 없습니다. 코드 서명이 없어 "Windows의 PC 보호" 창이 나올 수 있으며, 이때 `추가 정보` → `실행`을 누릅니다. macOS용 배포 파일은 없으므로 직접 빌드합니다.

## 사용법

1. 호스트 주소를 입력합니다. 예: `10.0.0.2` (포트를 생략하면 7445). 다음부터는 **접속 목록**에서 고릅니다.
2. 접속 코드를 입력합니다. 로그인은 이 PC에 유지됩니다. 로그인 쿠키에 접속 코드가 들어 있으므로, 함께 쓰는 PC에서는 메뉴의 **로그아웃**으로 지우세요.
3. 원격 화면이 보이고 창이 맨 앞에 있으면 모든 키가 원격으로 갑니다.

**내 PC로 돌아오려면 `Ctrl+Alt+Shift+Esc`를 누르거나** 마우스로 다른 창을 클릭합니다.

| 항목 | 동작 |
|---|---|
| `한/영` | Windows 호스트에는 그대로, Mac 호스트에는 `Control+Option+Space`(다음 입력 소스 선택)로 보냅니다. Mac에서 이 단축키를 끄거나 바꿨다면 동작하지 않습니다 |
| `Ctrl+Alt+Del` | Windows가 가로채므로 메뉴의 **보내기**나 `Ctrl+Alt+End`를 씁니다 |
| 전체 화면 (Windows용) | `Ctrl+Alt+Shift+Enter`, 메뉴의 **화면 → 전체 화면**, 원격 화면 도구 막대의 전체 화면 버튼으로 켭니다. 전체 화면에서는 메뉴가 숨으므로 `Ctrl+Alt+Shift+Enter`를 다시 눌러 끕니다. 창마다 따로 켜고, 앱을 다시 켜면 보통 창으로 시작합니다 |
| 접속 목록 | 메뉴의 **연결 → 접속 목록**에서 추가, 이름 바꾸기, 삭제를 합니다. 접속 중에 다른 호스트를 고르면 새 창으로 열립니다. macOS에서도 창마다 호스트 하나를 맡고, 키는 맨 앞 창의 호스트로만 갑니다. 목록은 이 PC에만 저장하고 접속 코드는 넣지 않습니다. **로그아웃**과 **삭제**는 그 호스트의 로그인만 지웁니다. 다만 같은 IP를 포트만 달리해 쓰는 호스트는 로그인을 함께 씁니다 |
| 여러 모니터 | 메뉴의 **화면**에서 다른 모니터를 고르면 새 창으로 열리고, 이미 열려 있으면 그 창이 앞으로 나옵니다. 다음에 앱을 켜면 마지막에 연 모니터가 나옵니다. 소리는 처음 연 창에서만 나며, 같은 메뉴의 **이 창의 소리 끄기**로 창마다 바꿉니다. 휴대폰 같은 다른 기기가 접속하면 모든 창이 끊깁니다 |
| 클립보드(텍스트) | 창이 맨 앞에 있을 때 원격에서 복사한 것은 자동으로 가져옵니다. 내 PC의 것은 붙여넣기 키(`Ctrl+V`, `Win+V`)를 누를 때만 보냅니다. 이미지와 파일은 지원하지 않습니다 |

## 빌드

**Windows:** Visual Studio 2022 Build Tools(C++)와 CMake 3.24 이상이 필요합니다.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
node --test tests/*.test.mjs
```

`build\Release\TunnelDeskViewer.exe`가 만들어집니다. 배포용 압축 파일은 `pwsh scripts/package-windows.ps1`로 만듭니다. 릴리스는 `CMakeLists.txt`의 버전을 올리고 `docs/releases/v<버전>.md`에 설명을 쓴 뒤 `v<버전>` 태그를 푸시하면 GitHub Actions가 게시합니다. 게시 전에 실패했고 커밋을 고쳐야 하면 원격 태그를 지우고 새 커밋에 다시 붙여 푸시합니다. 실행하려면 Microsoft Edge WebView2 런타임이 필요하며 Windows 11에는 기본으로 있습니다.

**macOS:** macOS 13 이상과 Xcode Command Line Tools가 필요합니다. `--tests`를 붙이려면 전체 Xcode가 필요합니다.

```bash
scripts/build-macos.sh
open ~/Applications/TunnelDesk\ Viewer.app
```

키를 가로채려면 **손쉬운 사용** 권한을 허용해야 합니다. `Caps Lock`은 원격의 한영 전환으로, `⌘`는 Windows 호스트의 `Win`으로 갑니다. 앱을 강제로 종료한 뒤 Mac의 단축키가 동작하지 않으면 앱을 한 번 다시 실행하세요.

## 코드 구성

| 파일 | 역할 |
|---|---|
| `src/core` | 함께 쓰는 키 규칙, 주소 처리, 접속 화면 연결 스크립트 |
| `src/windows` | 창, 메뉴, 클립보드, 키보드 훅 (C++, WebView2) |
| `src/macos` | 창, 메뉴, 클립보드, 키 가로채기 (Swift, WKWebView) |

설계 이유는 [docs/decisions](docs/decisions/)에 있습니다.

## 라이선스

[AGPL-3.0](LICENSE). macOS의 키 가로채기, `Caps Lock` 처리, 화면 멈춤 방지는 [cokactail-viewer](https://github.com/kstost/cokactail-viewer)(AGPL-3.0)의 코드를 고쳐 썼고, 해당 파일에 출처를 적었습니다. 외부 구성 요소는 [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md)에 있습니다.
