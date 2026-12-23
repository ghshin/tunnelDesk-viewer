#pragma once
// Swift에서 C++ 규칙을 쓰기 위한 C 연결부. 규칙의 설명은 KeyRouter.h와 Address.h에 있다.
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { VIEWER_MAX_FORWARDS = 64, VIEWER_MAX_ADDRESS = 1024 };

typedef struct ViewerRouter ViewerRouter;

typedef struct {
  uint16_t code;
  bool down;
  bool repeat;
  uint8_t modifiers;
} ViewerForward;

typedef struct {
  bool consume;
  bool release;
  bool paste;
  int32_t count;
  ViewerForward forwards[VIEWER_MAX_FORWARDS];
} ViewerOutcome;

typedef struct {
  uint32_t physicalKey;
  uint16_t code;
  bool down;
  bool sendsKeyUp;
  uint32_t timeMs;
} ViewerKeyInput;

ViewerRouter* viewerRouterCreate(void);
void viewerRouterDestroy(ViewerRouter* router);
void viewerRouterHandle(ViewerRouter* router, const ViewerKeyInput* input, bool armed, bool hostIsMac, ViewerOutcome* outcome);
void viewerRouterReleaseHeld(ViewerRouter* router, ViewerOutcome* outcome);
void viewerRouterReset(ViewerRouter* router, ViewerOutcome* outcome);
// 원격으로 보냈거나 삼킨 키인지. 그렇다면 나머지 입력도 규칙에 넘겨야 한다.
bool viewerRouterOwns(const ViewerRouter* router, uint32_t physicalKey);

uint16_t viewerFindKeyCode(const char* name);
const char* viewerKeyCodeName(uint16_t code);

// url과 origin은 각각 VIEWER_MAX_ADDRESS 바이트여야 한다.
bool viewerParseAddress(const char* text, char* url, char* origin);
bool viewerIsSameOrigin(const char* url, const char* origin);

#ifdef __cplusplus
}
#endif
