#include "HostStore.h"
#include <algorithm>
#include <optional>
#include <windows.h>

namespace viewer {
namespace {

constexpr wchar_t kRegistryKey[] = L"Software\\TunnelDeskViewer";
constexpr wchar_t kHostsValue[] = L"Hosts";
constexpr wchar_t kLegacyAddressValue[] = L"Address"; // 목록이 생기기 전에 마지막 주소 하나를 저장하던 값
constexpr DWORD kLockTimeoutMs = 2000;

// 창마다 프로세스가 달라 읽고 고쳐 쓰는 사이에 다른 창이 끼어들지 못하게 한다.
class StoreLock {
public:
  StoreLock() : mutex_(CreateMutexW(nullptr, FALSE, L"Local\\TunnelDeskViewer.Hosts")) {
    const DWORD result = mutex_ ? WaitForSingleObject(mutex_, kLockTimeoutMs) : WAIT_FAILED;
    isHeld_ = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
  }
  ~StoreLock() {
    if (isHeld_) ReleaseMutex(mutex_);
    if (mutex_) CloseHandle(mutex_);
  }
  StoreLock(const StoreLock&) = delete;
  StoreLock& operator=(const StoreLock&) = delete;
  bool isHeld() const { return isHeld_; }

private:
  HANDLE mutex_;
  bool isHeld_ = false;
};

LSTATUS readValue(const wchar_t* name, DWORD type, std::wstring& value) {
  DWORD bytes = 0;
  LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, kRegistryKey, name, type, nullptr, nullptr, &bytes);
  while (status == ERROR_SUCCESS) {
    value.assign(bytes / sizeof(wchar_t), L'\0');
    status = RegGetValueW(HKEY_CURRENT_USER, kRegistryKey, name, type, nullptr, value.data(), &bytes);
    if (status == ERROR_SUCCESS) {
      value.resize(bytes / sizeof(wchar_t));
      break;
    }
    if (status == ERROR_MORE_DATA) status = ERROR_SUCCESS; // 그 사이 길어졌으면 새 크기로 다시 읽는다
  }
  return status;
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

// 읽지 못한 것과 비어 있는 것을 구분한다. 섞으면 읽기에 실패했을 때 목록을 빈 것으로 덮어쓴다.
std::optional<std::vector<SavedHost>> readHosts() {
  std::wstring value;
  LSTATUS status = readValue(kHostsValue, RRF_RT_REG_MULTI_SZ, value);
  if (status == ERROR_FILE_NOT_FOUND) status = readValue(kLegacyAddressValue, RRF_RT_REG_SZ, value);
  if (status == ERROR_FILE_NOT_FOUND) return std::vector<SavedHost>{};
  if (status != ERROR_SUCCESS) return std::nullopt;
  return parseHosts(splitLines(value));
}

} // namespace

std::vector<SavedHost> loadHosts() { return readHosts().value_or(std::vector<SavedHost>{}); }

bool updateHosts(const std::function<std::vector<SavedHost>(std::vector<SavedHost>)>& change) {
  const StoreLock lock;
  const auto current = lock.isHeld() ? readHosts() : std::nullopt;
  if (!current) return false;
  const auto lines = formatHosts(change(*current));
  if (lines == formatHosts(*current)) return true;

  std::wstring value;
  for (const auto& line : lines) value.append(line).push_back(L'\0');
  value.push_back(L'\0');
  if (RegSetKeyValueW(HKEY_CURRENT_USER, kRegistryKey, kHostsValue, REG_MULTI_SZ, value.data(),
                      static_cast<DWORD>(value.size() * sizeof(wchar_t))) != ERROR_SUCCESS) return false;
  RegDeleteKeyValueW(HKEY_CURRENT_USER, kRegistryKey, kLegacyAddressValue); // 목록에서 지운 주소가 남지 않게 한다
  return true;
}

} // namespace viewer
