#pragma once
#include "HostList.h"
#include <functional>

namespace viewer {

// 접속 목록을 이 PC의 레지스트리(HKCU)에 둔다. 창마다 프로세스가 달라 바꿀 때마다 새로 읽는다.
std::vector<SavedHost> loadHosts();
bool updateHosts(const std::function<std::vector<SavedHost>(std::vector<SavedHost>)>& change);

} // namespace viewer
