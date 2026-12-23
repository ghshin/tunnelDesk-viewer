# 0002. Windows, macOS, Linux를 고려한 구조

- 날짜: 2026-12-23
- 상태: 승인
- 바꾼 결정: 0001의 "Mac용 viewer는 만들지 않는다"

## 결정

1. 키 규칙, 주소 처리, 접속 화면 연결 스크립트는 `src/core`에 두고 함께 쓴다. 창, 메뉴, 클립보드, 키 가로채기는 운영체제별 폴더에 따로 만든다. Electron은 앱이 훨씬 커지고 키 가로채기는 어차피 따로 만들어야 해서 쓰지 않는다.
2. macOS는 Swift와 WKWebView로 만든다. 키 가로채기, `Caps Lock` 처리, 화면 멈춤 방지는 [cokactail-viewer](https://github.com/kstost/cokactail-viewer)(AGPL-3.0)의 코드를 고쳐 쓰고 파일마다 출처를 적는다.
3. `⌘`는 Windows 호스트에 `Win`으로 보낸다. `Ctrl`과 맞바꾸는 설정은 접속 화면에 이미 있다.
4. Mac의 `Caps Lock`은 원격의 한영 전환으로 보낸다. 원격에서 대문자 고정은 쓸 수 없다.
5. 되돌리기 키는 모두 `Ctrl+Alt(Option)+Shift+Esc`로 같다.
6. Linux는 구조만 준비한다. 시험할 컴퓨터가 생기면 두 가지를 먼저 확인한다. WebKitGTK에서 WebRTC 화면이 나오는지, Wayland에서 데스크톱이 단축키를 넘겨주는지(keyboard-shortcuts-inhibit)다. 안 되면 Chromium을 넣는 방법을 검토한다.
