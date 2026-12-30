#include "Address.h"
#include "HostList.h"
#include "KeyRouter.h"
#include "WindowsKeys.h"
#include "include/ViewerCore.h"
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

using namespace viewer;

#define CHECK(cond)                                                              \
  do {                                                                           \
    if (!(cond)) {                                                               \
      std::fprintf(stderr, "FAIL: %s (%s:%d)\n", #cond, __FILE__, __LINE__);     \
      return 1;                                                                  \
    }                                                                            \
  } while (0)

namespace {

constexpr WindowsKeyEvent kAltDown{0xA4, 0x38, false, true}, kAltUp{0xA4, 0x38, false, false};
constexpr WindowsKeyEvent kTabDown{0x09, 0x0F, false, true}, kTabUp{0x09, 0x0F, false, false};
constexpr WindowsKeyEvent kWinDown{0x5B, 0x5B, true, true}, kWinUp{0x5B, 0x5B, true, false};
constexpr WindowsKeyEvent kCtrlDown{0xA2, 0x1D, false, true}, kCtrlUp{0xA2, 0x1D, false, false};
constexpr WindowsKeyEvent kShiftDown{0xA0, 0x2A, false, true};
constexpr WindowsKeyEvent kEscDown{0x1B, 0x01, false, true}, kEscUp{0x1B, 0x01, false, false};
constexpr WindowsKeyEvent kEnterDown{0x0D, 0x1C, false, true}, kEnterUp{0x0D, 0x1C, false, false};
constexpr WindowsKeyEvent kVDown{0x56, 0x2F, false, true};

// 실제 앱처럼 Windows의 키 번호를 바꿔서 규칙에 넣는다.
struct TestRouter : KeyRouter {
  Outcome handle(const WindowsKeyEvent& event, bool armed, HostPlatform platform,
                 std::optional<uint8_t> localModifiers = std::nullopt) {
    return KeyRouter::handle(translateKey(event), armed, platform, localModifiers);
  }
};

std::string describe(const Outcome& outcome) {
  std::string text = outcome.consume ? "consume" : "pass";
  for (const auto& forward : outcome.forwards) {
    text += std::string(forward.down ? " +" : " -") + keyCodeName(forward.code) + ":" + std::to_string(forward.modifiers);
    if (forward.repeat) text += "r";
  }
  if (outcome.release) text += " release";
  if (outcome.fullScreen) text += " fullScreen";
  if (outcome.paste) text += " paste";
  return text;
}

int testForwardsSystemShortcuts() {
  TestRouter router;
  CHECK(describe(router.handle(kAltDown, true, HostPlatform::Windows)) == "consume +AltLeft:4");
  CHECK(describe(router.handle(kTabDown, true, HostPlatform::Windows)) == "consume +Tab:4");
  CHECK(describe(router.handle(kTabDown, true, HostPlatform::Windows)) == "consume +Tab:4r");
  CHECK(describe(router.handle(kTabUp, true, HostPlatform::Windows)) == "consume -Tab:4");
  CHECK(describe(router.handle(kAltUp, true, HostPlatform::Windows)) == "consume -AltLeft:0");
  CHECK(describe(router.handle(kWinDown, true, HostPlatform::Mac)) == "consume +MetaLeft:8");
  CHECK(describe(router.handle(kWinUp, true, HostPlatform::Mac)) == "consume -MetaLeft:0");
  return 0;
}

int testLeavesKeysAloneWhenNotArmed() {
  TestRouter router;
  CHECK(describe(router.handle(kWinDown, false, HostPlatform::Windows)) == "pass");
  CHECK(describe(router.handle(kWinUp, false, HostPlatform::Windows)) == "pass");
  return 0;
}

// Alt+Tab으로 viewer에 들어오면 Alt의 눌림은 내 PC가, 뗌은 viewer가 보게 된다.
int testKeyBelongsToWhoeverSawThePress() {
  TestRouter router;
  CHECK(describe(router.handle(kAltDown, false, HostPlatform::Windows)) == "pass");
  CHECK(describe(router.handle(kAltDown, true, HostPlatform::Windows)) == "pass");
  CHECK(describe(router.handle(kAltUp, true, HostPlatform::Windows)) == "pass");
  CHECK(describe(router.handle(kCtrlDown, true, HostPlatform::Windows)) == "consume +ControlLeft:2");
  CHECK(describe(router.handle(kCtrlUp, false, HostPlatform::Windows)) == "consume -ControlLeft:0");
  return 0;
}

int testReleaseChord() {
  TestRouter router;
  router.handle(kCtrlDown, true, HostPlatform::Windows);
  router.handle(kAltDown, true, HostPlatform::Windows);
  router.handle(kShiftDown, true, HostPlatform::Windows);
  const auto outcome = router.handle(kEscDown, true, HostPlatform::Windows);
  CHECK(outcome.consume && outcome.release);
  CHECK(outcome.forwards.size() == 3);
  for (const auto& forward : outcome.forwards) CHECK(!forward.down);
  // 손을 떼는 동안의 키가 내 PC나 원격에 새지 않아야 한다.
  CHECK(describe(router.handle(kEscUp, false, HostPlatform::Windows)) == "consume");
  CHECK(describe(router.handle(kCtrlUp, false, HostPlatform::Windows)) == "consume");
  CHECK(describe(router.handle(kAltUp, false, HostPlatform::Windows)) == "consume");
  // Shift 없이 누르면 평범한 단축키다.
  TestRouter other;
  other.handle(kCtrlDown, true, HostPlatform::Windows);
  other.handle(kAltDown, true, HostPlatform::Windows);
  CHECK(!other.handle(kEscDown, true, HostPlatform::Windows).release);
  return 0;
}

// 연결이 끊긴 화면에서도 전체 화면을 빠져나올 수 있어야 한다.
int testFullScreenChord() {
  for (const bool armed : {true, false}) {
    TestRouter router;
    uint8_t local = 0; // 원격으로 보낸 키는 내 PC에서 눌린 것으로 보이지 않는다
    const auto press = [&](const WindowsKeyEvent& event) { return router.handle(event, armed, HostPlatform::Windows, local); };
    press(kCtrlDown);
    press(kAltDown);
    if (!armed) local = kControl | kAlt;
    CHECK(!press(kEnterDown).fullScreen);
    press(kEnterUp);
    press(kShiftDown);
    if (!armed) local |= kShift;
    const auto outcome = press(kEnterDown);
    CHECK(outcome.consume && outcome.fullScreen && outcome.forwards.size() == (armed ? 3u : 0u));
    for (const auto& forward : outcome.forwards) CHECK(!forward.down);
    CHECK(describe(press(kEnterDown)) == "consume"); // 길게 눌러도 한 번만 바뀐다
    CHECK(describe(press(kEnterUp)) == "consume");
    CHECK(press(kEnterDown).fullScreen); // 수정자를 누른 채 다시 누르면 되돌아간다
  }
  // 다른 창에서 누른 키의 뗌을 놓쳐도, 지금 눌려 있는 키로만 판단한다.
  TestRouter missedWin;
  missedWin.handle(kWinDown, false, HostPlatform::Windows);
  for (const auto& event : {kCtrlDown, kAltDown, kShiftDown}) missedWin.handle(event, true, HostPlatform::Windows, uint8_t{0});
  CHECK(missedWin.handle(kEnterDown, true, HostPlatform::Windows, uint8_t{0}).fullScreen);
  TestRouter missedCtrlShift;
  missedCtrlShift.handle(kCtrlDown, false, HostPlatform::Windows);
  missedCtrlShift.handle(kShiftDown, false, HostPlatform::Windows);
  missedCtrlShift.handle(kAltDown, true, HostPlatform::Windows, uint8_t{0});
  CHECK(describe(missedCtrlShift.handle(kEnterDown, true, HostPlatform::Windows, uint8_t{0})) == "consume +Enter:4");
  // 창이 맨 앞이 아니거나 전체 화면이 없는 macOS에서는 평범한 키다.
  TestRouter mac;
  for (const auto& event : {kCtrlDown, kAltDown, kShiftDown}) mac.handle(event, true, HostPlatform::Windows);
  CHECK(describe(mac.handle(kEnterDown, true, HostPlatform::Windows)) == "consume +Enter:7");
  TestRouter behind;
  for (const auto& event : {kCtrlDown, kAltDown, kShiftDown}) behind.handle(event, false, HostPlatform::Windows);
  CHECK(describe(behind.handle(kEnterDown, false, HostPlatform::Windows)) == "pass");
  return 0;
}

int testHangulKey() {
  constexpr WindowsKeyEvent hangulDown{0x15, 0x38, true, true}, hangulUp{0x15, 0x38, true, false};
  TestRouter windows;
  CHECK(describe(windows.handle(hangulDown, true, HostPlatform::Windows)) == "consume +Lang1:0 -Lang1:0");
  CHECK(describe(windows.handle(hangulUp, true, HostPlatform::Windows)) == "consume");
  TestRouter mac;
  CHECK(describe(mac.handle(hangulDown, true, HostPlatform::Mac)) ==
        "consume +ControlLeft:2 +AltLeft:6 +Space:6 -Space:6 -AltLeft:2 -ControlLeft:0");
  // 길게 눌러도 언어가 한 번만 바뀌어야 한다.
  CHECK(describe(mac.handle(hangulDown, true, HostPlatform::Mac)) == "consume");
  // 다른 수정자를 누르고 있으면 조합이 달라지고 그 키까지 떼게 되므로 보내지 않는다.
  TestRouter withModifier;
  withModifier.handle(kCtrlDown, true, HostPlatform::Mac);
  CHECK(describe(withModifier.handle(hangulDown, true, HostPlatform::Mac)) == "consume");
  // 뗌을 보내지 않는 전용 한/영 키는 누를 때마다 동작해야 한다. 내 PC에서 누른 직후에도 마찬가지다.
  constexpr WindowsKeyEvent dedicatedDown{0x15, 0xF2, false, true};
  TestRouter dedicated;
  CHECK(!dedicated.handle(dedicatedDown, false, HostPlatform::Windows).consume);
  CHECK(dedicated.handle(dedicatedDown, true, HostPlatform::Windows).forwards.size() == 2);
  CHECK(dedicated.handle(dedicatedDown, true, HostPlatform::Windows).forwards.size() == 2);
  return 0;
}

int testPasteChord() {
  TestRouter router;
  router.handle(kCtrlDown, true, HostPlatform::Windows);
  CHECK(router.handle(kVDown, true, HostPlatform::Windows).paste);
  TestRouter mac;
  mac.handle(kWinDown, true, HostPlatform::Mac);
  CHECK(mac.handle(kVDown, true, HostPlatform::Mac).paste);
  TestRouter plain;
  CHECK(!plain.handle(kVDown, true, HostPlatform::Windows).paste);
  return 0;
}

int testKeysWithSpecialCodes() {
  const auto code = [](WindowsKeyEvent event) {
    TestRouter router;
    const auto outcome = router.handle(event, true, HostPlatform::Windows);
    if (!outcome.consume) return std::string("pass");
    return outcome.forwards.empty() ? std::string("dropped") : std::string(keyCodeName(outcome.forwards[0].code));
  };
  CHECK(code({0xA1, 0x36, true, true}) == "ShiftRight");
  CHECK(code({0xA3, 0x1D, true, true}) == "ControlRight");
  CHECK(code({0x24, 0x47, true, true}) == "Home");
  CHECK(code({0x24, 0x47, false, true}) == "Numpad7");
  CHECK(code({0x0D, 0x1C, true, true}) == "NumpadEnter");
  CHECK(code({0x13, 0x45, false, true}) == "Pause");
  CHECK(code({0x90, 0x45, true, true}) == "NumLock");
  CHECK(code({0x2C, 0x37, true, true}) == "PrintScreen");
  CHECK(code({0xAF, 0x00, true, true}) == "AudioVolumeUp");
  CHECK(code({0x19, 0x1D, true, true}) == "Lang2");
  CHECK(code({0x7A, 0x57, false, true}) == "F11");
  CHECK(code({0xE7, 0x31, false, true}) == "dropped");  // 유니코드 글자 1이지 KeyN이 아니다
  CHECK(code({0xB4, 0x00, true, true}) == "dropped");   // 메일 실행 키는 호스트가 모른다
  CHECK(code({0xA2, 0x21D, false, true}) == "dropped"); // AltGr에 딸려 오는 가짜 Ctrl
  return 0;
}

int testForgetAndReset() {
  TestRouter router;
  router.handle(kWinDown, true, HostPlatform::Windows);
  CHECK(router.releaseHeld().size() == 1); // 원격에 눌린 키의 뗌을 돌려준다
  CHECK(router.releaseHeld().empty());
  CHECK(describe(router.handle(kTabDown, true, HostPlatform::Windows)) == "consume +Tab:0");
  CHECK(describe(router.handle(kWinUp, true, HostPlatform::Windows)) == "consume");
  // 잠금 화면에서 뗀 키는 뗌을 볼 수 없으므로 돌아올 때 모두 잊는다.
  router.handle(kWinDown, true, HostPlatform::Windows);
  CHECK(router.reset().size() == 2); // Tab과 Win
  CHECK(describe(router.handle(kWinDown, true, HostPlatform::Windows)) == "consume +MetaLeft:8");
  return 0;
}

// UAC나 Ctrl+Alt+Del 화면에서 뗀 키는 뗌이 오지 않는다.
int testMissedKeyUp() {
  WindowsKeyEvent ctrl = kCtrlDown;
  TestRouter remote;
  remote.handle(ctrl, true, HostPlatform::Windows);
  ctrl.timeMs = 5000;
  CHECK(describe(remote.handle(ctrl, true, HostPlatform::Windows)) == "consume -ControlLeft:0 +ControlLeft:2");

  TestRouter local;
  ctrl.timeMs = 0;
  local.handle(ctrl, true, HostPlatform::Windows);
  local.releaseHeld();
  ctrl.timeMs = 5000;
  CHECK(describe(local.handle(ctrl, false, HostPlatform::Windows)) == "pass");
  return 0;
}

int testReleaseChordRightAfterStateChange() {
  TestRouter router;
  router.handle(kCtrlDown, true, HostPlatform::Windows);
  router.releaseHeld();
  router.handle(kAltDown, true, HostPlatform::Windows);
  router.handle(kShiftDown, true, HostPlatform::Windows);
  CHECK(router.handle(kEscDown, true, HostPlatform::Windows).release);
  return 0;
}

// Swift가 쓰는 C 연결부가 규칙을 그대로 전하는지 확인한다.
int testCoreInterface() {
  ViewerRouter* router = viewerRouterCreate();
  ViewerOutcome outcome;
  const ViewerKeyInput command{55, viewerFindKeyCode("MetaLeft"), true, true, 0};
  viewerRouterHandle(router, &command, true, true, &outcome);
  CHECK(outcome.consume && !outcome.release && outcome.count == 1);
  CHECK(std::string(viewerKeyCodeName(outcome.forwards[0].code)) == "MetaLeft" && outcome.forwards[0].modifiers == 8);
  CHECK(viewerRouterOwns(router, 55) && !viewerRouterOwns(router, 56));
  const ViewerKeyInput v{9, viewerFindKeyCode("KeyV"), true, true, 0};
  viewerRouterHandle(router, &v, true, true, &outcome);
  CHECK(outcome.paste);
  viewerRouterReleaseHeld(router, &outcome);
  CHECK(outcome.count == 2 && !outcome.forwards[0].down);
  const ViewerKeyInput capsLock{90, viewerFindKeyCode("Lang1"), true, true, 0};
  viewerRouterReset(router, &outcome);
  viewerRouterHandle(router, &capsLock, true, false, &outcome);
  CHECK(outcome.count == 2 && std::string(viewerKeyCodeName(outcome.forwards[0].code)) == "Lang1");
  viewerRouterDestroy(router);

  char url[VIEWER_MAX_ADDRESS], origin[VIEWER_MAX_ADDRESS];
  CHECK(viewerParseAddress("10.0.0.2", url, origin) && std::string(origin) == "http://10.0.0.2:7445");
  CHECK(!viewerParseAddress("\xED\x95\x9C.test", url, origin));
  CHECK(!viewerParseAddress(("pc/" + std::string(VIEWER_MAX_ADDRESS, 'a')).c_str(), url, origin));
  CHECK(viewerIsSameOrigin("http://10.0.0.2:7445/x", "http://10.0.0.2:7445"));
  return 0;
}

int testAddress() {
  const auto url = [](const wchar_t* text) { auto a = parseAddress(text); return a ? a->url : std::wstring(L"-"); };
  const auto origin = [](const wchar_t* text) { auto a = parseAddress(text); return a ? a->origin : std::wstring(L"-"); };
  CHECK(url(L" 10.0.0.2 ") == L"http://10.0.0.2:7445/");
  CHECK(url(L"my-mac:7444") == L"http://my-mac:7444/");
  CHECK(url(L"http://10.0.0.2") == L"http://10.0.0.2:7445/");
  CHECK(url(L"pc.tail1234.ts.net") == L"https://pc.tail1234.ts.net:7443/");
  CHECK(url(L"HTTPS://PC.ts.net") == L"https://pc.ts.net:7443/");
  CHECK(url(L"http://pc:80") == L"http://pc/");
  // QR 주소에는 접속 코드가 들어 있으므로 저장하는 origin에는 남기지 않는다.
  CHECK(url(L"http://10.0.0.2:7445/t/A3K9M7") == L"http://10.0.0.2:7445/t/A3K9M7");
  CHECK(origin(L"http://10.0.0.2:7445/t/A3K9M7") == L"http://10.0.0.2:7445");
  for (auto bad : {L"", L"   ", L"file:///c:/x", L"javascript:alert(1)", L"http://", L"a b", L"host:0", L"host:70000",
                   L"host:12x", L"10.0.0.02", L"10.1", L"256.0.0.1", L"user@host", L"http://user:pw@host/"}) {
    CHECK(url(bad) == L"-");
  }
  CHECK(isSameOrigin(L"http://10.0.0.2:7445/display/1", L"http://10.0.0.2:7445"));
  CHECK(isSameOrigin(L"http://10.0.0.2:7445", L"http://10.0.0.2:7445"));
  CHECK(!isSameOrigin(L"http://10.0.0.2:74450/", L"http://10.0.0.2:7445"));
  CHECK(!isSameOrigin(L"http://10.0.0.2:7445.evil.test/", L"http://10.0.0.2:7445"));
  CHECK(!isSameOrigin(L"about:blank", L"http://10.0.0.2:7445"));
  CHECK(!isSameOrigin(L"http://a/", L""));
  return 0;
}

int testDisplayAddress() {
  const std::wstring origin = L"http://10.0.0.2:7445";
  // 접속 코드나 물음표 뒤의 값은 다시 열 주소에 남기지 않는다.
  CHECK(reloadUrl(L"http://10.0.0.2:7445/display/%5C%5C.%5CDISPLAY2?codec=h264#x", origin) ==
        L"http://10.0.0.2:7445/display/%5C%5C.%5CDISPLAY2");
  CHECK(reloadUrl(L"http://10.0.0.2:7445/t/A3K9M7", origin) == L"http://10.0.0.2:7445/");
  CHECK(reloadUrl(L"http://10.0.0.2:7445/display/", origin) == L"http://10.0.0.2:7445/");
  CHECK(reloadUrl(L"http://10.0.0.2:7445/display/a/b", origin) == L"http://10.0.0.2:7445/");
  CHECK(reloadUrl(L"http://other/display/1", origin) == L"http://10.0.0.2:7445/");
  // 호스트가 보낸 번호는 새 창의 실행 인자가 되므로 따옴표나 공백을 받지 않는다.
  CHECK(displayUrl(origin, L"%5C%5C.%5CDISPLAY2") == L"http://10.0.0.2:7445/display/%5C%5C.%5CDISPLAY2");
  for (auto bad : {L"", L"a b", L"a\" --x", L"a/b", L"a\\", L"\xD55C"}) CHECK(displayUrl(origin, bad).empty());
  CHECK(displayUrl(origin, std::wstring(1000, L'a')).empty());
  return 0;
}

int testHostList() {
  const std::wstring pc = L"http://10.0.0.2:7445", mac = L"http://10.0.0.3:7445";
  // 저장된 값은 다른 프로그램이 바꿀 수 있으므로 주소가 아닌 것과 겹치는 것은 버린다.
  auto hosts = parseHosts({pc + L"\tOffice", mac, L"javascript:alert(1)\tx", pc + L"/t/A3K9M7\tx", pc + L"\tAgain", L""});
  CHECK(formatHosts(hosts) == (std::vector<std::wstring>{pc + L"\tOffice", mac + L"\t"}));
  CHECK(hostLabel(hosts[0]) == L"Office" && hostLabel(hosts[1]) == L"10.0.0.3:7445");

  // 마지막에 접속한 호스트가 맨 위에 온다. 이름은 유지한다.
  hosts = withRecentHost(hosts, mac);
  CHECK(hosts.size() == 2 && hosts[0].origin == mac && hosts[1].name == L"Office");
  hosts = withRecentHost(hosts, L"http://10.0.0.4:7445");
  CHECK(hosts.size() == 3 && hosts[0].name.empty());

  // 호스트가 알려 준 이름은 비어 있을 때만 넣고, 직접 바꾼 이름은 덮지 않는다.
  hosts = withHostName(hosts, mac, L"  Mac\tmini\n", NameSource::Host);
  hosts = withHostName(hosts, pc, L"DESKTOP-1", NameSource::Host);
  CHECK(hosts[1].name == L"Mac mini" && hosts[2].name == L"Office");
  hosts = withHostName(hosts, pc, L"Home", NameSource::User);
  CHECK(hosts[2].name == L"Home");
  hosts = withHostName(hosts, pc, std::wstring(500, L'a'), NameSource::User);
  CHECK(hosts[2].name.size() == 64);
  // 두 칸을 쓰는 글자를 반으로 자르지 않는다.
  hosts = withHostName(hosts, pc, std::wstring(63, L'a') + L"\xD83D\xDE00", NameSource::User);
  CHECK(hosts[2].name == std::wstring(63, L'a'));
  CHECK(withHostName(hosts, L"http://unknown:7445", L"x", NameSource::Host).size() == 3);

  hosts = withoutHost(hosts, mac);
  CHECK(hosts.size() == 2 && hosts[1].origin == pc);
  CHECK(parseHosts({}).empty() && withoutHost({}, pc).empty());
  return 0;
}

} // namespace

int main() {
  for (auto test : {testForwardsSystemShortcuts, testLeavesKeysAloneWhenNotArmed, testKeyBelongsToWhoeverSawThePress,
                    testReleaseChord, testFullScreenChord, testHangulKey, testPasteChord, testKeysWithSpecialCodes, testForgetAndReset,
                    testMissedKeyUp, testReleaseChordRightAfterStateChange, testCoreInterface, testAddress,
                    testDisplayAddress, testHostList}) {
    if (test() != 0) return 1;
  }
  std::puts("test_core: ALL PASSED");
  return 0;
}
