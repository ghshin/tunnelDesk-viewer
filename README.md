<img src="assets/icon.svg" width="96" height="96" alt="TunnelDesk Viewer" />

# TunnelDesk Viewer

[TunnelDesk](https://github.com/ghshin/tunnelDesk) 호스트에 접속해 **`Alt+Tab`, `Win` 같은 시스템 단축키까지 원격으로 보내는** Windows 앱입니다. 화면, 소리, 파일 전송은 호스트의 웹 접속 화면을 그대로 씁니다.

> [!IMPORTANT]
> 개발 중이며 배포 파일은 없습니다. TailRemote, WireGuard 프로젝트와 관련이 없습니다.

## 사용법

1. 호스트 주소를 입력합니다. 예: `10.0.0.2` (포트를 생략하면 7445)
2. 접속 코드를 입력합니다. 로그인은 이 PC에 유지됩니다. 로그인 쿠키에 접속 코드가 들어 있으므로, 함께 쓰는 PC에서는 메뉴의 **로그아웃**으로 지우세요.
3. 원격 화면이 보이고 창이 맨 앞에 있으면 모든 키가 원격으로 갑니다.

**내 PC로 돌아오려면 `Ctrl+Alt+Shift+Esc`를 누르거나** 마우스로 다른 창을 클릭합니다.

| 항목 | 동작 |
|---|---|
| `한/영` | Windows 호스트에는 그대로, Mac 호스트에는 `Control+Option+Space`(다음 입력 소스 선택)로 보냅니다. Mac에서 이 단축키를 끄거나 바꿨다면 동작하지 않습니다 |
| `Ctrl+Alt+Del` | Windows가 가로채므로 메뉴의 **보내기**나 `Ctrl+Alt+End`를 씁니다 |
| 클립보드(텍스트) | 창이 맨 앞에 있을 때 원격에서 복사한 것은 자동으로 가져옵니다. 내 PC의 것은 붙여넣기 키(`Ctrl+V`, `Win+V`)를 누를 때만 보냅니다. 이미지와 파일은 지원하지 않습니다 |

## 빌드

Visual Studio 2022 Build Tools(C++)와 CMake 3.24 이상이 필요합니다.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
node --test tests/*.test.mjs
```

`build\Release\TunnelDeskViewer.exe`가 만들어집니다. 실행하려면 Microsoft Edge WebView2 런타임이 필요하며 Windows 11에는 기본으로 있습니다.

## 코드 구성

| 파일 | 역할 |
|---|---|
| `src/KeyRouter` | 키를 내 PC와 원격 중 어디로 보낼지 정하는 규칙. Windows API를 쓰지 않는다 |
| `src/KeyCapture` | 저수준 키보드 훅 |
| `src/page-bridge.js` | 접속 화면에 넣어 키와 클립보드를 연결하는 스크립트 |
| `src/ViewerWindow` | 창, 메뉴, WebView2 |

설계 이유는 [docs/decisions](docs/decisions/)에 있습니다.

## 라이선스

[AGPL-3.0](LICENSE). 키를 가로채 접속 화면에 넘기는 방식은 [cokactail-viewer](https://github.com/kstost/cokactail-viewer)(AGPL-3.0)를 참고했습니다.
