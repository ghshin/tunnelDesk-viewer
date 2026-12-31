#include "ViewerWindow.h"
#include "Clipboard.h"
#include "HostListDialog.h"
#include "HostStore.h"
#include "PageBridge.h"
#include "Strings.h"
#include "resource.h"
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wrl/event.h>
#include <wtsapi32.h>
#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace viewer {
namespace {

constexpr wchar_t kWindowClass[] = L"TunnelDeskViewer";
constexpr int kDefaultWidth = 1280, kDefaultHeight = 800;
// 붙여넣기 키를 누른 뒤 화면이 클립보드를 요청할 때까지 허용하는 시간이다.
constexpr ULONGLONG kPasteWindowMs = 1000;
constexpr size_t kMaxDisplays = 16;
constexpr size_t kMaxDisplayLabel = 128;
constexpr wchar_t kDisplayProperty[] = L"TunnelDeskViewer.Display";
constexpr wchar_t kHostProperty[] = L"TunnelDeskViewer.Host";

// WebView2 콜백 안에서 대화 상자를 띄우면 메시지 처리가 겹치므로 뒤로 미룬다.
constexpr UINT kLoadFailedMessage = WM_APP + 3;
constexpr UINT kRecreateMessage = WM_APP + 4;
constexpr UINT kWebViewFailedMessage = WM_APP + 5;
constexpr UINT kForgetDoneMessage = WM_APP + 6; // wParam은 성공 여부다

// 로그인을 지우는 중에 창을 닫으면 끝날 때까지 이만큼 기다린다.
constexpr UINT_PTR kCloseTimer = 1;
constexpr UINT kCloseTimeoutMs = 5000;

ViewerWindow* activeWindow = nullptr; // WinEvent 콜백에는 사용자 데이터를 넘길 수 없다

enum Command { kShowHosts = 100, kReload, kSignOut, kExit, kSendCtrlAltDel, kShowKeys, kAbout, kMute, kFullScreen, kFirstDisplay = 200 };

// 로그인은 모든 창이 함께 쓰므로 한 창에서 로그아웃하면 같은 호스트의 창을 모두 새로 고쳐야 연결이 끊긴다.
// wParam은 호스트의 urlMark다.
UINT signedOutMessage() {
  static const UINT message = RegisterWindowMessageW(L"TunnelDeskViewer.SignedOut");
  return message;
}

// 다른 창에서 이 호스트를 다시 골랐다. 연결에 실패한 창이면 다시 연결한다.
UINT chosenAgainMessage() {
  static const UINT message = RegisterWindowMessageW(L"TunnelDeskViewer.ChosenAgain");
  return message;
}

std::vector<HWND> otherViewers(HWND self) {
  std::vector<HWND> windows;
  for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, kWindowClass, nullptr)) != nullptr;) {
    if (window != self) windows.push_back(window);
  }
  return windows;
}

// 창에 붙여 어느 호스트와 화면을 보는지 비교하는 값.
HANDLE urlMark(const std::wstring& url) {
  return reinterpret_cast<HANDLE>(std::hash<std::wstring>{}(url) | 1);
}

bool activateViewer(HWND self, const wchar_t* property, const std::wstring& url) {
  for (HWND other : otherViewers(self)) {
    if (GetPropW(other, property) != urlMark(url)) continue;
    if (IsIconic(other)) ShowWindowAsync(other, SW_RESTORE);
    SetForegroundWindow(other);
    PostMessageW(other, chosenAgainMessage(), 0, 0);
    return true;
  }
  return false;
}

std::wstring takeString(LPWSTR value) {
  std::wstring result = value ? value : L"";
  CoTaskMemFree(value);
  return result;
}

std::wstring dataFolder() {
  PWSTR path = nullptr;
  SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path);
  const auto base = takeString(path);
  return base.empty() ? base : base + L"\\TunnelDeskViewer";
}

void openExternally(const std::wstring& url) {
  // 원격 화면의 링크가 다른 프로그램이나 파일을 열지 못하게 웹 주소만 연다.
  if (url.starts_with(L"https://") || url.starts_with(L"http://")) {
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  }
}

std::vector<std::wstring> split(const std::wstring& text, size_t limit) {
  std::vector<std::wstring> parts;
  size_t start = 0;
  while (parts.size() + 1 < limit) {
    const auto tab = text.find(L'\t', start);
    if (tab == text.npos) break;
    parts.push_back(text.substr(start, tab - start));
    start = tab + 1;
  }
  parts.push_back(text.substr(start));
  return parts;
}

HMENU createMenu(HMENU displays) {
  HMENU menu = CreateMenu(), connection = CreatePopupMenu(), send = CreatePopupMenu(), help = CreatePopupMenu();
  AppendMenuW(connection, MF_STRING, kShowHosts, text(Text::MenuHosts));
  AppendMenuW(connection, MF_STRING, kReload, text(Text::MenuReload));
  AppendMenuW(connection, MF_STRING, kSignOut, text(Text::MenuSignOut));
  AppendMenuW(connection, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(connection, MF_STRING, kExit, text(Text::MenuExit));
  AppendMenuW(send, MF_STRING, kSendCtrlAltDel, text(Text::MenuSendCtrlAltDel));
  AppendMenuW(help, MF_STRING, kShowKeys, text(Text::MenuKeys));
  AppendMenuW(help, MF_STRING, kAbout, text(Text::MenuAbout));
  AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(connection), text(Text::MenuConnect));
  AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(displays), text(Text::MenuDisplays));
  AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(send), text(Text::MenuSend));
  AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(help), text(Text::MenuHelp));
  return menu;
}

} // namespace

bool ViewerWindow::create(HINSTANCE instance, int show, const std::wstring& initialAddress, bool muted) {
  instance_ = instance;
  muted_ = muted;
  displayMenu_ = CreatePopupMenu();
  WNDCLASSW windowClass{};
  windowClass.lpfnWndProc = windowProcedure;
  windowClass.hInstance = instance;
  windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP));
  windowClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
  windowClass.lpszClassName = kWindowClass;
  RegisterClassW(&windowClass);

  const UINT dpi = GetDpiForSystem();
  window_ = CreateWindowExW(0, kWindowClass, kTitle, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                            MulDiv(kDefaultWidth, dpi, 96), MulDiv(kDefaultHeight, dpi, 96), nullptr, createMenu(displayMenu_),
                            instance, this);
  if (!window_) return false;
  WTSRegisterSessionNotification(window_, NOTIFY_FOR_THIS_SESSION);
  activeWindow = this;
  desktopHook_ = SetWinEventHook(EVENT_SYSTEM_DESKTOPSWITCH, EVENT_SYSTEM_DESKTOPSWITCH, nullptr, desktopSwitched, 0, 0,
                                 WINEVENT_OUTOFCONTEXT);
  if (auto parsed = parseAddress(initialAddress)) {
    address_ = *parsed;
    if (!muted) updateHosts([&](auto hosts) { return withRecentHost(hosts, address_.origin); }); // 모니터를 연 창은 뺀다
  }
  ShowWindow(window_, show);
  hasKeyboard_ = capture_.start(window_);
  if (!hasKeyboard_) MessageBoxW(window_, text(Text::HookFailed), kTitle, MB_ICONWARNING);
  createWebView();
  return true;
}

void ViewerWindow::createWebView() {
  const HRESULT result = CreateCoreWebView2EnvironmentWithOptions(
    nullptr, dataFolder().c_str(), nullptr,
    Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
      [this](HRESULT created, ICoreWebView2Environment* environment) -> HRESULT {
        if (FAILED(created)) {
          PostMessageW(window_, kWebViewFailedMessage, 0, 0);
          return created;
        }
        return environment->CreateCoreWebView2Controller(
          window_, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [this](HRESULT attached, ICoreWebView2Controller* controller) -> HRESULT {
              if (SUCCEEDED(attached)) attached = attachWebView(controller);
              if (FAILED(attached)) PostMessageW(window_, kWebViewFailedMessage, 0, 0);
              return attached;
            }).Get());
      }).Get());
  if (FAILED(result)) PostMessageW(window_, kWebViewFailedMessage, 0, 0);
}

HRESULT ViewerWindow::attachWebView(ICoreWebView2Controller* controller) {
  controller_ = controller;
  if (const HRESULT result = controller_->get_CoreWebView2(&webView_); FAILED(result)) return result;
  configureWebView();
  setMuted(muted_);
  resizeWebView();
  // 스크립트가 등록된 뒤에 열어야 첫 화면부터 키를 전달할 수 있다.
  return webView_->AddScriptToExecuteOnDocumentCreated(
    kPageBridgeScript, Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
      [this](HRESULT result, LPCWSTR) -> HRESULT {
        if (FAILED(result)) return result;
        PostMessageW(window_, WM_COMMAND, kReload, 0);
        return S_OK;
      }).Get());
}

void ViewerWindow::configureWebView() {
  ComPtr<ICoreWebView2Settings> settings;
  webView_->get_Settings(&settings);
  settings->put_AreDevToolsEnabled(FALSE);
  settings->put_IsStatusBarEnabled(FALSE);
  settings->put_IsZoomControlEnabled(FALSE);
  if (ComPtr<ICoreWebView2Settings3> settings3; SUCCEEDED(settings.As(&settings3))) {
    settings3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
  }
  if (ComPtr<ICoreWebView2Settings5> settings5; SUCCEEDED(settings.As(&settings5))) {
    settings5->put_IsPinchZoomEnabled(FALSE);
  }
  // 내부망 주소를 Microsoft의 평판 검사로 보내지 않는다.
  if (ComPtr<ICoreWebView2Settings8> settings8; SUCCEEDED(settings.As(&settings8))) {
    settings8->put_IsReputationCheckingRequired(FALSE);
  }

  webView_->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
    [this](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
      LPWSTR uri = nullptr;
      args->get_Uri(&uri);
      const auto url = takeString(uri);
      if (isSameOrigin(url, address_.origin)) {
        setRemoteVisible(false);
      } else {
        BOOL byUser = FALSE;
        args->get_IsUserInitiated(&byUser);
        args->put_Cancel(TRUE);
        if (byUser) openExternally(url);
      }
      return S_OK;
    }).Get(), nullptr);

  // 접속 화면에서 모니터를 바꾸면 주소만 바뀐다. 새로 고쳐도 보던 모니터가 나오게 기억한다.
  webView_->add_SourceChanged(Callback<ICoreWebView2SourceChangedEventHandler>(
    [this](ICoreWebView2* sender, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
      LPWSTR source = nullptr;
      sender->get_Source(&source);
      const auto url = takeString(source);
      if (!isSameOrigin(url, address_.origin)) return S_OK;
      address_.url = reloadUrl(url, address_.origin);
      showCurrentDisplay();
      return S_OK;
    }).Get(), nullptr);

  webView_->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
    [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
      LPWSTR uri = nullptr;
      BOOL byUser = FALSE;
      args->get_Uri(&uri);
      args->get_IsUserInitiated(&byUser);
      args->put_Handled(TRUE);
      const auto url = takeString(uri);
      if (byUser) openExternally(url);
      return S_OK;
    }).Get(), nullptr);

  webView_->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
    [this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
      BOOL succeeded = FALSE;
      COREWEBVIEW2_WEB_ERROR_STATUS status{};
      args->get_IsSuccess(&succeeded);
      args->get_WebErrorStatus(&status);
      if (succeeded || status == COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED) {
        postToPage(L"state?"); // 다운로드처럼 화면이 그대로인 이동 뒤에도 키 전달을 이어 간다
      } else {
        PostMessageW(window_, kLoadFailedMessage, 0, 0);
      }
      return S_OK;
    }).Get(), nullptr);

  // 접속 화면의 전체 화면 버튼은 창 안만 채우므로 창도 함께 키운다.
  webView_->add_ContainsFullScreenElementChanged(Callback<ICoreWebView2ContainsFullScreenElementChangedEventHandler>(
    [this](ICoreWebView2* sender, IUnknown*) -> HRESULT {
      BOOL isFull = FALSE;
      // 닫는 중에 창을 바꾸면 숨긴 창이 다시 보인다.
      if (!isClosing_ && SUCCEEDED(sender->get_ContainsFullScreenElement(&isFull))) fullScreen_.set(window_, isFull != FALSE);
      return S_OK;
    }).Get(), nullptr);

  webView_->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
    [this](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT {
      COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
      args->get_ProcessFailedKind(&kind);
      handleProcessFailure(kind);
      return S_OK;
    }).Get(), nullptr);

  webView_->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
    [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
      LPWSTR source = nullptr, message = nullptr;
      args->get_Source(&source);
      if (!isSameOrigin(takeString(source), address_.origin)) return S_OK;
      if (SUCCEEDED(args->TryGetWebMessageAsString(&message))) handlePageMessage(takeString(message));
      return S_OK;
    }).Get(), nullptr);
}

void ViewerWindow::handleProcessFailure(COREWEBVIEW2_PROCESS_FAILED_KIND kind) {
  switch (kind) {
  case COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED:
    setRemoteVisible(false);
    PostMessageW(window_, kRecreateMessage, 0, 0);
    break;
  case COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED:
    setRemoteVisible(false);
    PostMessageW(window_, kLoadFailedMessage, 0, 0);
    break;
  case COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_UNRESPONSIVE:
    setRemoteVisible(false);
    postToPage(L"state?"); // 화면이 다시 응답하면 답이 와서 키 전달이 이어진다
    break;
  default: break; // GPU 같은 나머지 프로세스는 WebView2가 스스로 복구한다
  }
}

void ViewerWindow::showLoadFailure() {
  if (isAskingRetry_) return;
  isAskingRetry_ = true;
  const int answer = MessageBoxW(window_, text(Text::LoadFailed), kTitle, MB_ICONWARNING | MB_RETRYCANCEL);
  isAskingRetry_ = false;
  if (answer == IDRETRY) connect(address_);
}

void ViewerWindow::postToPage(const std::wstring& message) {
  if (webView_ && FAILED(webView_->PostWebMessageAsString(message.c_str()))) setRemoteVisible(false);
}

void CALLBACK ViewerWindow::desktopSwitched(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
  if (activeWindow) activeWindow->capture_.reset(); // UAC나 Ctrl+Alt+Del 화면에서는 뗌을 볼 수 없다
}

void ViewerWindow::connect(const Address& address) {
  if (address.origin.empty()) return showHosts();
  address_ = address;
  SetPropW(window_, kHostProperty, urlMark(address_.origin));
  setRemoteVisible(false);
  if (!webView_) return; // WebView가 준비되면 이 주소를 연다
  webView_->Navigate(address_.url.c_str());
  address_.url = reloadUrl(address_.url, address_.origin); // 접속 코드가 든 주소는 한 번만 쓴다
}

void ViewerWindow::showHosts() {
  if (isChoosingHost_) return;
  isChoosingHost_ = true;
  const auto chosen = chooseHost(instance_, window_, [this](const std::wstring& origin) { return forgetLogin(origin); });
  isChoosingHost_ = false;
  refreshHostName();
  if (chosen) openHost(*chosen);
  else if (address_.origin.empty()) close(); // 접속하지 않은 빈 창을 남기지 않는다
}

// 창 하나는 호스트 하나만 맡는다. 이미 접속한 창에서 다른 호스트를 고르면 새 창으로 연다.
void ViewerWindow::openHost(const Address& address) {
  const bool isUnused = address_.origin.empty();
  // 직접 골랐을 때만 목록에 넣는다. 새로 고침은 지운 호스트를 되살리지 않는다.
  if (!updateHosts([&](auto hosts) { return withRecentHost(hosts, address.origin); })) {
    MessageBoxW(window_, text(Text::HostsSaveFailed), kTitle, MB_ICONWARNING);
  }
  if (address.origin == address_.origin) {
    if (address.url != address.origin + L"/") connect(address); // 접속 코드가 든 주소
    else if (!remoteVisible_) connect(address_);                 // 연결에 실패했던 호스트
  } else if (activateViewer(window_, kHostProperty, address.origin)) {
    if (isUnused) close();
  } else if (isUnused) {
    connect(address);
  } else {
    launchViewer(address.origin, false); // 명령줄은 다른 프로그램이 볼 수 있어 접속 코드를 넘기지 않는다
  }
}

void ViewerWindow::signOut() {
  if (address_.origin.empty() || MessageBoxW(window_, text(Text::SignOutConfirm), kTitle, MB_ICONQUESTION | MB_OKCANCEL) != IDOK) return;
  if (!forgetLogin(address_.origin)) MessageBoxW(window_, text(Text::SignOutFailed), kTitle, MB_ICONWARNING);
}

// 로그인 쿠키에는 접속 코드가 들어 있고 방문 기록에도 코드가 든 주소가 남을 수 있다.
// 쿠키는 이 호스트의 것만, 접속에 필요 없는 방문 기록은 모두 지운다.
bool ViewerWindow::forgetLogin(const std::wstring& origin) {
  ComPtr<ICoreWebView2_13> webView13;
  ComPtr<ICoreWebView2CookieManager> cookies;
  HRESULT result = webView_ ? webView_.As(&webView13) : E_NOT_VALID_STATE;
  if (SUCCEEDED(result)) result = webView13->get_CookieManager(&cookies);
  if (SUCCEEDED(result)) {
    result = cookies->GetCookies(origin.c_str(), Callback<ICoreWebView2GetCookiesCompletedHandler>(
      [this, webView13, cookies, origin](HRESULT found, ICoreWebView2CookieList* list) -> HRESULT {
        UINT count = 0;
        if (SUCCEEDED(found)) found = list->get_Count(&count);
        for (UINT i = 0; SUCCEEDED(found) && i < count; ++i) {
          ComPtr<ICoreWebView2Cookie> cookie;
          found = list->GetValueAtIndex(i, &cookie);
          if (SUCCEEDED(found)) found = cookies->DeleteCookie(cookie.Get());
        }
        ComPtr<ICoreWebView2Profile> profile;
        ComPtr<ICoreWebView2Profile2> profile2;
        if (SUCCEEDED(found)) found = webView13->get_Profile(&profile);
        if (SUCCEEDED(found)) found = profile.As(&profile2);
        if (SUCCEEDED(found)) {
          const auto kinds = static_cast<COREWEBVIEW2_BROWSING_DATA_KINDS>(COREWEBVIEW2_BROWSING_DATA_KINDS_BROWSING_HISTORY |
                                                                           COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE);
          found = profile2->ClearBrowsingData(kinds, Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(
            [this, origin](HRESULT cleared) -> HRESULT {
              finishForgetting(origin, cleared);
              return S_OK;
            }).Get());
        }
        if (FAILED(found)) finishForgetting(origin, found);
        return S_OK;
      }).Get());
  }
  if (SUCCEEDED(result)) ++pendingForgets_;
  return SUCCEEDED(result);
}

// 중간에 실패해도 쿠키는 이미 지워졌을 수 있으므로 열린 창은 모두 새로 고친다.
void ViewerWindow::finishForgetting(const std::wstring& origin, HRESULT result) {
  const auto mark = reinterpret_cast<WPARAM>(urlMark(origin));
  PostMessageW(window_, signedOutMessage(), mark, 0);
  for (HWND other : otherViewers(window_)) PostMessageW(other, signedOutMessage(), mark, 0);
  PostMessageW(window_, kForgetDoneMessage, SUCCEEDED(result), 0);
}

void ViewerWindow::refreshHostName() {
  for (const auto& host : loadHosts()) if (host.origin == address_.origin) hostName_ = hostLabel(host);
  showCurrentDisplay();
}

// 로그인을 지우는 중이면 창만 숨기고 끝난 뒤에 닫는다. 먼저 닫으면 접속 코드가 든 쿠키가 남을 수 있다.
void ViewerWindow::close() {
  if (pendingForgets_ == 0) {
    DestroyWindow(window_);
    return;
  }
  isClosing_ = true;
  ShowWindow(window_, SW_HIDE);
  SetTimer(window_, kCloseTimer, kCloseTimeoutMs, nullptr);
}

void ViewerWindow::resizeWebView() {
  if (!controller_) return;
  RECT bounds{};
  GetClientRect(window_, &bounds);
  controller_->put_Bounds(bounds);
}

void ViewerWindow::toggleFullScreen() {
  const bool on = !fullScreen_.isOn();
  // 버튼으로 켰으면 접속 화면도 되돌려야 버튼의 상태가 맞는다.
  if (!on && webView_) webView_->ExecuteScript(L"document.fullscreenElement && document.exitFullscreen()", nullptr);
  fullScreen_.set(window_, on);
}

void ViewerWindow::setMuted(bool muted) {
  muted_ = muted;
  if (ComPtr<ICoreWebView2_8> webView8; webView_ && SUCCEEDED(webView_.As(&webView8))) webView8->put_IsMuted(muted);
}

void ViewerWindow::setDisplays(const std::vector<std::wstring>& idsAndLabels) {
  displays_.clear();
  for (size_t i = 0; i + 1 < idsAndLabels.size() && displays_.size() < kMaxDisplays; i += 2) {
    auto url = displayUrl(address_.origin, idsAndLabels[i]);
    if (!url.empty()) displays_.push_back({std::move(url), idsAndLabels[i + 1].substr(0, kMaxDisplayLabel)});
  }
  showCurrentDisplay();
}

void ViewerWindow::fillDisplayMenu() {
  while (DeleteMenu(displayMenu_, 0, MF_BYPOSITION)) {}
  menuDisplays_ = displays_;
  if (displays_.empty()) AppendMenuW(displayMenu_, MF_STRING | MF_GRAYED, 0, text(Text::MenuNoDisplays));
  for (size_t i = 0; i < displays_.size(); ++i) {
    std::wstring label;
    for (const wchar_t c : displays_[i].label) label.append(c == L'&' ? 2 : 1, c); // 메뉴는 &를 단축키 표시로 읽는다
    const UINT state = displays_[i].url == address_.url ? MF_GRAYED | MF_CHECKED : MF_ENABLED;
    AppendMenuW(displayMenu_, MF_STRING | state, kFirstDisplay + i, label.c_str());
  }
  AppendMenuW(displayMenu_, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(displayMenu_, MF_STRING | (hasKeyboard_ ? 0 : MF_GRAYED), kFullScreen, text(Text::MenuFullScreen));
  AppendMenuW(displayMenu_, MF_STRING | (muted_ ? MF_CHECKED : 0), kMute, text(Text::MenuMute));
}

void ViewerWindow::openDisplay(size_t index) {
  if (index >= menuDisplays_.size()) return;
  const std::wstring& url = menuDisplays_[index].url;
  // 같은 화면을 두 창에서 열면 접속 화면이 먼저 연 창을 끊으므로 이미 열린 창을 앞으로 가져온다.
  if (!activateViewer(window_, kDisplayProperty, url)) launchViewer(url, true);
}

void ViewerWindow::launchViewer(const std::wstring& url, bool muted) {
  wchar_t program[MAX_PATH]{};
  const DWORD length = GetModuleFileNameW(nullptr, program, ARRAYSIZE(program));
  std::wstring command = L"\"" + std::wstring(program) + L"\" \"" + url + L"\"" + (muted ? std::wstring(L" ") + kMutedOption : L"");
  STARTUPINFOW startup{sizeof(startup)};
  PROCESS_INFORMATION process{};
  // 창마다 프로세스를 따로 두어 키보드 훅과 화면이 서로 영향을 주지 않게 한다. 로그인은 같은 폴더를 써서 함께 쓴다.
  if (length == 0 || length == ARRAYSIZE(program) ||
      !CreateProcessW(program, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
    MessageBoxW(window_, text(Text::OpenFailed), kTitle, MB_ICONWARNING);
    return;
  }
  AllowSetForegroundWindow(process.dwProcessId);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
}

void ViewerWindow::showCurrentDisplay() {
  std::wstring title;
  if (!hostName_.empty()) title = hostName_ + L" - ";
  if (displays_.size() > 1) {
    for (const auto& display : displays_) if (display.url == address_.url) title += display.label + L" - ";
  }
  title += kTitle;
  SetWindowTextW(window_, title.c_str());
  SetPropW(window_, kDisplayProperty, urlMark(address_.url));
}

void ViewerWindow::setRemoteVisible(bool visible) {
  remoteVisible_ = visible;
  capture_.setRemoteVisible(visible);
  if (!visible) capture_.releaseHeld();
}

void ViewerWindow::sendKey(const Forward& forward) {
  if (forward.down && !remoteVisible_) return; // 뗌은 늘 보내야 원격에 키가 눌린 채 남지 않는다
  const std::string name = keyCodeName(forward.code);
  const std::wstring message = std::wstring(L"key\t") + (forward.down ? L"down" : L"up") + L"\t" +
    std::wstring(name.begin(), name.end()) + L"\t" + std::to_wstring(forward.modifiers) + (forward.repeat ? L"\t1" : L"\t0");
  postToPage(message);
}

void ViewerWindow::sendCtrlAltDel() {
  if (!remoteVisible_) return;
  // Windows 호스트에서는 접속 화면이 이 조합을 보안 화면 요청으로 바꿔 보낸다.
  for (const wchar_t* message : {L"key\tdown\tControlLeft\t2\t0", L"key\tdown\tAltLeft\t6\t0", L"key\tdown\tDelete\t6\t0",
                                 L"key\tup\tDelete\t6\t0", L"key\tup\tAltLeft\t2\t0", L"key\tup\tControlLeft\t0\t0"}) {
    postToPage(message);
  }
}

void ViewerWindow::handlePageMessage(const std::wstring& message) {
  if (message == L"displays" || message.starts_with(L"displays\t")) {
    auto fields = split(message, 1 + 2 * kMaxDisplays + 1);
    fields.erase(fields.begin());
    setDisplays(fields);
    return;
  }
  if (message.starts_with(L"host\t")) {
    updateHosts([&](auto hosts) { return withHostName(std::move(hosts), address_.origin, message.substr(5), NameSource::Host); });
    refreshHostName();
    return;
  }
  const auto parts = split(message, 3);
  if (parts[0] == L"state" && parts.size() == 3) {
    capture_.setPlatform(parts[2] == L"mac" ? HostPlatform::Mac : HostPlatform::Windows);
    setRemoteVisible(parts[1] == L"remote");
    return;
  }
  const bool isInFront = remoteVisible_ && GetForegroundWindow() == window_;
  if (parts[0] == L"write" && parts.size() == 3) {
    replyClipboard(parts[1], isInFront && writeClipboardText(window_, parts[2]));
  } else if (parts[0] == L"read" && parts.size() == 2) {
    const bool allowed = isInFront && GetTickCount64() <= pasteAllowedUntil_;
    const auto clipboard = allowed ? readClipboardText(window_) : std::nullopt;
    // 이미지나 파일만 있으면 빈 글자로 답한다. 거절하면 화면이 쓸 수 없는 붙여넣기 안내를 띄운다.
    replyClipboard(parts[1], allowed, clipboard.value_or(L""));
  }
}

void ViewerWindow::replyClipboard(const std::wstring& id, bool ok, const std::wstring& content) {
  postToPage(L"clipboard\t" + id + (ok ? L"\tok\t" : L"\tdenied\t") + content);
}

void ViewerWindow::handleCommand(int command) {
  if (command >= kFirstDisplay) return openDisplay(static_cast<size_t>(command - kFirstDisplay));
  switch (command) {
  case kShowHosts: showHosts(); break;
  case kReload: connect(address_); break;
  case kSignOut: signOut(); break;
  case kExit: close(); break;
  case kSendCtrlAltDel: sendCtrlAltDel(); break;
  case kMute: setMuted(!muted_); break;
  case kFullScreen: toggleFullScreen(); break;
  case kShowKeys: MessageBoxW(window_, text(Text::KeysBody), kTitle, MB_ICONINFORMATION); break;
  case kAbout:
    MessageBoxW(window_, L"TunnelDesk Viewer " VIEWER_VERSION L"\nAGPL-3.0\nhttps://github.com/ghshin/tunnelDesk-viewer",
                kTitle, MB_ICONINFORMATION);
    break;
  }
}

LRESULT ViewerWindow::handleMessage(UINT message, WPARAM w, LPARAM l) {
  if (message == chosenAgainMessage()) {
    if (!remoteVisible_ && !address_.origin.empty()) connect(address_);
    return 0;
  }
  if (message == signedOutMessage()) {
    if (!address_.origin.empty() && reinterpret_cast<HANDLE>(w) == urlMark(address_.origin)) connect(address_);
    return 0;
  }
  switch (message) {
  case KeyCapture::kForwardMessage:
    if (w & KeyCapture::kPasteBit) pasteAllowedUntil_ = GetTickCount64() + kPasteWindowMs;
    sendKey(KeyCapture::unpackForward(w));
    return 0;
  case KeyCapture::kReleaseMessage:
    ShowWindow(window_, SW_MINIMIZE);
    return 0;
  case KeyCapture::kFullScreenMessage:
    toggleFullScreen();
    return 0;
  case kLoadFailedMessage:
    showLoadFailure();
    return 0;
  case kRecreateMessage:
    webView_.Reset();
    controller_.Reset();
    createWebView();
    return 0;
  case kWebViewFailedMessage:
    MessageBoxW(window_, text(Text::WebViewFailed), kTitle, MB_ICONERROR);
    return 0;
  case kForgetDoneMessage:
    --pendingForgets_;
    if (!w) MessageBoxW(window_, text(Text::SignOutFailed), kTitle, MB_ICONWARNING);
    if (isClosing_ && pendingForgets_ == 0) DestroyWindow(window_);
    return 0;
  case WM_TIMER:
    if (w != kCloseTimer) break;
    KillTimer(window_, kCloseTimer);
    MessageBoxW(nullptr, text(Text::SignOutFailed), kTitle, MB_ICONWARNING);
    DestroyWindow(window_);
    return 0;
  case WM_CLOSE:
    close();
    return 0;
  case WM_COMMAND:
    handleCommand(LOWORD(w));
    return 0;
  case WM_INITMENUPOPUP:
    if (reinterpret_cast<HMENU>(w) == displayMenu_) fillDisplayMenu();
    return 0;
  case WM_ENTERMENULOOP:
  case WM_EXITMENULOOP:
    capture_.setMenuOpen(message == WM_ENTERMENULOOP);
    return 0;
  case WM_ACTIVATE:
    if (LOWORD(w) == WA_INACTIVE) capture_.releaseHeld();
    else capture_.resume();
    return DefWindowProcW(window_, message, w, l);
  case WM_SETFOCUS:
    if (controller_) controller_->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    return 0;
  case WM_WTSSESSION_CHANGE:
    capture_.reset();
    return 0;
  case WM_SIZE:
    if (controller_) controller_->put_IsVisible(w != SIZE_MINIMIZED);
    if (w == SIZE_RESTORED) fullScreen_.fit(window_); // 최소화한 동안 해상도가 바뀌었을 수 있다
    resizeWebView();
    return 0;
  case WM_MOVE:
    if (controller_) controller_->NotifyParentWindowPositionChanged();
    return 0;
  case WM_DISPLAYCHANGE:
    fullScreen_.fit(window_);
    return 0;
  case WM_DPICHANGED: {
    if (fullScreen_.isOn()) {
      fullScreen_.fit(window_);
      return 0;
    }
    const RECT& area = *reinterpret_cast<RECT*>(l);
    SetWindowPos(window_, nullptr, area.left, area.top, area.right - area.left, area.bottom - area.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    return 0;
  }
  case WM_DESTROY:
    WTSUnRegisterSessionNotification(window_);
    RemovePropW(window_, kDisplayProperty);
    RemovePropW(window_, kHostProperty);
    if (desktopHook_) UnhookWinEvent(desktopHook_);
    activeWindow = nullptr;
    setRemoteVisible(false);
    if (controller_) controller_->Close();
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(window_, message, w, l);
}

LRESULT CALLBACK ViewerWindow::windowProcedure(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_NCCREATE) {
    auto* self = static_cast<ViewerWindow*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
    self->window_ = window;
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  auto* self = reinterpret_cast<ViewerWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
  return self ? self->handleMessage(message, w, l) : DefWindowProcW(window, message, w, l);
}

} // namespace viewer
