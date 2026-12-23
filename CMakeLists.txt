cmake_minimum_required(VERSION 3.24)
project(TunnelDeskViewer VERSION 0.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded) # 실행 파일 하나로 배포한다
add_compile_options(/utf-8 /W4 /WX /EHsc)
add_compile_definitions(UNICODE _UNICODE NOMINMAX)

add_library(core STATIC src/Address.cpp src/KeyRouter.cpp)
target_include_directories(core PUBLIC src)

enable_testing()
add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE core)
add_test(NAME test_core COMMAND test_core)

include(cmake/WebView2.cmake)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/page-bridge.js)
file(READ src/page-bridge.js PAGE_BRIDGE_SOURCE)
configure_file(cmake/PageBridge.h.in generated/PageBridge.h @ONLY)

add_executable(TunnelDeskViewer WIN32 src/main.cpp src/Clipboard.cpp src/KeyCapture.cpp src/ViewerWindow.cpp src/app.rc src/app.manifest)
target_include_directories(TunnelDeskViewer PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(TunnelDeskViewer PRIVATE VIEWER_VERSION=L"${PROJECT_VERSION}")
target_link_libraries(TunnelDeskViewer PRIVATE core webview2 user32 gdi32 shell32 shlwapi ole32 advapi32 wtsapi32 version)
# 리소스 컴파일러는 아이콘 파일의 변경을 추적하지 않는다.
set_source_files_properties(src/app.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.ico")
