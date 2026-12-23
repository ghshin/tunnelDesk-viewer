#pragma once
#include <optional>
#include <string>
#include <windows.h>

namespace viewer {

std::optional<std::wstring> readClipboardText(HWND owner);
bool writeClipboardText(HWND owner, const std::wstring& text);

} // namespace viewer
