#pragma once
#include <windows.h>

// 실제 접속 목록을 건드리지 않게 이 프로세스의 HKCU를 임시 키로 바꾼다.
class TestRegistry {
public:
  TestRegistry() {
    RegDeleteTreeW(HKEY_CURRENT_USER, kTestKey);
    // 임시 키 아래에는 임시 키만 만들 수 있어 viewer의 키도 미리 만든다.
    isReady_ = create(HKEY_CURRENT_USER, kTestKey, root_) && create(root_, L"Software\\TunnelDeskViewer", viewer_) &&
               RegOverridePredefKey(HKEY_CURRENT_USER, root_) == ERROR_SUCCESS;
  }
  ~TestRegistry() {
    if (isReady_) RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
    if (viewer_) RegCloseKey(viewer_);
    if (root_) RegCloseKey(root_);
    RegDeleteTreeW(HKEY_CURRENT_USER, kTestKey);
  }
  TestRegistry(const TestRegistry&) = delete;
  TestRegistry& operator=(const TestRegistry&) = delete;
  bool isReady() const { return isReady_; }

private:
  static constexpr wchar_t kTestKey[] = L"Software\\" TEST_REGISTRY_NAME;
  static bool create(HKEY parent, const wchar_t* name, HKEY& key) {
    return RegCreateKeyExW(parent, name, 0, nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &key, nullptr) == ERROR_SUCCESS;
  }

  HKEY root_ = nullptr, viewer_ = nullptr;
  bool isReady_ = false;
};
