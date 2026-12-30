#pragma once
#include <windows.h>

namespace viewer {

// 창을 테두리와 메뉴 없이 모니터에 꽉 채우고, 끄면 원래 자리와 크기로 되돌린다.
class FullScreen {
public:
  bool isOn() const { return isOn_; }
  void set(HWND window, bool on);
  // 해상도나 모니터 구성이 바뀌면 지금 모니터에 다시 맞춘다.
  void fit(HWND window) const;

private:
  bool isOn_ = false;
  WINDOWPLACEMENT placement_{sizeof(WINDOWPLACEMENT)};
  HMENU menu_ = nullptr;
};

} // namespace viewer
