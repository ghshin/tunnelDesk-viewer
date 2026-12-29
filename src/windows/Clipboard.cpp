#include "Clipboard.h"

namespace viewer {
namespace {

// 다른 앱이 잠깐 쓰고 있을 수 있어 몇 번 다시 연다.
class OpenedClipboard {
public:
  explicit OpenedClipboard(HWND owner) {
    constexpr int kAttempts = 5;
    constexpr DWORD kRetryDelayMs = 10;
    for (int i = 0; i < kAttempts && !opened_; ++i) {
      if (i) Sleep(kRetryDelayMs);
      opened_ = OpenClipboard(owner) != FALSE;
    }
  }
  ~OpenedClipboard() { if (opened_) CloseClipboard(); }
  explicit operator bool() const { return opened_; }

private:
  bool opened_ = false;
};

} // namespace

std::optional<std::wstring> readClipboardText(HWND owner) {
  OpenedClipboard clipboard(owner);
  if (!clipboard) return std::nullopt;
  HANDLE handle = GetClipboardData(CF_UNICODETEXT);
  const auto* data = handle ? static_cast<const wchar_t*>(GlobalLock(handle)) : nullptr;
  if (!data) return std::nullopt;
  std::wstring text(data, wcsnlen(data, GlobalSize(handle) / sizeof(wchar_t)));
  GlobalUnlock(handle);
  return text;
}

bool writeClipboardText(HWND owner, const std::wstring& text) {
  OpenedClipboard clipboard(owner);
  if (!clipboard) return false;
  const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
  HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (!handle) return false;
  void* data = GlobalLock(handle);
  if (!data) { GlobalFree(handle); return false; }
  memcpy(data, text.c_str(), bytes);
  GlobalUnlock(handle);
  if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, handle)) return true; // 이제 Windows가 소유한다
  GlobalFree(handle);
  return false;
}

} // namespace viewer
