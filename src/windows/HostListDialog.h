#pragma once
#include "Address.h"
#include <functional>
#include <windows.h>

namespace viewer {

// 접속 목록을 보여 주고 고른 주소를 돌려준다. 목록이 비어 있으면 주소부터 묻는다.
// forgetLogin은 목록에서 지울 호스트의 저장된 로그인을 지운다. 시작하지 못하면 false를 돌려주고 목록에 그대로 둔다.
std::optional<Address> chooseHost(HINSTANCE instance, HWND parent, const std::function<bool(const std::wstring&)>& forgetLogin);

} // namespace viewer
