#include "HostStore.h"
#include <cstdio>
#include <windows.h>

using namespace viewer;

#define CHECK(cond)                                                              \
  do {                                                                           \
    if (!(cond)) {                                                               \
      std::fprintf(stderr, "FAIL: %s (%s:%d)\n", #cond, __FILE__, __LINE__);     \
      return 1;                                                                  \
    }                                                                            \
  } while (0)

namespace {

constexpr wchar_t kTestKey[] = L"Software\\TunnelDeskViewerTest";
constexpr wchar_t kViewerKey[] = L"Software\\TunnelDeskViewer";
const std::wstring kOffice = L"http://10.0.0.2:7445", kHome = L"http://10.0.0.3:7445";

int run() {
  CHECK(loadHosts().empty());

  // 예전 버전이 저장한 주소 하나를 옮겨 오고, 목록을 저장하면 예전 값은 지운다.
  RegSetKeyValueW(HKEY_CURRENT_USER, kViewerKey, L"Address", REG_SZ, kOffice.c_str(),
                  static_cast<DWORD>((kOffice.size() + 1) * sizeof(wchar_t)));
  CHECK(loadHosts().size() == 1 && loadHosts()[0].origin == kOffice);
  CHECK(updateHosts([](auto hosts) { return withRecentHost(hosts, kHome); }));
  CHECK(updateHosts([](auto hosts) { return withHostName(hosts, kOffice, L"사무실", NameSource::User); }));
  const auto hosts = loadHosts();
  CHECK(hosts.size() == 2 && hosts[0].origin == kHome && hosts[1].name == L"사무실");
  CHECK(RegGetValueW(HKEY_CURRENT_USER, kViewerKey, L"Address", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_FILE_NOT_FOUND);

  // 모두 지운 목록은 빈 채로 남는다.
  CHECK(updateHosts([](auto) { return std::vector<SavedHost>{}; }));
  CHECK(loadHosts().empty());

  // 읽지 못하면 빈 목록으로 덮어쓰지 않는다.
  const DWORD broken = 7;
  RegSetKeyValueW(HKEY_CURRENT_USER, kViewerKey, L"Hosts", REG_DWORD, &broken, sizeof(broken));
  CHECK(!updateHosts([](auto known) { return withRecentHost(known, kHome); }));
  DWORD kept = 0, size = sizeof(kept);
  CHECK(RegGetValueW(HKEY_CURRENT_USER, kViewerKey, L"Hosts", RRF_RT_REG_DWORD, nullptr, &kept, &size) == ERROR_SUCCESS && kept == broken);
  return 0;
}

} // namespace

int main() {
  // 실제 접속 목록을 건드리지 않게 이 프로세스의 HKCU를 임시 키로 바꾼다. 바꾸지 못하면 시험하지 않는다.
  HKEY test = nullptr;
  RegDeleteTreeW(HKEY_CURRENT_USER, kTestKey);
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kTestKey, 0, nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &test, nullptr) != ERROR_SUCCESS) return 1;
  // 임시 키 아래에는 임시 키만 만들 수 있다.
  HKEY viewer = nullptr;
  int result = 1;
  if (RegCreateKeyExW(test, kViewerKey, 0, nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &viewer, nullptr) == ERROR_SUCCESS &&
      RegOverridePredefKey(HKEY_CURRENT_USER, test) == ERROR_SUCCESS) {
    result = run();
    RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
  }
  if (viewer) RegCloseKey(viewer);
  RegCloseKey(test);
  RegDeleteTreeW(HKEY_CURRENT_USER, kTestKey);
  if (result == 0) std::puts("test_host_store: ALL PASSED");
  return result;
}
