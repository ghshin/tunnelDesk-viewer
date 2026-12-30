#pragma once
#include "Address.h"
#include "FullScreen.h"
#include "KeyCapture.h"
#include <WebView2.h>
#include <string>
#include <vector>
#include <windows.h>
#include <wrl/client.h>

namespace viewer {

// 다른 원격 화면을 여는 창에 붙인다. 소리는 처음 연 창에서만 난다.
inline constexpr wchar_t kMutedOption[] = L"--muted";

class ViewerWindow {
public:
  bool create(HINSTANCE instance, int show, const std::wstring& initialAddress, bool muted);

private:
  static LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM w, LPARAM l);
  LRESULT handleMessage(UINT message, WPARAM w, LPARAM l);
  void handleCommand(int command);

  void createWebView();
  void handleProcessFailure(COREWEBVIEW2_PROCESS_FAILED_KIND kind);
  void showLoadFailure();
  void postToPage(const std::wstring& message);
  HRESULT attachWebView(ICoreWebView2Controller* controller);
  void configureWebView();
  void connect(const Address& address);
  void showHosts();
  void openHost(const Address& address);
  void launchViewer(const std::wstring& url, bool muted);
  bool forgetLogin(const std::wstring& origin);
  void finishForgetting(const std::wstring& origin, HRESULT result);
  void refreshHostName();
  void close();
  void signOut();
  void resizeWebView();
  void toggleFullScreen();
  void setMuted(bool muted);
  void setDisplays(const std::vector<std::wstring>& idsAndLabels);
  void fillDisplayMenu();
  void openDisplay(size_t index);
  void showCurrentDisplay();

  void sendKey(const Forward& forward);
  void sendCtrlAltDel();
  void handlePageMessage(const std::wstring& message);
  void replyClipboard(const std::wstring& id, bool ok, const std::wstring& text = {});
  void setRemoteVisible(bool visible);
  static void CALLBACK desktopSwitched(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);

  HWND window_ = nullptr;
  HINSTANCE instance_ = nullptr;
  struct RemoteDisplay {
    std::wstring url;
    std::wstring label;
  };

  Address address_;
  std::vector<RemoteDisplay> displays_;
  std::vector<RemoteDisplay> menuDisplays_; // 메뉴가 열린 사이 목록이 바뀌어도 보이는 것을 연다
  HMENU displayMenu_ = nullptr;
  bool muted_ = false;
  FullScreen fullScreen_;
  bool hasKeyboard_ = false; // 키보드를 연결하지 못하면 전체 화면에서 나올 단축키도 없다
  bool isChoosingHost_ = false;
  bool isClosing_ = false;
  int pendingForgets_ = 0;
  std::wstring hostName_;
  KeyCapture capture_;
  bool remoteVisible_ = false;
  bool isAskingRetry_ = false;
  HWINEVENTHOOK desktopHook_ = nullptr;
  ULONGLONG pasteAllowedUntil_ = 0;
  Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller_;
  Microsoft::WRL::ComPtr<ICoreWebView2> webView_;
};

} // namespace viewer
