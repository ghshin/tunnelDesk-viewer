// 접속 목록 창을 실제로 띄워 이름을 고친다. 창이 잠깐 보인다.
#include "HostListDialog.h"
#include "HostStore.h"
#include "TestRegistry.h"
#include "resource.h"
#include <commctrl.h>
#include <cstdio>

using namespace viewer;

namespace {

const std::wstring kHost = L"http://10.0.0.2:7445";
HWND dialog = nullptr;
bool keptEditing = false;
std::wstring renamed, afterEscape;

HWND editLabel(HWND list) {
  SetFocus(list);
  HWND edit = ListView_EditLabel(list, 0);
  if (edit) SetWindowTextW(edit, L"");
  return edit;
}

void type(HWND edit, const wchar_t* text) {
  for (; *text; ++text) SendMessageW(edit, WM_CHAR, *text, 0);
}

// 대화 상자의 메시지 루프 안에서 사용자의 입력을 흉내 낸다.
void CALLBACK drive(HWND, UINT, UINT_PTR timer, DWORD) {
  KillTimer(nullptr, timer);
  dialog = GetActiveWindow();
  const HWND list = GetDlgItem(dialog, IDC_HOSTS);
  if (!list) return PostQuitMessage(1);
  if (HWND edit = editLabel(list)) {
    type(edit, L"Office");
    keptEditing = ListView_GetEditControl(list) == edit;
    SendMessageW(dialog, WM_COMMAND, IDOK, reinterpret_cast<LPARAM>(GetDlgItem(dialog, IDOK))); // Enter
    renamed = loadHosts()[0].name;
  }
  if (HWND edit = editLabel(list)) {
    type(edit, L"x");
    SendMessageW(dialog, WM_COMMAND, IDCANCEL, reinterpret_cast<LPARAM>(GetDlgItem(dialog, IDCANCEL))); // Esc
    afterEscape = loadHosts()[0].name;
  }
  SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
}

} // namespace

int main() {
  const TestRegistry registry;
  if (!registry.isReady()) return 1;
  updateHosts([](auto hosts) { return withRecentHost(hosts, kHost); });
  SetTimer(nullptr, 0, 200, drive);
  const auto chosen = chooseHost(GetModuleHandleW(nullptr), nullptr, [](const std::wstring&) { return true; });
  const bool passed = keptEditing && renamed == L"Office" && afterEscape == L"Office" && !chosen;
  std::printf("%s: 편집 유지 %d, 저장한 이름 '%ls', Esc 뒤 '%ls'\n", passed ? "PASS" : "FAIL", keptEditing, renamed.c_str(), afterEscape.c_str());
  return passed ? 0 : 1;
}
