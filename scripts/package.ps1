param(
    [string]$QtRoot = 'D:\work\QtSDK\5.15.2\mingw81_64',
    [string]$MinGWRoot = 'D:\work\QtSDK\Tools\mingw810_64',
    [string]$Ninja = 'D:\work\QtSDK\Tools\Ninja\ninja.exe',
    [switch]$SkipBuild
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
if (!$SkipBuild) { & (Join-Path $PSScriptRoot 'build.ps1') -QtRoot $QtRoot -MinGWRoot $MinGWRoot -Ninja $Ninja }
$packagePath = Join-Path $projectRoot 'dist\ClangFormatTool'
New-Item -ItemType Directory -Force -Path $packagePath, (Join-Path $packagePath 'tools'), (Join-Path $packagePath 'examples') | Out-Null
Copy-Item -LiteralPath (Join-Path $projectRoot 'build\ClangFormatTool.exe') -Destination $packagePath -Force
Copy-Item -LiteralPath (Join-Path $projectRoot 'clang-format-23_windows-amd64.exe') -Destination (Join-Path $packagePath 'tools') -Force
Copy-Item -LiteralPath (Join-Path $projectRoot 'examples\.clang-format') -Destination (Join-Path $packagePath 'examples') -Force
Copy-Item -LiteralPath (Join-Path $projectRoot 'README.md') -Destination $packagePath -Force
$savedPath = $env:PATH
try {
    $env:PATH = (Join-Path $MinGWRoot 'bin') + ';' + (Join-Path $QtRoot 'bin') + ';' + $env:PATH
    & (Join-Path $QtRoot 'bin\windeployqt.exe') --release --no-translations --no-opengl-sw --compiler-runtime (Join-Path $packagePath 'ClangFormatTool.exe')
    if ($LASTEXITCODE -ne 0) {
        # This Qt 5 MinGW SDK marks its release platform plugin as debug in PE metadata.
        # Copy the verified Widgets dependency set when windeployqt rejects that plugin.
        foreach ($library in @('Qt5Core.dll', 'Qt5Gui.dll', 'Qt5Widgets.dll')) {
            Copy-Item -LiteralPath (Join-Path $QtRoot "bin\$library") -Destination $packagePath -Force
        }
        foreach ($library in @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
            Copy-Item -LiteralPath (Join-Path $MinGWRoot "bin\$library") -Destination $packagePath -Force
        }
        New-Item -ItemType Directory -Force -Path (Join-Path $packagePath 'platforms') | Out-Null
        Copy-Item -LiteralPath (Join-Path $QtRoot 'plugins\platforms\qwindows.dll') -Destination (Join-Path $packagePath 'platforms') -Force
        $global:LASTEXITCODE = 0
    }
    Set-Content -LiteralPath (Join-Path $packagePath 'qt.conf') -Value @('[Paths]', 'Prefix=.', 'Plugins=.') -Encoding ascii
} finally {
    $env:PATH = $savedPath
}
$archivePath = Join-Path $projectRoot 'dist\ClangFormatTool-win64.zip'
Compress-Archive -LiteralPath $packagePath -DestinationPath $archivePath -Force
Write-Output "Package: $packagePath"
Write-Output "Archive: $archivePath"
