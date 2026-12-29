#include "HostStore.h"
#include <windows.h>

namespace viewer {
namespace {

constexpr wchar_t kRegistryKey[] = L"Software\\TunnelDeskViewer";
constexpr wchar_t kHostsValue[] = L"Hosts";
constexpr wchar_t kLegacyAddressValue[] = L"Address"; // 목록이 생기기 전에 마지막 주소 하나를 저장하던 값

std::wstring readValue(const wchar_t* name, DWORD type) {
  DWORD bytes = 0;
  if (RegGetValueW(HKEY_CURRENT_USER, kRegistryKey, name, type, nullptr, nullptr, &bytes) != ERROR_SUCCESS) return {};
  std::wstring value(bytes / sizeof(wchar_t), L'\0');
  if (RegGetValueW(HKEY_CURRENT_USER, kRegistryKey, name, type, nullptr, value.data(), &bytes) != ERROR_SUCCESS) return {};
  value.resize(bytes / sizeof(wchar_t));
  return value;
}

std::vector<std::wstring> splitLines(const std::wstring& value) {
  std::vector<std::wstring> lines;
  for (size_t start = 0; start < value.size();) {
    const auto end = std::min(value.find(L'\0', start), value.size());
    if (end > start) lines.push_back(value.substr(start, end - start));
    start = end + 1;
  }
  return lines;
}

} // namespace

std::vector<SavedHost> loadHosts() {
  const bool hasList = RegGetValueW(HKEY_CURRENT_USER, kRegistryKey, kHostsValue, RRF_RT_REG_MULTI_SZ, nullptr, nullptr,
                                    nullptr) == ERROR_SUCCESS;
  return parseHosts(splitLines(hasList ? readValue(kHostsValue, RRF_RT_REG_MULTI_SZ) : readValue(kLegacyAddressValue, RRF_RT_REG_SZ)));
}

bool updateHosts(const std::function<std::vector<SavedHost>(std::vector<SavedHost>)>& change) {
  std::wstring value;
  for (const auto& line : formatHosts(change(loadHosts()))) value.append(line).push_back(L'\0');
  value.push_back(L'\0');
  return RegSetKeyValueW(HKEY_CURRENT_USER, kRegistryKey, kHostsValue, REG_MULTI_SZ, value.data(),
                         static_cast<DWORD>(value.size() * sizeof(wchar_t))) == ERROR_SUCCESS;
}

} // namespace viewer
