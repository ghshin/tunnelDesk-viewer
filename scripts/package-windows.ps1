# 배포용 압축 파일을 만든다. 빌드와 테스트를 먼저 통과해야 한다.
# 사용법: pwsh scripts/package-windows.ps1
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$root = Split-Path $PSScriptRoot
$build = Join-Path $root 'build'

cmake -S $root -B $build -A x64
cmake --build $build --config Release
ctest --test-dir $build -C Release --output-on-failure
node --test (Join-Path $root 'tests/page-bridge.test.mjs')

$program = Get-Item (Join-Path $build 'Release/TunnelDeskViewer.exe')
$archive = Join-Path $build "TunnelDeskViewer-$($program.VersionInfo.ProductVersion)-windows-x64.zip"
Compress-Archive -Force -DestinationPath $archive -Path $program, (Join-Path $root 'LICENSE'), (Join-Path $root 'THIRD_PARTY_LICENSES.md')
"$archive"
"SHA-256: $((Get-FileHash $archive).Hash)"
