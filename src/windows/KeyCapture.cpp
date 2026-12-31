#include "KeyCapture.h"
#include "WindowsKeys.h"
#include <future>

namespace viewer {
namespace {
KeyCapture* activeCapture = nullptr; // 훅 함수에는 사용자 데이터를 넘길 수 없다
constexpr UINT kReinstallMessage = WM_APP;

// 이 앱이 삼킨 키는 나오지 않는다.
uint8_t localModifiers() {
  const auto isDown = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
  return (isDown(VK_SHIFT) ? kShift : 0) | (isDown(VK_CONTROL) ? kControl : 0) | (isDown(VK_MENU) ? kAlt : 0) |
         (isDown(VK_LWIN) || isDown(VK_RWIN) ? kMeta : 0);
}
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
  thread_ = std::thread([this, started = std::move(started)]() mutable {
    MSG message;
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE); // 메시지 큐를 만든다
    threadId_ = GetCurrentThreadId();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, hookProcedure, GetModuleHandleW(nullptr), 0);
    started.set_value(hook != nullptr);
    if (!hook) return;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
      // 응답이 늦으면 Windows가 알리지 않고 훅을 뺄 수 있어, 창이 앞에 올 때마다 다시 건다.
      if (message.message != kReinstallMessage) continue;
      UnhookWindowsHookEx(hook);
      hook = SetWindowsHookExW(WH_KEYBOARD_LL, hookProcedure, GetModuleHandleW(nullptr), 0);
    }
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

// 이미 보낸 누름과 같은 메시지 큐를 써야 뗌이 누름보다 먼저 도착하지 않는다.
void KeyCapture::post(const std::vector<Forward>& forwards, bool paste) {
  for (const auto& forward : forwards) PostMessageW(window_, kForwardMessage, packForward(forward, paste), 0);
}

void KeyCapture::releaseHeld() {
  std::lock_guard lock(routerMutex_);
  post(router_.releaseHeld());
}

void KeyCapture::reset() {
  std::lock_guard lock(routerMutex_);
  post(router_.reset());
}

void KeyCapture::resume() {
  suspended_ = false;
  if (threadId_) PostThreadMessageW(threadId_, kReinstallMessage, 0, 0);
}

LRESULT CALLBACK KeyCapture::hookProcedure(int code, WPARAM message, LPARAM data) {
  if (code == HC_ACTION && activeCapture && activeCapture->handle(*reinterpret_cast<KBDLLHOOKSTRUCT*>(data))) return 1;
  return CallNextHookEx(nullptr, code, message, data);
}

bool KeyCapture::handle(const KBDLLHOOKSTRUCT& data) {
  UINT scanCode = data.scanCode;
  bool extended = (data.flags & LLKHF_EXTENDED) != 0;
  if (scanCode == 0) { // 다른 프로그램이 스캔 코드 없이 넣은 키
    const UINT mapped = MapVirtualKeyW(data.vkCode, MAPVK_VK_TO_VSC_EX);
    scanCode = mapped & 0xFF;
    extended = (mapped & 0xFF00) != 0;
  }
  const WindowsKeyEvent event{static_cast<uint16_t>(data.vkCode), static_cast<uint16_t>(scanCode), extended,
                       (data.flags & LLKHF_UP) == 0, data.time};
  const bool isInFront = !menuOpen_ && !suspended_ && GetForegroundWindow() == window_;
  std::lock_guard lock(routerMutex_);
  const Outcome outcome = router_.handle(translateKey(event), remoteVisible_ && isInFront, platform_,
                                         isInFront ? std::optional(localModifiers()) : std::nullopt);
  if (outcome.release) suspended_ = true; // 화면이 멈춰 최소화하지 못해도 키보드는 바로 돌려준다
  post(outcome.forwards, outcome.paste);
  if (outcome.release) PostMessageW(window_, kReleaseMessage, 0, 0);
  if (outcome.fullScreen) PostMessageW(window_, kFullScreenMessage, 0, 0);
  return outcome.consume;
}

} // namespace viewer
