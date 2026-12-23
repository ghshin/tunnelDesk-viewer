# Microsoft의 WebView2 SDK를 받아 정적으로 연결한다. 내용이 바뀌면 해시가 달라 빌드가 멈춘다.
set(WEBVIEW2_VERSION 1.0.4402.50)
set(WEBVIEW2_SHA256 ce932a5fc2e49a050839434eec3d31f8ff0b7cb8e2ffcc79cb541b256f4b1f2b)
set(_wv2_archive "${CMAKE_CURRENT_BINARY_DIR}/webview2-${WEBVIEW2_VERSION}.zip")
set(_wv2_dir "${CMAKE_CURRENT_BINARY_DIR}/webview2-${WEBVIEW2_VERSION}")
if(NOT EXISTS "${_wv2_dir}/build/native/include/WebView2.h")
  file(DOWNLOAD
    "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/${WEBVIEW2_VERSION}/microsoft.web.webview2.${WEBVIEW2_VERSION}.nupkg"
    "${_wv2_archive}" EXPECTED_HASH SHA256=${WEBVIEW2_SHA256} TLS_VERIFY ON)
  file(ARCHIVE_EXTRACT INPUT "${_wv2_archive}" DESTINATION "${_wv2_dir}")
endif()
add_library(webview2 INTERFACE)
target_include_directories(webview2 SYSTEM INTERFACE "${_wv2_dir}/build/native/include")
target_link_libraries(webview2 INTERFACE "${_wv2_dir}/build/native/x64/WebView2LoaderStatic.lib")
