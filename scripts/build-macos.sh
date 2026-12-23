#!/bin/bash
# TunnelDesk Viewer.app을 만들어 ~/Applications에 설치한다.
# 사용법: scripts/build-macos.sh [--tests] [--no-install]
# SIGN_IDENTITY를 지정하면 그 인증서로 서명한다. 없으면 임시 서명이라 다시 빌드할 때마다 권한을 새로 허용해야 할 수 있다.
set -euo pipefail
cd "$(dirname "$0")/.."

run_tests=0
install=1
for argument in "$@"; do
  case "$argument" in
    --tests) run_tests=1 ;;
    --no-install) install=0 ;;
    *) echo "알 수 없는 옵션: ${argument}" >&2; exit 2 ;;
  esac
done

version=$(sed -nE 's/^project\(TunnelDeskViewer VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)
[[ -n "$version" ]] || { echo 'CMakeLists.txt에서 버전을 찾지 못했습니다.' >&2; exit 1; }

if [[ "$run_tests" == 1 ]]; then swift test; fi
swift build -c release

app="build/TunnelDesk Viewer.app"
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp "$(swift build -c release --show-bin-path)/TunnelDeskViewer" "$app/Contents/MacOS/"
cp packaging/macos/Info.plist "$app/Contents/Info.plist"
cp assets/icon.icns src/core/page-bridge.js LICENSE "$app/Contents/Resources/"
for key in CFBundleShortVersionString CFBundleVersion; do
  /usr/libexec/PlistBuddy -c "Set :$key $version" "$app/Contents/Info.plist"
done
codesign --force --options runtime --timestamp=none --sign "${SIGN_IDENTITY:--}" "$app"
codesign --verify --deep --strict "$app"
echo "만든 앱: $app"

if [[ "$install" == 1 ]]; then
  mkdir -p "$HOME/Applications"
  rm -rf "$HOME/Applications/TunnelDesk Viewer.app"
  ditto "$app" "$HOME/Applications/TunnelDesk Viewer.app"
  echo '실행: open ~/Applications/TunnelDesk\ Viewer.app'
fi
