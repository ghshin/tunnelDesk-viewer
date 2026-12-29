#pragma once
// Swift에서 C++ 규칙을 쓰기 위한 C 연결부. 규칙의 설명은 KeyRouter.h, Address.h, HostList.h에 있다.
#include <stdbool.h>
#include <stddef.h>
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
// url은 VIEWER_MAX_ADDRESS 바이트여야 한다. 형식이 다른 번호면 false다.
bool viewerDisplayUrl(const char* origin, const char* encodedId, char* url);
bool viewerReloadUrl(const char* current, const char* origin, char* url);

// 접속 목록은 "주소<탭>이름" 줄을 줄 바꿈으로 이은 글자다. 돌려받은 글자는 viewerFreeText로 놓는다.
wchar_t* viewerHostsClean(const wchar_t* hosts);
wchar_t* viewerHostsWithRecent(const wchar_t* hosts, const wchar_t* origin);
wchar_t* viewerHostsWithName(const wchar_t* hosts, const wchar_t* origin, const wchar_t* name, bool byUser);
wchar_t* viewerHostsWithout(const wchar_t* hosts, const wchar_t* origin);
wchar_t* viewerHostLabel(const wchar_t* origin, const wchar_t* name);
void viewerFreeText(wchar_t* text);

#ifdef __cplusplus
}
#endif
