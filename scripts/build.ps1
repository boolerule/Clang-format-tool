param(
    [string]$QtRoot = 'D:\work\QtSDK\5.15.2\mingw81_64',
    [string]$MinGWRoot = 'D:\work\QtSDK\Tools\mingw810_64',
    [string]$Ninja = 'D:\work\QtSDK\Tools\Ninja\ninja.exe'
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$buildPath = Join-Path $projectRoot 'build'
$savedPath = $env:PATH
try {
    $env:PATH = (Join-Path $MinGWRoot 'bin') + ';' + (Join-Path $QtRoot 'bin') + ';' + $env:PATH
    & cmake -S $projectRoot -B $buildPath -G Ninja "-DCMAKE_MAKE_PROGRAM=$Ninja" "-DCMAKE_CXX_COMPILER=$MinGWRoot/bin/g++.exe" "-DCMAKE_PREFIX_PATH=$QtRoot" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
    if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
    & cmake --build $buildPath --parallel 4
    if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
    & ctest --test-dir $buildPath --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
} finally {
    $env:PATH = $savedPath
}
