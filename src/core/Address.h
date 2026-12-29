#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace viewer {

struct Address {
  std::wstring url;    // 처음 열 주소. QR 주소의 접속 코드가 들어 있을 수 있어 저장하지 않는다
  std::wstring origin; // 저장하고 비교하는 주소. 예: http://10.0.0.2:7445
};

// 포트를 생략하면 TunnelDesk의 7445, Tailscale 주소는 HTTPS 7443으로 본다.
std::optional<Address> parseAddress(std::wstring_view text);
bool isSameOrigin(std::wstring_view url, std::wstring_view origin);
// 원격 화면 하나를 여는 주소. encodedId는 접속 화면이 보낸 값이라 형식이 다르면 빈 글자를 돌려준다.
std::wstring displayUrl(std::wstring_view origin, std::wstring_view encodedId);
// 다시 열 주소. 보던 원격 화면만 남기고 접속 코드 같은 나머지는 버린다.
std::wstring reloadUrl(std::wstring_view current, std::wstring_view origin);

} // namespace viewer
