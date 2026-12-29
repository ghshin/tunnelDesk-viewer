#pragma once
#include "KeyRouter.h"

namespace viewer {

// 저수준 키보드 훅이 알려주는 값
struct WindowsKeyEvent {
  uint16_t virtualKey;
  uint16_t scanCode;
  bool extended;
  bool down;
  uint32_t timeMs = 0;
};

KeyInput translateKey(const WindowsKeyEvent& event);

} // namespace viewer
