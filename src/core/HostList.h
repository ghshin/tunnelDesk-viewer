#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace viewer {

// 접속 목록의 한 줄. 접속 코드는 넣지 않는다.
struct SavedHost {
  std::wstring origin; // 예: http://10.0.0.2:7445
  std::wstring name;   // 비어 있으면 처음 접속할 때 호스트가 알려 준 이름을 넣는다
};

enum class NameSource { Host, User };

// 한 줄은 "주소<탭>이름"이다. 잘못된 줄과 겹치는 주소는 버린다.
std::vector<SavedHost> parseHosts(const std::vector<std::wstring>& lines);
std::vector<std::wstring> formatHosts(const std::vector<SavedHost>& hosts);

std::vector<SavedHost> withRecentHost(const std::vector<SavedHost>& hosts, const std::wstring& origin);
std::vector<SavedHost> withHostName(std::vector<SavedHost> hosts, std::wstring_view origin, std::wstring_view name, NameSource source);
std::vector<SavedHost> withoutHost(std::vector<SavedHost> hosts, std::wstring_view origin);

std::wstring hostLabel(const SavedHost& host);

} // namespace viewer
