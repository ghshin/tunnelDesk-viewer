#include "ViewerWindow.h"
#include <objbase.h>
#include <shellapi.h>

// 사용법: TunnelDeskViewer.exe [호스트 주소]
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
  int argumentCount = 0;
  LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
  const std::wstring address = arguments && argumentCount > 1 ? arguments[1] : L"";
  LocalFree(arguments);

  int exitCode = 1;
  {
    viewer::ViewerWindow window;
    if (window.create(instance, show, address)) {
      MSG message{};
      while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
      }
      exitCode = static_cast<int>(message.wParam);
    }
  }
  CoUninitialize();
  return exitCode;
}
