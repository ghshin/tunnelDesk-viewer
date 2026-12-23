#include "WindowsKeys.h"

namespace viewer {
namespace {

constexpr uint16_t kVkHangul = 0x15;
constexpr uint16_t kVkHanja = 0x19;
// 이 비트가 켜진 키는 AltGr이나 NumLock 때문에 Windows가 만들어 낸 가짜 입력이다.
constexpr uint16_t kFakeScanBit = 0x200;
// 프로그램이 넣은 글자다. 스캔 코드 자리에 키가 아니라 유니코드 값이 들어 있다.
constexpr uint16_t kVkPacket = 0xE7;

struct VirtualKeyName { uint16_t virtualKey; const char* name; };
struct ScanName { uint16_t scanCode; bool extended; const char* name; };

// 훅에서는 스캔 코드가 비어 있거나 다른 키와 겹치는 키가 있어 가상 키로 찾는다.
constexpr VirtualKeyName kByVirtualKey[] = {
  {0xA0, "ShiftLeft"}, {0xA1, "ShiftRight"}, {0xA2, "ControlLeft"}, {0xA3, "ControlRight"},
  {0xA4, "AltLeft"}, {0xA5, "AltRight"}, {0x5B, "MetaLeft"}, {0x5C, "MetaRight"},
  {kVkHangul, "Lang1"}, {kVkHanja, "Lang2"}, {0x13, "Pause"}, {0x03, "Pause"}, {0x90, "NumLock"},
  {0x2C, "PrintScreen"}, {0xAD, "AudioVolumeMute"}, {0xAE, "AudioVolumeDown"}, {0xAF, "AudioVolumeUp"},
  {0xB0, "MediaTrackNext"}, {0xB1, "MediaTrackPrevious"}, {0xB2, "MediaStop"}, {0xB3, "MediaPlayPause"},
};

constexpr ScanName kByScanCode[] = {
  {0x01, false, "Escape"}, {0x02, false, "Digit1"}, {0x03, false, "Digit2"}, {0x04, false, "Digit3"},
  {0x05, false, "Digit4"}, {0x06, false, "Digit5"}, {0x07, false, "Digit6"}, {0x08, false, "Digit7"},
  {0x09, false, "Digit8"}, {0x0A, false, "Digit9"}, {0x0B, false, "Digit0"}, {0x0C, false, "Minus"},
  {0x0D, false, "Equal"}, {0x0E, false, "Backspace"}, {0x0F, false, "Tab"}, {0x10, false, "KeyQ"},
  {0x11, false, "KeyW"}, {0x12, false, "KeyE"}, {0x13, false, "KeyR"}, {0x14, false, "KeyT"},
  {0x15, false, "KeyY"}, {0x16, false, "KeyU"}, {0x17, false, "KeyI"}, {0x18, false, "KeyO"},
  {0x19, false, "KeyP"}, {0x1A, false, "BracketLeft"}, {0x1B, false, "BracketRight"}, {0x1C, false, "Enter"},
  {0x1E, false, "KeyA"}, {0x1F, false, "KeyS"}, {0x20, false, "KeyD"}, {0x21, false, "KeyF"},
  {0x22, false, "KeyG"}, {0x23, false, "KeyH"}, {0x24, false, "KeyJ"}, {0x25, false, "KeyK"},
  {0x26, false, "KeyL"}, {0x27, false, "Semicolon"}, {0x28, false, "Quote"}, {0x29, false, "Backquote"},
  {0x2B, false, "Backslash"}, {0x2C, false, "KeyZ"}, {0x2D, false, "KeyX"}, {0x2E, false, "KeyC"},
  {0x2F, false, "KeyV"}, {0x30, false, "KeyB"}, {0x31, false, "KeyN"}, {0x32, false, "KeyM"},
  {0x33, false, "Comma"}, {0x34, false, "Period"}, {0x35, false, "Slash"}, {0x37, false, "NumpadMultiply"},
  {0x39, false, "Space"}, {0x3A, false, "CapsLock"}, {0x3B, false, "F1"}, {0x3C, false, "F2"},
  {0x3D, false, "F3"}, {0x3E, false, "F4"}, {0x3F, false, "F5"}, {0x40, false, "F6"}, {0x41, false, "F7"},
  {0x42, false, "F8"}, {0x43, false, "F9"}, {0x44, false, "F10"}, {0x46, false, "ScrollLock"},
  {0x47, false, "Numpad7"}, {0x48, false, "Numpad8"}, {0x49, false, "Numpad9"}, {0x4A, false, "NumpadSubtract"},
  {0x4B, false, "Numpad4"}, {0x4C, false, "Numpad5"}, {0x4D, false, "Numpad6"}, {0x4E, false, "NumpadAdd"},
  {0x4F, false, "Numpad1"}, {0x50, false, "Numpad2"}, {0x51, false, "Numpad3"}, {0x52, false, "Numpad0"},
  {0x53, false, "NumpadDecimal"}, {0x56, false, "IntlBackslash"}, {0x57, false, "F11"}, {0x58, false, "F12"},
  {0x64, false, "F13"}, {0x65, false, "F14"}, {0x66, false, "F15"}, {0x67, false, "F16"}, {0x68, false, "F17"},
  {0x69, false, "F18"}, {0x6A, false, "F19"}, {0x6B, false, "F20"}, {0x6C, false, "F21"}, {0x6D, false, "F22"},
  {0x6E, false, "F23"}, {0x76, false, "F24"},
  {0x1C, true, "NumpadEnter"}, {0x35, true, "NumpadDivide"}, {0x47, true, "Home"}, {0x48, true, "ArrowUp"},
  {0x49, true, "PageUp"}, {0x4B, true, "ArrowLeft"}, {0x4D, true, "ArrowRight"}, {0x4F, true, "End"},
  {0x50, true, "ArrowDown"}, {0x51, true, "PageDown"}, {0x52, true, "Insert"}, {0x53, true, "Delete"},
  {0x5D, true, "ContextMenu"},
  {0x59, false, "NumpadEqual"}, {0x70, false, "KanaMode"}, {0x73, false, "IntlRo"}, {0x79, false, "Convert"},
  {0x7B, false, "NonConvert"}, {0x7D, false, "IntlYen"}, {0x7E, false, "NumpadComma"},
};

const char* findName(const WindowsKeyEvent& event) {
  if ((event.scanCode & kFakeScanBit) || event.virtualKey == kVkPacket) return "";
  for (const auto& entry : kByVirtualKey) {
    if (entry.virtualKey == event.virtualKey) return entry.name;
  }
  for (const auto& entry : kByScanCode) {
    if (entry.scanCode == event.scanCode && entry.extended == event.extended) return entry.name;
  }
  return "";
}

// NumLock 상태에 따라 가상 키가 달라지므로 스캔 코드로 같은 키인지 판단한다.
uint32_t physicalKey(const WindowsKeyEvent& event) {
  constexpr uint32_t kExtendedBit = 0x10000, kVirtualKeyBit = 0x20000;
  return event.scanCode ? event.scanCode | (event.extended ? kExtendedBit : 0) : event.virtualKey | kVirtualKeyBit;
}

bool isLanguageKey(const WindowsKeyEvent& event) {
  return event.virtualKey == kVkHangul || event.virtualKey == kVkHanja;
}

// 오른쪽 Alt와 Ctrl 자리의 한/영과 한자 키는 뗌을 보내지만, 전용 키는 누름만 보내는 키보드가 있다.
bool sendsKeyUp(const WindowsKeyEvent& event) {
  return !isLanguageKey(event) || (event.extended && (event.scanCode == 0x38 || event.scanCode == 0x1D));
}

} // namespace

KeyInput translateKey(const WindowsKeyEvent& event) {
  return {physicalKey(event), findKeyCode(findName(event)), event.down, sendsKeyUp(event), event.timeMs};
}

} // namespace viewer
