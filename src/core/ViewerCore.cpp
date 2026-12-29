#include "include/ViewerCore.h"
#include "Address.h"
#include "HostList.h"
#include "KeyRouter.h"
#include <algorithm>
#include <cstring>

struct ViewerRouter {
  viewer::KeyRouter rules;
};

namespace {

void copyForwards(const std::vector<viewer::Forward>& forwards, ViewerOutcome& outcome) {
  // 동시에 누를 수 있는 키보다 넉넉한 크기라 넘치지 않는다.
  outcome.count = static_cast<int32_t>(std::min<size_t>(forwards.size(), VIEWER_MAX_FORWARDS));
  for (int32_t i = 0; i < outcome.count; ++i) {
    const auto& forward = forwards[static_cast<size_t>(i)];
    outcome.forwards[i] = {forward.code, forward.down, forward.repeat, forward.modifiers};
  }
}

// 주소로 쓸 수 있는 글자는 ASCII뿐이다. 그 밖의 글자는 규칙이 거절하는 공백으로 바꾼다.
std::wstring widen(const char* text) {
  std::wstring result;
  for (const char* c = text; *c; ++c) result += static_cast<unsigned char>(*c) < 0x80 ? static_cast<wchar_t>(*c) : L' ';
  return result;
}

bool narrow(const std::wstring& text, char* output) {
  if (text.size() >= VIEWER_MAX_ADDRESS) return false;
  for (size_t i = 0; i < text.size(); ++i) output[i] = static_cast<char>(text[i]);
  output[text.size()] = '\0';
  return true;
}

wchar_t* copyText(const std::wstring& text) {
  auto* copy = new wchar_t[text.size() + 1];
  std::copy_n(text.c_str(), text.size() + 1, copy);
  return copy;
}

std::vector<viewer::SavedHost> readHosts(std::wstring_view text) {
  std::vector<std::wstring> lines;
  while (!text.empty()) {
    const auto end = std::min(text.find(L'\n'), text.size());
    lines.emplace_back(text.substr(0, end));
    text.remove_prefix(std::min(end + 1, text.size()));
  }
  return viewer::parseHosts(lines);
}

wchar_t* writeHosts(const std::vector<viewer::SavedHost>& hosts) {
  std::wstring text;
  for (const auto& line : viewer::formatHosts(hosts)) text += line + L'\n';
  return copyText(text);
}

} // namespace

ViewerRouter* viewerRouterCreate(void) { return new ViewerRouter; }
void viewerRouterDestroy(ViewerRouter* router) { delete router; }

void viewerRouterHandle(ViewerRouter* router, const ViewerKeyInput* input, bool armed, bool hostIsMac, ViewerOutcome* outcome) {
  const auto result = router->rules.handle({input->physicalKey, input->code, input->down, input->sendsKeyUp, input->timeMs},
                                           armed, hostIsMac ? viewer::HostPlatform::Mac : viewer::HostPlatform::Windows);
  *outcome = {};
  outcome->consume = result.consume;
  outcome->release = result.release;
  outcome->paste = result.paste;
  copyForwards(result.forwards, *outcome);
}

void viewerRouterReleaseHeld(ViewerRouter* router, ViewerOutcome* outcome) {
  *outcome = {};
  copyForwards(router->rules.releaseHeld(), *outcome);
}

void viewerRouterReset(ViewerRouter* router, ViewerOutcome* outcome) {
  *outcome = {};
  copyForwards(router->rules.reset(), *outcome);
}

bool viewerRouterOwns(const ViewerRouter* router, uint32_t physicalKey) { return router->rules.owns(physicalKey); }

uint16_t viewerFindKeyCode(const char* name) { return viewer::findKeyCode(name); }
const char* viewerKeyCodeName(uint16_t code) { return viewer::keyCodeName(code); }

bool viewerParseAddress(const char* text, char* url, char* origin) {
  // 앞뒤 공백은 규칙이 지우므로, ASCII가 아닌 글자는 지워지지 않게 먼저 거절한다.
  if (std::any_of(text, text + std::strlen(text), [](char c) { return static_cast<unsigned char>(c) >= 0x80; })) return false;
  const auto address = viewer::parseAddress(widen(text));
  return address && narrow(address->url, url) && narrow(address->origin, origin);
}

bool viewerIsSameOrigin(const char* url, const char* origin) { return viewer::isSameOrigin(widen(url), widen(origin)); }
bool viewerDisplayUrl(const char* origin, const char* encodedId, char* url) {
  const auto display = viewer::displayUrl(widen(origin), widen(encodedId));
  return !display.empty() && narrow(display, url);
}
bool viewerReloadUrl(const char* current, const char* origin, char* url) { return narrow(viewer::reloadUrl(widen(current), widen(origin)), url); }

wchar_t* viewerHostsClean(const wchar_t* hosts) { return writeHosts(readHosts(hosts)); }
wchar_t* viewerHostsWithRecent(const wchar_t* hosts, const wchar_t* origin) { return writeHosts(viewer::withRecentHost(readHosts(hosts), origin)); }
wchar_t* viewerHostsWithName(const wchar_t* hosts, const wchar_t* origin, const wchar_t* name, bool byUser) {
  return writeHosts(viewer::withHostName(readHosts(hosts), origin, name, byUser ? viewer::NameSource::User : viewer::NameSource::Host));
}
wchar_t* viewerHostsWithout(const wchar_t* hosts, const wchar_t* origin) { return writeHosts(viewer::withoutHost(readHosts(hosts), origin)); }
wchar_t* viewerHostLabel(const wchar_t* origin, const wchar_t* name) { return copyText(viewer::hostLabel({origin, name})); }
void viewerFreeText(wchar_t* text) { delete[] text; }
