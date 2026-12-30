#include "FullScreen.h"

namespace viewer {

void FullScreen::set(HWND window, bool on) {
  if (on == isOn_) return;
  const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
  if (on) {
    if (IsIconic(window) || !GetWindowPlacement(window, &placement_)) return;
    menu_ = GetMenu(window);
    isOn_ = true;
    // 최대화 표시를 남기면 최소화했다가 돌아올 때 작업 표시줄을 뺀 크기로 줄어들 수 있다.
    SetWindowLongPtrW(window, GWL_STYLE, style & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW | WS_MAXIMIZE));
    SetMenu(window, nullptr);
    fit(window);
    return;
  }
  isOn_ = false;
  SetWindowLongPtrW(window, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
  SetMenu(window, menu_);
  WINDOWPLACEMENT placement = placement_;
  if (IsIconic(window)) { // 내 PC를 쓰는 중에 원격 창이 튀어나오지 않게 한다
    if (placement.showCmd == SW_SHOWMAXIMIZED) placement.flags |= WPF_RESTORETOMAXIMIZED;
    placement.showCmd = SW_SHOWMINNOACTIVE;
  }
  SetWindowPlacement(window, &placement);
  SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void FullScreen::fit(HWND window) const {
  if (!isOn_ || IsIconic(window)) return;
  MONITORINFO monitor{sizeof(monitor)};
  if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) return;
  const RECT& area = monitor.rcMonitor;
  RECT current{};
  if (GetWindowRect(window, &current) && EqualRect(&current, &area) && !(GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION)) return;
  SetWindowPos(window, nullptr, area.left, area.top, area.right - area.left, area.bottom - area.top,
               SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

} // namespace viewer
