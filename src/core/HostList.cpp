#include "HostList.h"
#include "Address.h"
#include <algorithm>

namespace viewer {
namespace {

constexpr size_t kMaxNameLength = 64;

std::wstring cleanName(std::wstring_view name) {
  std::wstring result(name);
  for (auto& c : result) if (c < L' ') c = L' ';
  const auto first = result.find_first_not_of(L' ');
  if (first == result.npos) return {};
  result = result.substr(first, result.find_last_not_of(L' ') - first + 1);
  if (result.size() <= kMaxNameLength) return result;
  const wchar_t last = result[kMaxNameLength - 1];
  const bool splitsPair = last >= 0xD800 && last <= 0xDBFF; // UTF-16에서 두 칸을 쓰는 글자의 앞쪽
  return result.substr(0, kMaxNameLength - (splitsPair ? 1 : 0));
}

} // namespace

std::vector<SavedHost> parseHosts(const std::vector<std::wstring>& lines) {
  std::vector<SavedHost> hosts;
  for (const auto& line : lines) {
    const auto tab = std::min(line.find(L'\t'), line.size());
    SavedHost host{line.substr(0, tab), cleanName(std::wstring_view(line).substr(std::min(tab + 1, line.size())))};
    const auto address = parseAddress(host.origin);
    if (!address || address->origin != host.origin) continue;
    const bool isKnown = std::any_of(hosts.begin(), hosts.end(), [&](const auto& known) { return known.origin == host.origin; });
    if (!isKnown) hosts.push_back(std::move(host));
  }
  return hosts;
}

std::vector<std::wstring> formatHosts(const std::vector<SavedHost>& hosts) {
  std::vector<std::wstring> lines;
  for (const auto& host : hosts) lines.push_back(host.origin + L"\t" + host.name);
  return lines;
}

std::vector<SavedHost> withRecentHost(const std::vector<SavedHost>& hosts, const std::wstring& origin) {
  std::vector<SavedHost> result{{origin, {}}};
  for (const auto& host : hosts) {
    if (host.origin == origin) result.front().name = host.name;
    else result.push_back(host);
  }
  return result;
}

std::vector<SavedHost> withHostName(std::vector<SavedHost> hosts, std::wstring_view origin, std::wstring_view name, NameSource source) {
  for (auto& host : hosts) {
    if (host.origin == origin && (source == NameSource::User || host.name.empty())) host.name = cleanName(name);
  }
  return hosts;
}

std::vector<SavedHost> withoutHost(std::vector<SavedHost> hosts, std::wstring_view origin) {
  std::erase_if(hosts, [&](const auto& host) { return host.origin == origin; });
  return hosts;
}

std::wstring hostLabel(const SavedHost& host) {
  return host.name.empty() ? host.origin.substr(host.origin.find(L"://") + 3) : host.name;
}

} // namespace viewer
