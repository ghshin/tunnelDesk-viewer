#pragma once
#include <cstdint>
#include <map>
#include <vector>

namespace viewer {

enum class HostPlatform { Windows, Mac };

// 저수준 키보드 훅이 알려주는 값. Windows API에 기대지 않아야 규칙만 따로 테스트할 수 있다.
struct KeyEvent {
  uint16_t virtualKey;
  uint16_t scanCode;
  bool extended;
  bool down;
  uint32_t timeMs = 0;
};

// 호스트가 아는 W3C KeyboardEvent.code의 번호. 0은 "호스트가 모르는 키"다.
using KeyCodeId = uint16_t;
const char* keyCodeName(KeyCodeId id);

enum Modifier : uint8_t { kShift = 1, kControl = 2, kAlt = 4, kMeta = 8 };

struct Forward {
  KeyCodeId code;
  bool down;
  bool repeat;
  uint8_t modifiers;
};

struct Outcome {
  bool consume = false; // 내 PC가 이 키를 보지 못하게 한다
  bool release = false; // 키보드를 내 PC로 되돌린다
  bool paste = false;   // 붙여넣기이므로 내 PC의 클립보드를 읽어도 된다
  std::vector<Forward> forwards;
};

// 키를 내 PC와 원격 중 어디로 보낼지 정한다.
// 누른 쪽이 뗌도 받아야 한쪽에 키가 눌린 채 남지 않는다.
class KeyRouter {
public:
  Outcome handle(const KeyEvent& event, bool armed, HostPlatform platform);
  // 원격에 눌린 키를 모두 뗀다. 손에 눌려 있는 키의 나머지 입력은 계속 삼킨다.
  std::vector<Forward> releaseHeld();
  // 보안 화면처럼 키를 볼 수 없던 동안의 상태를 모두 잊는다. 원격에 눌린 키도 뗀다.
  std::vector<Forward> reset();

private:
  struct Held {
    KeyCodeId sent;     // 원격에 눌려 있는 키. 보내지 않았거나 이미 뗐으면 0
    KeyCodeId physical; // 손에 눌려 있는 키
    uint32_t timeMs;
  };
  uint8_t modifiers(KeyCodeId Held::*code) const;

  std::map<uint32_t, Held> consumed_;
  std::map<uint32_t, uint32_t> passed_; // 키와 마지막 시각
};

} // namespace viewer
