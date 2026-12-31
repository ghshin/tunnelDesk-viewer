// 투명한 창으로 전체 화면을 켜고 끈다. 화면에는 보이지 않는다.
#include "FullScreen.h"
#include <cstdio>
#include <initializer_list>

using viewer::FullScreen;

#define CHECK(cond)                                                              \
  do {                                                                           \
    if (!(cond)) {                                                               \
      std::fprintf(stderr, "FAIL: %s (%s:%d)\n", #cond, __FILE__, __LINE__);     \
      return 1;                                                                  \
    }                                                                            \
  } while (0)

namespace {

const RECT kStart{100, 100, 740, 580};

HWND createTestWindow() {
  WNDCLASSW windowClass{};
  windowClass.lpfnWndProc = DefWindowProcW;
  windowClass.hInstance = GetModuleHandleW(nullptr);
  windowClass.lpszClassName = L"TunnelDeskViewerFullScreenTest";
  RegisterClassW(&windowClass);
  HMENU menu = CreateMenu();
  AppendMenuW(menu, MF_STRING, 1, L"Test");
  HWND window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, windowClass.lpszClassName,
                                L"", WS_OVERLAPPEDWINDOW, kStart.left, kStart.top, kStart.right - kStart.left,
                                kStart.bottom - kStart.top, nullptr, menu, windowClass.hInstance, nullptr);
  SetLayeredWindowAttributes(window, 0, 0, LWA_ALPHA);
  ShowWindow(window, SW_SHOWNOACTIVATE);
  return window;
}

RECT windowRect(HWND window) {
  RECT rect{};
  GetWindowRect(window, &rect);
  return rect;
}

bool fillsMonitor(HWND window) {
  MONITORINFO monitor{sizeof(monitor)};
  GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
  RECT client{};
  GetClientRect(window, &client);
  const RECT rect = windowRect(window);
  return EqualRect(&rect, &monitor.rcMonitor) && client.bottom == rect.bottom - rect.top && client.right == rect.right - rect.left;
}

int testRestoresPlaceAndMenu() {
  HWND window = createTestWindow();
  HMENU menu = GetMenu(window);
  FullScreen screen;
  screen.set(window, true);
  CHECK(screen.isOn() && fillsMonitor(window) && !GetMenu(window));
  screen.set(window, true); // 두 번 켜도 돌아갈 자리를 잊지 않는다
  screen.set(window, false);
  const RECT rect = windowRect(window);
  CHECK(!screen.isOn() && EqualRect(&rect, &kStart) && GetMenu(window) == menu);
  CHECK((GetWindowLongPtrW(window, GWL_STYLE) & WS_OVERLAPPEDWINDOW) == WS_OVERLAPPEDWINDOW);
  DestroyWindow(window);
  return 0;
}

int testRestoresMaximized() {
  HWND window = createTestWindow();
  ShowWindow(window, SW_MAXIMIZE);
  const RECT maximized = windowRect(window);
  FullScreen screen;
  screen.set(window, true);
  CHECK(fillsMonitor(window));
  screen.set(window, false);
  const RECT rect = windowRect(window);
  CHECK(IsZoomed(window) && EqualRect(&rect, &maximized));
  ShowWindow(window, SW_RESTORE);
  const RECT restored = windowRect(window);
  CHECK(EqualRect(&restored, &kStart));
  DestroyWindow(window);
  return 0;
}

// 되돌리기 키는 창을 최소화한다. 다시 열면 전체 화면이 그대로여야 한다.
int testSurvivesMinimize() {
  for (const bool maximized : {false, true}) {
    HWND window = createTestWindow();
    if (maximized) ShowWindow(window, SW_MAXIMIZE);
    FullScreen screen;
    screen.set(window, true);
    ShowWindow(window, SW_MINIMIZE);
    ShowWindow(window, SW_RESTORE);
    CHECK(fillsMonitor(window));
    ShowWindow(window, SW_MINIMIZE);
    WINDOWPLACEMENT moved{sizeof(moved)}; // 최소화한 동안 해상도가 바뀌어 크기가 맞지 않게 된 경우
    GetWindowPlacement(window, &moved);
    moved.rcNormalPosition = kStart;
    SetWindowPlacement(window, &moved);
    ShowWindow(window, SW_RESTORE);
    CHECK(!fillsMonitor(window));
    screen.fit(window);
    CHECK(fillsMonitor(window));
    ShowWindow(window, SW_MINIMIZE);
    screen.set(window, false); // 최소화한 동안 연결이 끊긴 경우
    CHECK(IsIconic(window));
    ShowWindow(window, SW_RESTORE);
    const RECT rect = windowRect(window);
    CHECK(maximized ? IsZoomed(window) : EqualRect(&rect, &kStart));
    DestroyWindow(window);
  }
  return 0;
}

} // namespace

int main() {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  if (testRestoresPlaceAndMenu() || testRestoresMaximized() || testSurvivesMinimize()) return 1;
  std::puts("ok");
  return 0;
}
