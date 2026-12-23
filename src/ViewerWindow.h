#pragma once
#include "Address.h"
#include "KeyCapture.h"
#include <WebView2.h>
#include <string>
#include <windows.h>
#include <wrl/client.h>

namespace viewer {

class ViewerWindow {
public:
  bool create(HINSTANCE instance, int show, const std::wstring& initialAddress);

private:
  static LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM w, LPARAM l);
  LRESULT handleMessage(UINT message, WPARAM w, LPARAM l);
  void handleCommand(int command);

  void createWebView();
  HRESULT attachWebView(ICoreWebView2Controller* controller);
  void configureWebView();
  void connect(const Address& address);
  void askAddress();
  void signOut();
  void resizeWebView();

  void sendKey(const Forward& forward);
  void sendCtrlAltDel();
  void handlePageMessage(const std::wstring& message);
  void replyClipboard(const std::wstring& id, bool ok, const std::wstring& text = {});
  void setRemoteVisible(bool visible);

  HWND window_ = nullptr;
  HINSTANCE instance_ = nullptr;
  Address address_;
  KeyCapture capture_;
  bool remoteVisible_ = false;
  bool isAskingRetry_ = false;
  ULONGLONG pasteAllowedUntil_ = 0;
  Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller_;
  Microsoft::WRL::ComPtr<ICoreWebView2> webView_;
};

} // namespace viewer
