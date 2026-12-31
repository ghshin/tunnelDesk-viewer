#pragma once
#include <windows.h>

namespace viewer {

inline constexpr wchar_t kTitle[] = L"TunnelDesk Viewer";

enum class Text {
  MenuConnect, MenuHosts, MenuReload, MenuSignOut, MenuExit, MenuSend, MenuSendCtrlAltDel, MenuDisplays, MenuNoDisplays, MenuFullScreen, MenuMute, MenuHelp, MenuKeys, MenuAbout,
  AddressTitle, AddressLabel, AddressHint, Ok, Cancel, AddressInvalid, LoadFailed, SignOutConfirm,
  KeysBody, HookFailed, WebViewFailed, SignOutFailed, OpenFailed,
  HostsTitle, HostsName, HostsAdd, HostsRename, HostsRemove, HostsClose, HostsRemoveConfirm, HostsSaveFailed,
};

// 순서는 Text와 같다. 앞이 한국어, 뒤가 영어다.
inline const wchar_t* text(Text id) {
  static constexpr const wchar_t* kTexts[][2] = {
    {L"연결(&C)", L"&Connection"},
    {L"접속 목록(&L)…", L"&Hosts…"},
    {L"새로 고침(&R)", L"&Reload"},
    {L"로그아웃(&S)", L"&Sign out"},
    {L"끝내기(&X)", L"E&xit"},
    {L"보내기(&S)", L"&Send"},
    {L"Ctrl+Alt+Del", L"Ctrl+Alt+Del"},
    {L"화면(&D)", L"&Displays"},
    {L"연결하면 원격 모니터가 나옵니다", L"Remote displays appear once connected"},
    {L"전체 화면(&F)\tCtrl+Alt+Shift+Enter", L"&Full screen\tCtrl+Alt+Shift+Enter"},
    {L"이 창의 소리 끄기(&M)", L"&Mute this window"},
    {L"도움말(&H)", L"&Help"},
    {L"키보드 사용법(&K)", L"&Keyboard"},
    {L"정보(&A)", L"&About"},
    {L"호스트에 연결", L"Connect to a host"},
    {L"호스트 주소", L"Host address"},
    {L"예: 10.0.0.2 (포트를 생략하면 7445)", L"Example: 10.0.0.2 (port 7445 if omitted)"},
    {L"연결", L"Connect"},
    {L"취소", L"Cancel"},
    {L"주소를 확인하세요. 예: 10.0.0.2 또는 http://10.0.0.2:7445", L"Check the address. Example: 10.0.0.2 or http://10.0.0.2:7445"},
    {L"호스트에 연결하지 못했습니다. 호스트가 켜져 있고 WireGuard에 연결돼 있는지 확인하세요.\n\n다시 시도할까요?",
     L"Could not connect to the host. Check that it is running and WireGuard is connected.\n\nTry again?"},
    {L"이 호스트의 저장된 로그인을 지울까요? 다음에 연결할 때 접속 코드를 다시 입력해야 합니다.",
     L"Remove the saved sign-in for this host? You will need the passcode again next time."},
    {L"원격 화면이 보이고 이 창이 맨 앞에 있으면 모든 키가 원격으로 전달됩니다.\n\n"
     L"내 PC로 돌아오기: Ctrl+Alt+Shift+Esc\n또는 마우스로 다른 창을 클릭하세요.\n\n"
     L"전체 화면 켜고 끄기: Ctrl+Alt+Shift+Enter",
     L"While the remote screen is shown and this window is in front, every key goes to the host.\n\n"
     L"Return to this PC: Ctrl+Alt+Shift+Esc\nor click another window with the mouse.\n\n"
     L"Turn full screen on or off: Ctrl+Alt+Shift+Enter"},
    {L"키보드를 연결하지 못했습니다. Alt+Tab 같은 단축키는 내 PC에서 동작합니다.",
     L"Could not capture the keyboard. Shortcuts such as Alt+Tab will act on this PC."},
    {L"WebView2를 시작하지 못했습니다. Microsoft Edge WebView2 런타임이 설치돼 있는지 확인하세요.",
     L"Could not start WebView2. Check that the Microsoft Edge WebView2 Runtime is installed."},
    {L"저장된 로그인을 지우지 못했습니다. 앱을 끄고 %LOCALAPPDATA%\\TunnelDeskViewer 폴더를 지우세요.",
     L"Could not remove the saved sign-in. Close the app and delete %LOCALAPPDATA%\\TunnelDeskViewer."},
    {L"새 창을 열지 못했습니다.", L"Could not open a new window."},
    {L"접속 목록", L"Hosts"},
    {L"이름", L"Name"},
    {L"추가(&A)…", L"&Add…"},
    {L"이름 바꾸기(&R)", L"&Rename"},
    {L"삭제(&D)", L"&Delete"},
    {L"닫기", L"Close"},
    {L"목록과 저장된 로그인을 지울까요?", L"Delete it from the list and remove its saved sign-in?"},
    {L"접속 목록을 저장하지 못했습니다.", L"Could not save the host list."},
  };
  static_assert(std::size(kTexts) == static_cast<size_t>(Text::HostsSaveFailed) + 1);
  static const bool isKorean = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_KOREAN;
  return kTexts[static_cast<size_t>(id)][isKorean ? 0 : 1];
}

} // namespace viewer
