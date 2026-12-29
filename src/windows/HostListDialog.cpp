#include "HostListDialog.h"
#include "HostStore.h"
#include "Strings.h"
#include "resource.h"
#include <algorithm>
#include <commctrl.h>

namespace viewer {
namespace {

constexpr int kMaxNameInput = 64;

struct ListDialog {
  HINSTANCE instance;
  const std::function<bool(const std::wstring&)>& forgetLogin;
  std::vector<SavedHost> hosts;
  std::optional<Address> chosen;
};

INT_PTR CALLBACK addressDialog(HWND dialog, UINT message, WPARAM w, LPARAM l) {
  auto* address = reinterpret_cast<Address*>(GetWindowLongPtrW(dialog, DWLP_USER));
  if (message == WM_INITDIALOG) {
    SetWindowLongPtrW(dialog, DWLP_USER, l);
    SetWindowTextW(dialog, text(Text::AddressTitle));
    SetDlgItemTextW(dialog, IDC_ADDRESS_LABEL, text(Text::AddressLabel));
    SetDlgItemTextW(dialog, IDC_ADDRESS_HINT, text(Text::AddressHint));
    SetDlgItemTextW(dialog, IDOK, text(Text::Ok));
    SetDlgItemTextW(dialog, IDCANCEL, text(Text::Cancel));
    return TRUE;
  }
  if (message != WM_COMMAND) return FALSE;
  if (LOWORD(w) == IDCANCEL) {
    EndDialog(dialog, IDCANCEL);
    return TRUE;
  }
  if (LOWORD(w) == IDOK) {
    wchar_t input[1024]{};
    GetDlgItemTextW(dialog, IDC_ADDRESS, input, ARRAYSIZE(input));
    if (auto parsed = parseAddress(input)) {
      *address = *parsed;
      EndDialog(dialog, IDOK);
    } else {
      MessageBoxW(dialog, text(Text::AddressInvalid), kTitle, MB_ICONWARNING);
      SetFocus(GetDlgItem(dialog, IDC_ADDRESS));
    }
    return TRUE;
  }
  return FALSE;
}

std::optional<Address> askAddress(HINSTANCE instance, HWND parent) {
  Address address;
  const auto result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_CONNECT), parent, addressDialog, reinterpret_cast<LPARAM>(&address));
  return result == IDOK ? std::optional(address) : std::nullopt;
}

HWND listOf(HWND dialog) { return GetDlgItem(dialog, IDC_HOSTS); }

int selectedRow(HWND dialog) { return ListView_GetNextItem(listOf(dialog), -1, LVNI_SELECTED); }

void updateButtons(HWND dialog) {
  for (int id : {IDOK, IDC_RENAME, IDC_REMOVE}) EnableWindow(GetDlgItem(dialog, id), selectedRow(dialog) >= 0);
}

void fillList(HWND dialog, ListDialog& state, int selected) {
  state.hosts = loadHosts();
  const HWND list = listOf(dialog);
  ListView_DeleteAllItems(list);
  for (int row = 0; row < static_cast<int>(state.hosts.size()); ++row) {
    std::wstring label = hostLabel(state.hosts[row]);
    LVITEMW item{};
    item.mask = LVIF_TEXT;
    item.iItem = row;
    item.pszText = label.data();
    ListView_InsertItem(list, &item);
    ListView_SetItemText(list, row, 1, state.hosts[row].origin.data());
  }
  const int row = std::min(selected, static_cast<int>(state.hosts.size()) - 1);
  if (row >= 0) ListView_SetItemState(list, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
  updateButtons(dialog);
}

void saveChange(HWND dialog, const std::function<std::vector<SavedHost>(std::vector<SavedHost>)>& change) {
  if (!updateHosts(change)) MessageBoxW(dialog, text(Text::HostsSaveFailed), kTitle, MB_ICONWARNING);
}

void initialize(HWND dialog, ListDialog& state) {
  SetWindowTextW(dialog, text(Text::HostsTitle));
  SetDlgItemTextW(dialog, IDOK, text(Text::Ok));
  SetDlgItemTextW(dialog, IDC_ADD, text(Text::HostsAdd));
  SetDlgItemTextW(dialog, IDC_RENAME, text(Text::HostsRename));
  SetDlgItemTextW(dialog, IDC_REMOVE, text(Text::HostsRemove));
  SetDlgItemTextW(dialog, IDCANCEL, text(Text::HostsClose));

  const HWND list = listOf(dialog);
  ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT);
  RECT area{};
  GetClientRect(list, &area);
  const int nameWidth = (area.right - GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(dialog))) / 2;
  int column = 0;
  for (Text title : {Text::HostsName, Text::AddressLabel}) {
    LVCOLUMNW header{};
    header.mask = LVCF_TEXT | LVCF_WIDTH;
    header.cx = nameWidth;
    header.pszText = const_cast<wchar_t*>(text(title));
    ListView_InsertColumn(list, column++, &header);
  }
  fillList(dialog, state, 0);
  SetFocus(list);
}

void choose(HWND dialog, ListDialog& state) {
  const int row = selectedRow(dialog);
  if (row < 0) return;
  state.chosen = parseAddress(state.hosts[row].origin);
  EndDialog(dialog, IDOK);
}

void add(HWND dialog, ListDialog& state) {
  state.chosen = askAddress(state.instance, dialog);
  if (state.chosen) EndDialog(dialog, IDOK); // 목록에는 접속할 때 넣는다
}

void remove(HWND dialog, ListDialog& state) {
  const int row = selectedRow(dialog);
  if (row < 0) return;
  const std::wstring question = hostLabel(state.hosts[row]) + L"\n\n" + text(Text::HostsRemoveConfirm);
  if (MessageBoxW(dialog, question.c_str(), kTitle, MB_ICONQUESTION | MB_OKCANCEL | MB_DEFBUTTON2) != IDOK) return;
  const std::wstring origin = state.hosts[row].origin;
  if (!state.forgetLogin(origin)) {
    MessageBoxW(dialog, text(Text::SignOutFailed), kTitle, MB_ICONWARNING);
    return;
  }
  saveChange(dialog, [&](auto hosts) { return withoutHost(std::move(hosts), origin); });
  fillList(dialog, state, row);
  SetFocus(listOf(dialog)); // 목록이 비면 꺼진 버튼에 포커스가 남는다
}

void rename(HWND dialog, ListDialog& state, const NMLVDISPINFOW& edited) {
  const int row = edited.item.iItem;
  if (!edited.item.pszText || row < 0 || row >= static_cast<int>(state.hosts.size())) return;
  const std::wstring origin = state.hosts[row].origin, name = edited.item.pszText;
  if (name == hostLabel(state.hosts[row])) return; // 고치지 않은 주소가 이름으로 굳지 않게 한다
  saveChange(dialog, [&](auto hosts) { return withHostName(std::move(hosts), origin, name, NameSource::User); });
  // 앞뒤 공백을 지우거나 이름을 비우면 입력한 것과 다르게 보이므로 저장한 것으로 다시 적는다.
  state.hosts = withHostName(std::move(state.hosts), origin, name, NameSource::User);
  std::wstring label = hostLabel(state.hosts[row]);
  ListView_SetItemText(listOf(dialog), row, 0, label.data());
}

void startRename(HWND dialog) {
  SetFocus(listOf(dialog));
  if (const int row = selectedRow(dialog); row >= 0) ListView_EditLabel(listOf(dialog), row);
}

void handleNotice(HWND dialog, ListDialog& state, const NMHDR& notice) {
  if (notice.idFrom != IDC_HOSTS) return;
  switch (notice.code) {
  case LVN_ITEMCHANGED: updateButtons(dialog); break;
  case NM_DBLCLK: choose(dialog, state); break;
  case LVN_BEGINLABELEDITW: SendMessageW(ListView_GetEditControl(notice.hwndFrom), EM_SETLIMITTEXT, kMaxNameInput, 0); break;
  case LVN_ENDLABELEDITW: rename(dialog, state, reinterpret_cast<const NMLVDISPINFOW&>(notice)); break;
  case LVN_KEYDOWN: {
    const WORD key = reinterpret_cast<const NMLVKEYDOWN&>(notice).wVKey;
    if (key == VK_F2) startRename(dialog);
    if (key == VK_DELETE) remove(dialog, state);
    break;
  }
  }
}

INT_PTR CALLBACK listDialog(HWND dialog, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_INITDIALOG) {
    SetWindowLongPtrW(dialog, DWLP_USER, l);
    initialize(dialog, *reinterpret_cast<ListDialog*>(l));
    return FALSE; // 목록에 포커스를 직접 두었다
  }
  auto* state = reinterpret_cast<ListDialog*>(GetWindowLongPtrW(dialog, DWLP_USER));
  if (!state) return FALSE;
  if (message == WM_NOTIFY) {
    handleNotice(dialog, *state, *reinterpret_cast<const NMHDR*>(l));
    return FALSE; // 이름은 rename이 직접 적으므로 목록이 바꾸지 않게 한다
  }
  // 이름 입력칸은 번호가 IDOK와 같고 글자가 바뀔 때마다 알림을 보낸다. 버튼과 Enter, Esc만 받는다.
  if (message != WM_COMMAND || HIWORD(w) != BN_CLICKED) return FALSE;
  const int command = LOWORD(w);
  // 이름을 고치는 중의 Enter와 Esc는 창이 아니라 이름 입력을 끝낸다.
  HWND edit = ListView_GetEditControl(listOf(dialog));
  if (edit && (command == IDOK || command == IDCANCEL)) {
    if (command == IDCANCEL) SendMessageW(edit, WM_KEYDOWN, VK_ESCAPE, 0); // ListView_CancelEditLabel은 고친 이름을 저장한다
    else SetFocus(listOf(dialog)); // 입력칸이 포커스를 잃으면 고친 이름이 저장된다
    return TRUE;
  }
  switch (command) {
  case IDOK: choose(dialog, *state); return TRUE;
  case IDC_ADD: add(dialog, *state); return TRUE;
  case IDC_RENAME: startRename(dialog); return TRUE;
  case IDC_REMOVE: remove(dialog, *state); return TRUE;
  case IDCANCEL: EndDialog(dialog, IDCANCEL); return TRUE;
  }
  return FALSE;
}

} // namespace

std::optional<Address> chooseHost(HINSTANCE instance, HWND parent, const std::function<bool(const std::wstring&)>& forgetLogin) {
  if (loadHosts().empty()) return askAddress(instance, parent);
  const INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES};
  InitCommonControlsEx(&controls);
  ListDialog state{instance, forgetLogin, {}, std::nullopt};
  DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_HOSTS), parent, listDialog, reinterpret_cast<LPARAM>(&state));
  return state.chosen;
}

} // namespace viewer
