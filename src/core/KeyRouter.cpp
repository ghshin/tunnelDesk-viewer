#include "KeyRouter.h"
#include <cstring>
#include <iterator>

namespace viewer {
namespace {

// 자동 반복은 가장 느린 설정에서도 1초 안에 온다. 더 오래됐으면 뗌을 놓친 것이다.
constexpr uint32_t kMaxRepeatGapMs = 1200;

// 호스트가 아는 W3C KeyboardEvent.code
constexpr const char* kKeyCodeNames[] = {
  "ShiftLeft", "ShiftRight", "ControlLeft", "ControlRight", "AltLeft", "AltRight", "MetaLeft", "MetaRight",
  "Lang1", "Lang2", "Pause", "NumLock", "PrintScreen", "AudioVolumeMute", "AudioVolumeDown", "AudioVolumeUp",
  "MediaTrackNext", "MediaTrackPrevious", "MediaStop", "MediaPlayPause", "Escape", "Digit1", "Digit2",
  "Digit3", "Digit4", "Digit5", "Digit6", "Digit7", "Digit8", "Digit9", "Digit0", "Minus", "Equal",
  "Backspace", "Tab", "KeyQ", "KeyW", "KeyE", "KeyR", "KeyT", "KeyY", "KeyU", "KeyI", "KeyO", "KeyP",
  "BracketLeft", "BracketRight", "Enter", "KeyA", "KeyS", "KeyD", "KeyF", "KeyG", "KeyH", "KeyJ", "KeyK",
  "KeyL", "Semicolon", "Quote", "Backquote", "Backslash", "KeyZ", "KeyX", "KeyC", "KeyV", "KeyB", "KeyN",
  "KeyM", "Comma", "Period", "Slash", "NumpadMultiply", "Space", "CapsLock", "F1", "F2", "F3", "F4", "F5",
  "F6", "F7", "F8", "F9", "F10", "ScrollLock", "Numpad7", "Numpad8", "Numpad9", "NumpadSubtract", "Numpad4",
  "Numpad5", "Numpad6", "NumpadAdd", "Numpad1", "Numpad2", "Numpad3", "Numpad0", "NumpadDecimal",
  "IntlBackslash", "F11", "F12", "F13", "F14", "F15", "F16", "F17", "F18", "F19", "F20", "F21", "F22", "F23",
  "F24", "NumpadEnter", "NumpadDivide", "Home", "ArrowUp", "PageUp", "ArrowLeft", "ArrowRight", "End",
  "ArrowDown", "PageDown", "Insert", "Delete", "ContextMenu", "NumpadEqual", "KanaMode", "IntlRo", "Convert",
  "NonConvert", "IntlYen", "NumpadComma", "Fn",
};

// macOS의 "다음 입력 소스 선택" 기본 단축키다. 원격에서 넣은 Caps Lock으로는 언어가 바뀌지 않는다.
void appendMacLanguageSwitch(std::vector<Forward>& forwards) {
  static const KeyCodeId control = findKeyCode("ControlLeft"), option = findKeyCode("AltLeft"), space = findKeyCode("Space");
  constexpr uint8_t kBoth = kControl | kAlt;
  forwards.insert(forwards.end(), {
    {control, true, false, kControl}, {option, true, false, kBoth}, {space, true, false, kBoth},
    {space, false, false, kBoth}, {option, false, false, kControl}, {control, false, false, 0},
  });
}

uint8_t modifierBit(KeyCodeId code) {
  const char* name = keyCodeName(code);
  if (std::strncmp(name, "Shift", 5) == 0) return kShift;
  if (std::strncmp(name, "Control", 7) == 0) return kControl;
  if (std::strncmp(name, "Alt", 3) == 0) return kAlt;
  if (std::strncmp(name, "Meta", 4) == 0) return kMeta;
  return 0;
}

// 이 앱이 직접 쓰는 단축키는 모두 이 조합에 키 하나를 더한 것이다.
constexpr uint8_t kAppChord = kControl | kAlt | kShift;

} // namespace

const char* keyCodeName(KeyCodeId id) {
  return id >= 1 && id <= std::size(kKeyCodeNames) ? kKeyCodeNames[id - 1] : "";
}

KeyCodeId findKeyCode(const char* name) {
  for (size_t i = 0; i < std::size(kKeyCodeNames); ++i) {
    if (std::strcmp(kKeyCodeNames[i], name) == 0) return static_cast<KeyCodeId>(i + 1);
  }
  return 0;
}

uint8_t KeyRouter::modifiers(KeyCodeId Held::*code) const {
  uint8_t held = 0;
  for (const auto& [key, state] : consumed_) held |= modifierBit(state.*code);
  return held;
}

uint8_t KeyRouter::pressedModifiers() const {
  uint8_t held = modifiers(&Held::physical);
  for (const auto& [key, state] : passed_) held |= modifierBit(state.code);
  return held;
}

Outcome KeyRouter::handle(const KeyInput& event, bool armed, HostPlatform platform, bool togglesFullScreen) {
  const uint32_t key = event.physicalKey;
  const char* name = keyCodeName(event.code);
  Outcome outcome;

  if (!event.down) {
    passed_.erase(key);
    const auto held = consumed_.find(key);
    if (held == consumed_.end()) return outcome;
    const KeyCodeId sent = held->second.sent;
    consumed_.erase(held);
    outcome.consume = true;
    if (sent) outcome.forwards.push_back({sent, false, false, modifiers(&Held::sent)});
    return outcome;
  }

  if (const auto passed = passed_.find(key); passed != passed_.end()) {
    if (event.timeMs - passed->second.timeMs <= kMaxRepeatGapMs) {
      passed->second.timeMs = event.timeMs;
      return outcome;
    }
    passed_.erase(passed);
  }

  if (const auto held = consumed_.find(key); held != consumed_.end()) {
    Held& state = held->second;
    if (event.sendsKeyUp && event.timeMs - state.timeMs <= kMaxRepeatGapMs) {
      state.timeMs = event.timeMs;
      outcome.consume = true;
      if (armed && state.sent) outcome.forwards.push_back({state.sent, true, true, modifiers(&Held::sent)});
      return outcome;
    }
    const KeyCodeId sent = state.sent;
    consumed_.erase(held);
    if (sent) outcome.forwards.push_back({sent, false, false, modifiers(&Held::sent)});
  }

  if (togglesFullScreen && std::strcmp(name, "Enter") == 0 && pressedModifiers() == kAppChord) {
    outcome.consume = outcome.fullScreen = true;
    outcome.forwards = releaseHeld();
    consumed_[key] = {0, 0, event.timeMs};
    return outcome;
  }

  if (!armed) {
    // 뗌이 없는 키를 기억하면 원격 화면으로 옮긴 뒤의 다음 누름까지 내 PC로 간다.
    if (event.sendsKeyUp) passed_[key] = {event.code, event.timeMs};
    return outcome;
  }

  outcome.consume = true;
  // 원격에 보낸 키가 아니라 손에 눌린 키로 판단해야 상태가 막 바뀐 뒤에도 빠져나올 수 있다.
  if (std::strcmp(name, "Escape") == 0 && modifiers(&Held::physical) == kAppChord) {
    outcome.release = true;
    outcome.forwards = releaseHeld();
    consumed_[key] = {0, 0, event.timeMs};
    return outcome;
  }

  const KeyCodeId code = event.code;
  const bool isHangul = std::strcmp(name, "Lang1") == 0;
  if (isHangul || std::strcmp(name, "Lang2") == 0) {
    const uint8_t held = modifiers(&Held::sent);
    consumed_[key] = {0, 0, event.timeMs};
    if (isHangul && platform == HostPlatform::Mac) {
      if (!held) appendMacLanguageSwitch(outcome.forwards);
      return outcome;
    }
    outcome.forwards.push_back({code, true, false, held});
    outcome.forwards.push_back({code, false, false, held});
    return outcome;
  }

  consumed_[key] = {code, code, event.timeMs};
  if (!code) return outcome;
  const uint8_t held = modifiers(&Held::sent);
  outcome.forwards.push_back({code, true, false, held});
  outcome.paste = std::strcmp(name, "KeyV") == 0 && (held & (kControl | kMeta)) && !(held & kAlt);
  return outcome;
}

std::vector<Forward> KeyRouter::releaseHeld() {
  std::vector<Forward> released;
  for (auto& [key, state] : consumed_) {
    if (state.sent) released.push_back({state.sent, false, false, 0});
    state.sent = 0;
  }
  return released;
}

std::vector<Forward> KeyRouter::reset() {
  auto released = releaseHeld();
  consumed_.clear();
  passed_.clear();
  return released;
}

} // namespace viewer
