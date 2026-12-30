#pragma once
#include <cstdint>
#include <map>
#include <vector>

namespace viewer {

enum class HostPlatform { Windows, Mac };

// 호스트가 아는 W3C KeyboardEvent.code의 번호. 0은 "호스트가 모르는 키"다.
using KeyCodeId = uint16_t;
const char* keyCodeName(KeyCodeId id);
KeyCodeId findKeyCode(const char* name);

// 운영체제의 키 입력을 옮긴 값. 운영체제마다 다른 키 번호는 각 폴더에서 바꿔 넣는다.
struct KeyInput {
  uint32_t physicalKey; // 누름과 뗌을 짝짓는 번호. 같은 키면 언제나 같아야 한다
  KeyCodeId code;
  bool down;
  bool sendsKeyUp;      // 전용 한/영 키처럼 누름만 알려주는 키는 false
  uint32_t timeMs;
};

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
  bool fullScreen = false; // 전체 화면을 켜거나 끈다
  bool paste = false;   // 붙여넣기이므로 내 PC의 클립보드를 읽어도 된다
  std::vector<Forward> forwards;
};

// 키를 내 PC와 원격 중 어디로 보낼지 정한다.
// 누른 쪽이 뗌도 받아야 한쪽에 키가 눌린 채 남지 않는다.
class KeyRouter {
public:
  // togglesFullScreen: 창이 맨 앞이어서 전체 화면 키를 받는다. 원격 화면이 보이지 않아도 켜 둔다.
  Outcome handle(const KeyInput& event, bool armed, HostPlatform platform, bool togglesFullScreen = false);
  // 원격에 눌린 키를 모두 뗀다. 손에 눌려 있는 키의 나머지 입력은 계속 삼킨다.
  std::vector<Forward> releaseHeld();
  // 보안 화면처럼 키를 볼 수 없던 동안의 상태를 모두 잊는다. 원격에 눌린 키도 뗀다.
  std::vector<Forward> reset();
  bool owns(uint32_t physicalKey) const { return consumed_.contains(physicalKey); }

private:
  struct Held {
    KeyCodeId sent;     // 원격에 눌려 있는 키. 보내지 않았거나 이미 뗐으면 0
    KeyCodeId physical; // 손에 눌려 있는 키
    uint32_t timeMs;
  };
  struct Passed {
    KeyCodeId code;
    uint32_t timeMs;
  };
  uint8_t modifiers(KeyCodeId Held::*code) const;
  uint8_t pressedModifiers() const; // 어느 쪽으로 보냈든 손에 눌려 있는 수정자

  std::map<uint32_t, Held> consumed_;
  std::map<uint32_t, Passed> passed_;
};

} // namespace viewer
