param(
    [switch]$Debug
)

$ErrorActionPreference = 'Stop'

$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$BuildDir = Join-Path $ProjectRoot 'build'
$SrcDir = Join-Path $ProjectRoot 'src'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsPath = $null
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}

if (-not $vsPath) {
    $fallbackCandidates = @(
        "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools",
        "${env:ProgramFiles}\Microsoft Visual Studio\2022\Community",
        "${env:ProgramFiles}\Microsoft Visual Studio\2022\Professional",
        "${env:ProgramFiles}\Microsoft Visual Studio\2022\Enterprise"
    )
    foreach ($candidate in $fallbackCandidates) {
        if (Test-Path (Join-Path $candidate 'VC\Auxiliary\Build\vcvars64.bat')) {
            $vsPath = $candidate
            break
        }
    }
}

if (-not $vsPath) {
    throw 'MSVC x64/x86 빌드 도구가 설치된 Visual Studio를 찾을 수 없습니다.'
}

$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $vcvars)) {
    throw "vcvars64.bat를 찾을 수 없습니다: $vcvars"
}

New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

$sources = @(
    'src\main.cpp',
    'src\config.cpp',
    'src\monitor_manager.cpp',
    'src\json.cpp',
    'src\weather_model.cpp',
    'src\weather_service.cpp',
    'src\renderer.cpp',
    'src\context_menu.cpp',
    'src\popup_window.cpp',
    'src\settings_window.cpp',
    'src\overlay_window.cpp'
) | ForEach-Object { "`"$_`"" }

$rcFile = 'src\WeatherBreeze.rc'
$resFile = 'build\WeatherBreeze.res'
$outExe = 'build\WeatherBreeze.exe'

if ($Debug) {
    $clFlags = '/nologo /std:c++20 /Od /Zi /MTd /EHsc /W4 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_DEBUG'
    $linkFlags = "/nologo /DEBUG /SUBSYSTEM:WINDOWS /OUT:`"$outExe`""
} else {
    $clFlags = '/nologo /std:c++20 /O2 /GL /MT /EHsc /W4 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DNDEBUG'
    $linkFlags = "/nologo /LTCG /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /OUT:`"$outExe`""
}

$libs = 'user32.lib gdi32.lib comctl32.lib d2d1.lib dwrite.lib ole32.lib shell32.lib shcore.lib advapi32.lib winhttp.lib crypt32.lib dwmapi.lib wtsapi32.lib'

$batLines = @(
    '@echo off',
    "call `"$vcvars`" >nul",
    'if errorlevel 1 exit /b %errorlevel%',
    "rc.exe /nologo /I `"src`" /fo `"$resFile`" `"$rcFile`"",
    'if errorlevel 1 exit /b %errorlevel%',
    "cl.exe $clFlags /I `"src`" /Fo`"build\\`" $($sources -join ' ') `"$resFile`" /link $linkFlags $libs",
    'exit /b %errorlevel%'
)

$tempBat = Join-Path $BuildDir 'build_run.bat'
[System.IO.File]::WriteAllLines($tempBat, $batLines, (New-Object System.Text.UTF8Encoding($false)))

Push-Location $ProjectRoot
try {
    & cmd.exe /c "`"$tempBat`""
    if ($LASTEXITCODE -ne 0) {
        throw "빌드 실패 (exit code: $LASTEXITCODE)"
    }
} finally {
    Pop-Location
    Remove-Item $tempBat -ErrorAction SilentlyContinue
}

$fullOutExe = Join-Path $ProjectRoot $outExe
Write-Host "빌드 완료: $fullOutExe"
$item = Get-Item $fullOutExe
Write-Host ("파일 크기: {0:N0} bytes ({1:N2} KB)" -f $item.Length, ($item.Length / 1KB))
