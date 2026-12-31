cmake_minimum_required(VERSION 3.24)
project(TunnelDeskViewer VERSION 0.2.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded) # 실행 파일 하나로 배포한다
add_compile_options(/utf-8 /W4 /WX /EHsc)
add_compile_definitions(UNICODE _UNICODE NOMINMAX)

# 운영체제와 상관없는 규칙. 다른 운영체제에서도 함께 쓴다.
add_library(core STATIC src/core/Address.cpp src/core/HostList.cpp src/core/KeyRouter.cpp src/core/ViewerCore.cpp)
target_include_directories(core PUBLIC src/core)

if(NOT WIN32)
  message(FATAL_ERROR "macOS는 mac/build.sh로 빌드한다. Linux는 아직 지원하지 않는다.")
endif()

enable_testing()
add_executable(test_core tests/test_core.cpp src/windows/WindowsKeys.cpp)
target_include_directories(test_core PRIVATE src/windows)
target_link_libraries(test_core PRIVATE core)
add_test(NAME test_core COMMAND test_core)
add_executable(test_host_store tests/test_host_store.cpp src/windows/HostStore.cpp)
target_include_directories(test_host_store PRIVATE src/windows)
target_link_libraries(test_host_store PRIVATE core advapi32)
add_test(NAME test_host_store COMMAND test_host_store)
add_executable(test_host_dialog tests/test_host_dialog.cpp src/windows/HostListDialog.cpp src/windows/HostStore.cpp src/windows/app.rc src/windows/app.manifest)
target_include_directories(test_host_dialog PRIVATE src/windows)
target_link_libraries(test_host_dialog PRIVATE core advapi32 user32 comctl32)
add_test(NAME test_host_dialog COMMAND test_host_dialog)
target_compile_definitions(test_host_store PRIVATE TEST_REGISTRY_NAME=L"TunnelDeskViewerTestStore")
target_compile_definitions(test_host_dialog PRIVATE TEST_REGISTRY_NAME=L"TunnelDeskViewerTestDialog")
set_tests_properties(test_host_dialog PROPERTIES TIMEOUT 30)
add_executable(test_full_screen tests/test_full_screen.cpp src/windows/FullScreen.cpp)
target_include_directories(test_full_screen PRIVATE src/windows)
target_link_libraries(test_full_screen PRIVATE user32)
add_test(NAME test_full_screen COMMAND test_full_screen)
# 창을 띄우는 테스트를 함께 돌리면 서로 포커스를 빼앗아 실패한다.
set_tests_properties(test_host_dialog test_full_screen PROPERTIES RUN_SERIAL TRUE)

include(cmake/WebView2.cmake)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/core/page-bridge.js)
file(READ src/core/page-bridge.js PAGE_BRIDGE_SOURCE)
configure_file(cmake/PageBridge.h.in generated/PageBridge.h @ONLY)

configure_file(src/windows/version.rc.in generated/version.rc @ONLY)
add_executable(TunnelDeskViewer WIN32 "${CMAKE_CURRENT_BINARY_DIR}/generated/version.rc"
  src/windows/main.cpp src/windows/Clipboard.cpp src/windows/FullScreen.cpp src/windows/HostListDialog.cpp src/windows/HostStore.cpp src/windows/KeyCapture.cpp src/windows/ViewerWindow.cpp
  src/windows/WindowsKeys.cpp src/windows/app.rc src/windows/app.manifest)
target_include_directories(TunnelDeskViewer PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(TunnelDeskViewer PRIVATE VIEWER_VERSION=L"${PROJECT_VERSION}")
target_link_libraries(TunnelDeskViewer PRIVATE core webview2 user32 gdi32 shell32 shlwapi ole32 advapi32 wtsapi32 version comctl32)
# 리소스 컴파일러는 아이콘 파일의 변경을 추적하지 않는다.
set_source_files_properties(src/windows/app.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.ico")
