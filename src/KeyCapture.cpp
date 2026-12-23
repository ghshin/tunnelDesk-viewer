#include "KeyCapture.h"
#include <future>

namespace viewer {
namespace {
KeyCapture* activeCapture = nullptr; // 훅 함수에는 사용자 데이터를 넘길 수 없다
} // namespace

WPARAM KeyCapture::packForward(const Forward& forward, bool paste) {
  return static_cast<WPARAM>(forward.code) | (static_cast<WPARAM>(forward.modifiers) << 16) |
         (static_cast<WPARAM>(forward.down) << 24) | (static_cast<WPARAM>(forward.repeat) << 25) |
         (paste ? kPasteBit : 0);
}

Forward KeyCapture::unpackForward(WPARAM packed) {
  return {static_cast<KeyCodeId>(packed & 0xFFFF), ((packed >> 24) & 1) != 0, ((packed >> 25) & 1) != 0,
          static_cast<uint8_t>((packed >> 16) & 0xFF)};
}

bool KeyCapture::start(HWND window) {
  window_ = window;
  activeCapture = this;
  std::promise<bool> started;
  auto result = started.get_future();
  thread_ = std::thread([this, &started] {
    MSG message;
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE); // 메시지 큐를 만든다
    threadId_ = GetCurrentThreadId();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, hookProcedure, GetModuleHandleW(nullptr), 0);
    started.set_value(hook != nullptr);
    if (!hook) return;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {}
    UnhookWindowsHookEx(hook);
  });
  return result.get();
}

KeyCapture::~KeyCapture() {
  if (thread_.joinable()) {
    PostThreadMessageW(threadId_, WM_QUIT, 0, 0);
    thread_.join();
  }
  activeCapture = nullptr;
}

void KeyCapture::releaseHeld() {
  std::lock_guard lock(routerMutex_);
  router_.releaseHeld();
}

void KeyCapture::reset() {
  std::lock_guard lock(routerMutex_);
  router_.reset();
}

LRESULT CALLBACK KeyCapture::hookProcedure(int code, WPARAM message, LPARAM data) {
  if (code == HC_ACTION && activeCapture && activeCapture->handle(*reinterpret_cast<KBDLLHOOKSTRUCT*>(data))) return 1;
  return CallNextHookEx(nullptr, code, message, data);
}

bool KeyCapture::handle(const KBDLLHOOKSTRUCT& data) {
  const KeyEvent event{static_cast<uint16_t>(data.vkCode), static_cast<uint16_t>(data.scanCode),
                       (data.flags & LLKHF_EXTENDED) != 0, (data.flags & LLKHF_UP) == 0};
  const bool armed = remoteVisible_ && !menuOpen_ && GetForegroundWindow() == window_;
  Outcome outcome;
  {
    std::lock_guard lock(routerMutex_);
    outcome = router_.handle(event, armed, platform_);
  }
  for (const auto& forward : outcome.forwards) {
    PostMessageW(window_, kForwardMessage, packForward(forward, outcome.paste), 0);
  }
  if (outcome.release) PostMessageW(window_, kReleaseMessage, 0, 0);
  return outcome.consume;
}

} // namespace viewer
