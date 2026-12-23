#include "ViewerWindow.h"
#include "Clipboard.h"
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
constexpr wchar_t kTitle[] = L"TunnelDesk Viewer";
constexpr wchar_t kRegistryKey[] = L"Software\\TunnelDeskViewer";
constexpr wchar_t kAddressValue[] = L"Address";
constexpr int kDefaultWidth = 1280, kDefaultHeight = 800;
// 붙여넣기 키를 누른 뒤 화면이 클립보드를 요청할 때까지 허용하는 시간이다.
constexpr ULONGLONG kPasteWindowMs = 1000;

enum Command { kChangeAddress = 100, kReload, kSignOut, kExit, kSendCtrlAltDel, kShowKeys, kAbout };

std::wstring takeString(LPWSTR value) {
  std::wstring result = value ? value : L"";
  CoTaskMemFree(value);
  return result;
}

std::wstring loadAddress() {
  wchar_t buffer[512]{};
  DWORD size = sizeof(buffer);
  RegGetValueW(HKEY_CURRENT_USER, kRegistryKey, kAddressValue, RRF_RT_REG_SZ, nullptr, buffer, &size);
  return buffer;
}

void saveAddress(const std::wstring& origin) {
  RegSetKeyValueW(HKEY_CURRENT_USER, kRegistryKey, kAddressValue, REG_SZ, origin.c_str(),
                  static_cast<DWORD>((origin.size() + 1) * sizeof(wchar_t)));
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

INT_PTR CALLBACK connectDialog(HWND dialog, UINT message, WPARAM w, LPARAM l) {
  auto* address = reinterpret_cast<Address*>(GetWindowLongPtrW(dialog, DWLP_USER));
  if (message == WM_INITDIALOG) {
    SetWindowLongPtrW(dialog, DWLP_USER, l);
    SetWindowTextW(dialog, text(Text::AddressTitle));
    SetDlgItemTextW(dialog, IDC_ADDRESS_LABEL, text(Text::AddressLabel));
    SetDlgItemTextW(dialog, IDC_ADDRESS_HINT, text(Text::AddressHint));
    SetDlgItemTextW(dialog, IDC_ADDRESS, reinterpret_cast<Address*>(l)->origin.c_str());
    SetDlgItemTextW(dialog, IDOK, text(Text::Ok));
    SetDlgItemTextW(dialog, IDCANCEL, text(Text::Cancel));
    return TRUE;
  }
  if (message != WM_COMMAND) return FALSE;
  if (LOWORD(w) == IDCANCEL) {
    EndDialog(dialog, IDCANCEL);
    return TRUE;
  }
  if (LOWORD(w) == IDOK) {
    wchar_t input[1024]{};
    GetDlgItemTextW(dialog, IDC_ADDRESS, input, ARRAYSIZE(input));
    if (auto parsed = parseAddress(input)) {
      *address = *parsed;
      EndDialog(dialog, IDOK);
    } else {
      MessageBoxW(dialog, text(Text::AddressInvalid), kTitle, MB_ICONWARNING);
      SetFocus(GetDlgItem(dialog, IDC_ADDRESS));
    }
    return TRUE;
  }
  return FALSE;
}

HMENU createMenu() {
  HMENU menu = CreateMenu(), connection = CreatePopupMenu(), send = CreatePopupMenu(), help = CreatePopupMenu();
  AppendMenuW(connection, MF_STRING, kChangeAddress, text(Text::MenuChangeAddress));
  AppendMenuW(connection, MF_STRING, kReload, text(Text::MenuReload));
  AppendMenuW(connection, MF_STRING, kSignOut, text(Text::MenuSignOut));
  AppendMenuW(connection, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(connection, MF_STRING, kExit, text(Text::MenuExit));
  AppendMenuW(send, MF_STRING, kSendCtrlAltDel, text(Text::MenuSendCtrlAltDel));
  AppendMenuW(help, MF_STRING, kShowKeys, text(Text::MenuKeys));
  AppendMenuW(help, MF_STRING, kAbout, text(Text::MenuAbout));
  AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(connection), text(Text::MenuConnect));
  AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(send), text(Text::MenuSend));
  AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(help), text(Text::MenuHelp));
  return menu;
}

} // namespace

bool ViewerWindow::create(HINSTANCE instance, int show, const std::wstring& initialAddress) {
  instance_ = instance;
  WNDCLASSW windowClass{};
  windowClass.lpfnWndProc = windowProcedure;
  windowClass.hInstance = instance;
  windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  windowClass.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
  windowClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
  windowClass.lpszClassName = kWindowClass;
  RegisterClassW(&windowClass);

  const UINT dpi = GetDpiForSystem();
  window_ = CreateWindowExW(0, kWindowClass, kTitle, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                            MulDiv(kDefaultWidth, dpi, 96), MulDiv(kDefaultHeight, dpi, 96), nullptr, createMenu(),
                            instance, this);
  if (!window_) return false;
  WTSRegisterSessionNotification(window_, NOTIFY_FOR_THIS_SESSION);
  if (auto parsed = parseAddress(initialAddress.empty() ? loadAddress() : initialAddress)) address_ = *parsed;
  ShowWindow(window_, show);
  if (!capture_.start(window_)) MessageBoxW(window_, text(Text::HookFailed), kTitle, MB_ICONWARNING);
  createWebView();
  return true;
}

void ViewerWindow::createWebView() {
  const HRESULT result = CreateCoreWebView2EnvironmentWithOptions(
    nullptr, dataFolder().c_str(), nullptr,
    Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
      [this](HRESULT created, ICoreWebView2Environment* environment) -> HRESULT {
        if (FAILED(created)) {
          MessageBoxW(window_, text(Text::WebViewFailed), kTitle, MB_ICONERROR);
          return created;
        }
        return environment->CreateCoreWebView2Controller(
          window_, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [this](HRESULT attached, ICoreWebView2Controller* controller) -> HRESULT {
              if (SUCCEEDED(attached)) attached = attachWebView(controller);
              if (FAILED(attached)) MessageBoxW(window_, text(Text::WebViewFailed), kTitle, MB_ICONERROR);
              return attached;
            }).Get());
      }).Get());
  if (FAILED(result)) MessageBoxW(window_, text(Text::WebViewFailed), kTitle, MB_ICONERROR);
}

HRESULT ViewerWindow::attachWebView(ICoreWebView2Controller* controller) {
  controller_ = controller;
  if (const HRESULT result = controller_->get_CoreWebView2(&webView_); FAILED(result)) return result;
  configureWebView();
  resizeWebView();
  // 스크립트가 등록된 뒤에 열어야 첫 화면부터 키를 전달할 수 있다.
  return webView_->AddScriptToExecuteOnDocumentCreated(
    kPageBridgeScript, Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
      [this](HRESULT result, LPCWSTR) -> HRESULT {
        if (FAILED(result)) return result;
        if (address_.url.empty()) askAddress();
        else connect(address_);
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
        args->put_Cancel(TRUE);
        openExternally(url);
      }
      return S_OK;
    }).Get(), nullptr);

  webView_->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
    [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
      LPWSTR uri = nullptr;
      args->get_Uri(&uri);
      args->put_Handled(TRUE);
      openExternally(takeString(uri));
      return S_OK;
    }).Get(), nullptr);

  webView_->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
    [this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
      BOOL succeeded = FALSE;
      COREWEBVIEW2_WEB_ERROR_STATUS status{};
      args->get_IsSuccess(&succeeded);
      args->get_WebErrorStatus(&status);
      if (!succeeded && status != COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED && !isAskingRetry_) {
        isAskingRetry_ = true;
        const int answer = MessageBoxW(window_, text(Text::LoadFailed), kTitle, MB_ICONWARNING | MB_RETRYCANCEL);
        isAskingRetry_ = false;
        if (answer == IDRETRY) connect(address_);
      }
      return S_OK;
    }).Get(), nullptr);

  webView_->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
    [this](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*) -> HRESULT {
      setRemoteVisible(false); // 화면이 멈췄는데 키만 계속 삼키지 않게 한다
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

void ViewerWindow::connect(const Address& address) {
  address_ = address;
  saveAddress(address_.origin);
  setRemoteVisible(false);
  if (webView_) webView_->Navigate(address_.url.c_str());
  address_.url = address_.origin + L"/"; // 접속 코드가 든 주소는 한 번만 쓴다
}

void ViewerWindow::askAddress() {
  Address entered = address_;
  const auto result = DialogBoxParamW(instance_, MAKEINTRESOURCEW(IDD_CONNECT), window_, connectDialog,
                                      reinterpret_cast<LPARAM>(&entered));
  if (result == IDOK) connect(entered);
}

void ViewerWindow::signOut() {
  if (!webView_ || MessageBoxW(window_, text(Text::SignOutConfirm), kTitle, MB_ICONQUESTION | MB_OKCANCEL) != IDOK) return;
  ComPtr<ICoreWebView2_2> webView2;
  ComPtr<ICoreWebView2CookieManager> cookies;
  if (SUCCEEDED(webView_.As(&webView2)) && SUCCEEDED(webView2->get_CookieManager(&cookies))) cookies->DeleteAllCookies();
  connect(address_);
}

void ViewerWindow::resizeWebView() {
  if (!controller_) return;
  RECT bounds{};
  GetClientRect(window_, &bounds);
  controller_->put_Bounds(bounds);
}

void ViewerWindow::setRemoteVisible(bool visible) {
  remoteVisible_ = visible;
  capture_.setRemoteVisible(visible);
  if (!visible) capture_.releaseHeld();
}

void ViewerWindow::sendKey(const Forward& forward) {
  if (!webView_ || !remoteVisible_) return;
  const std::string name = keyCodeName(forward.code);
  const std::wstring message = std::wstring(L"key\t") + (forward.down ? L"down" : L"up") + L"\t" +
    std::wstring(name.begin(), name.end()) + L"\t" + std::to_wstring(forward.modifiers) + (forward.repeat ? L"\t1" : L"\t0");
  webView_->PostWebMessageAsString(message.c_str());
}

void ViewerWindow::sendCtrlAltDel() {
  if (!webView_ || !remoteVisible_) return;
  // Windows 호스트에서는 접속 화면이 이 조합을 보안 화면 요청으로 바꿔 보낸다.
  for (const wchar_t* message : {L"key\tdown\tControlLeft\t2\t0", L"key\tdown\tAltLeft\t6\t0", L"key\tdown\tDelete\t6\t0",
                                 L"key\tup\tDelete\t6\t0", L"key\tup\tAltLeft\t2\t0", L"key\tup\tControlLeft\t0\t0"}) {
    webView_->PostWebMessageAsString(message);
  }
}

void ViewerWindow::handlePageMessage(const std::wstring& message) {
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
    replyClipboard(parts[1], clipboard.has_value(), clipboard.value_or(L""));
  }
}

void ViewerWindow::replyClipboard(const std::wstring& id, bool ok, const std::wstring& content) {
  webView_->PostWebMessageAsString((L"clipboard\t" + id + (ok ? L"\tok\t" : L"\tdenied\t") + content).c_str());
}

void ViewerWindow::handleCommand(int command) {
  switch (command) {
  case kChangeAddress: askAddress(); break;
  case kReload: if (address_.url.empty()) askAddress(); else connect(address_); break;
  case kSignOut: signOut(); break;
  case kExit: DestroyWindow(window_); break;
  case kSendCtrlAltDel: sendCtrlAltDel(); break;
  case kShowKeys: MessageBoxW(window_, text(Text::KeysBody), kTitle, MB_ICONINFORMATION); break;
  case kAbout:
    MessageBoxW(window_, L"TunnelDesk Viewer " VIEWER_VERSION L"\nAGPL-3.0\nhttps://github.com/ghshin/tunnelDesk-viewer",
                kTitle, MB_ICONINFORMATION);
    break;
  }
}

LRESULT ViewerWindow::handleMessage(UINT message, WPARAM w, LPARAM l) {
  switch (message) {
  case KeyCapture::kForwardMessage:
    if (w & KeyCapture::kPasteBit) pasteAllowedUntil_ = GetTickCount64() + kPasteWindowMs;
    sendKey(KeyCapture::unpackForward(w));
    return 0;
  case KeyCapture::kReleaseMessage:
    ShowWindow(window_, SW_MINIMIZE);
    return 0;
  case WM_COMMAND:
    handleCommand(LOWORD(w));
    return 0;
  case WM_ENTERMENULOOP:
  case WM_EXITMENULOOP:
    capture_.setMenuOpen(message == WM_ENTERMENULOOP);
    return 0;
  case WM_ACTIVATE:
    if (LOWORD(w) == WA_INACTIVE) capture_.releaseHeld(); // 화면도 포커스를 잃으면서 원격의 키를 모두 뗀다
    return DefWindowProcW(window_, message, w, l);
  case WM_SETFOCUS:
    if (controller_) controller_->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    return 0;
  case WM_WTSSESSION_CHANGE:
    capture_.reset();
    return 0;
  case WM_SIZE:
    if (controller_) controller_->put_IsVisible(w != SIZE_MINIMIZED);
    resizeWebView();
    return 0;
  case WM_MOVE:
    if (controller_) controller_->NotifyParentWindowPositionChanged();
    return 0;
  case WM_DPICHANGED: {
    const RECT& area = *reinterpret_cast<RECT*>(l);
    SetWindowPos(window_, nullptr, area.left, area.top, area.right - area.left, area.bottom - area.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    return 0;
  }
  case WM_DESTROY:
    WTSUnRegisterSessionNotification(window_);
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
