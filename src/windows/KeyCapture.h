#pragma once
#include "KeyRouter.h"
#include <atomic>
#include <mutex>
#include <thread>
#include <windows.h>

namespace viewer {

// 저수준 키보드 훅. 늦게 답하면 Windows가 훅을 무시하므로 화면과 다른 스레드에서 돌린다.
class KeyCapture {
public:
  // wParam은 packForward 값이다. 순서대로 도착한다.
  static constexpr UINT kForwardMessage = WM_APP + 1;
  static constexpr UINT kReleaseMessage = WM_APP + 2;
  static constexpr UINT kFullScreenMessage = WM_APP + 7;
  static constexpr WPARAM kPasteBit = 1u << 26;

  ~KeyCapture();
  bool start(HWND window);
  void setRemoteVisible(bool visible) { remoteVisible_ = visible; }
  void setMenuOpen(bool open) { menuOpen_ = open; }
  // 되돌리기 키를 누르면 훅이 스스로 멈추고, 창이 다시 앞에 오면 이 함수로 다시 시작한다.
  void resume();
  void setPlatform(HostPlatform platform) { platform_ = platform; }
  void releaseHeld();
  void reset();

  static WPARAM packForward(const Forward& forward, bool paste);
  static Forward unpackForward(WPARAM packed);

private:
  static LRESULT CALLBACK hookProcedure(int code, WPARAM message, LPARAM data);
  bool handle(const KBDLLHOOKSTRUCT& data);
  void post(const std::vector<Forward>& forwards, bool paste = false);

  HWND window_ = nullptr;
  std::thread thread_;
  std::atomic<DWORD> threadId_ = 0;
  std::atomic_bool remoteVisible_ = false;
  std::atomic_bool menuOpen_ = false;
  std::atomic_bool suspended_ = false;
  std::atomic<HostPlatform> platform_ = HostPlatform::Windows;
  std::mutex routerMutex_;
  KeyRouter router_;
};

} // namespace viewer
