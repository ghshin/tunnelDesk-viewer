#include "Address.h"
#include <algorithm>

namespace viewer {
namespace {

constexpr int kDirectPort = 7445;
constexpr int kTailscalePort = 7443;
constexpr int kMaxPort = 65535;

std::wstring lower(std::wstring_view text) {
  std::wstring result(text);
  for (auto& c : result) if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
  return result;
}

bool isHostCharacter(wchar_t c) {
  return (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'.' || c == L'-';
}

std::optional<int> parsePort(std::wstring_view text) {
  if (text.empty() || text.size() > 5) return std::nullopt;
  int port = 0;
  for (wchar_t c : text) {
    if (c < L'0' || c > L'9') return std::nullopt;
    port = port * 10 + (c - L'0');
  }
  return port >= 1 && port <= kMaxPort ? std::optional(port) : std::nullopt;
}

} // namespace

std::optional<Address> parseAddress(std::wstring_view text) {
  const auto first = text.find_first_not_of(L" \t\r\n");
  if (first == text.npos) return std::nullopt;
  text = text.substr(first, text.find_last_not_of(L" \t\r\n") - first + 1);

  std::wstring scheme;
  if (const auto separator = text.find(L"://"); separator != text.npos) {
    scheme = lower(text.substr(0, separator));
    if (scheme != L"http" && scheme != L"https") return std::nullopt;
    text.remove_prefix(separator + 3);
  }

  const auto pathStart = std::min(text.find_first_of(L"/?#"), text.size());
  const std::wstring_view authority = text.substr(0, pathStart);
  std::wstring path(text.substr(pathStart));
  if (path.find_first_of(L" \t\r\n") != path.npos) return std::nullopt;
  if (path.empty() || path[0] != L'/') path.insert(0, 1, L'/');

  const auto colon = authority.find(L':');
  const std::wstring host = lower(authority.substr(0, colon));
  if (host.empty() || !std::all_of(host.begin(), host.end(), isHostCharacter)) return std::nullopt;
  if (scheme.empty()) scheme = host.ends_with(L".ts.net") ? L"https" : L"http";

  int port = scheme == L"https" ? kTailscalePort : kDirectPort;
  if (colon != authority.npos) {
    const auto parsed = parsePort(authority.substr(colon + 1));
    if (!parsed) return std::nullopt;
    port = *parsed;
  }
  // 브라우저가 주소에서 기본 포트를 지우므로 비교할 때 어긋나지 않게 같이 지운다.
  const bool isDefaultPort = port == (scheme == L"https" ? 443 : 80);
  const std::wstring origin = scheme + L"://" + host + (isDefaultPort ? L"" : L":" + std::to_wstring(port));
  return Address{origin + path, origin};
}

bool isSameOrigin(std::wstring_view url, std::wstring_view origin) {
  if (origin.empty() || !url.starts_with(origin)) return false;
  const auto rest = url.substr(origin.size());
  return rest.empty() || rest[0] == L'/' || rest[0] == L'?' || rest[0] == L'#';
}

} // namespace viewer
