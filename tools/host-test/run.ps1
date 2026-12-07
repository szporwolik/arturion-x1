# Builds and runs the host tests in this folder.
#
# The firmware sources are compiled as they are - not copied, not rewritten - with
# stubs/ first on the include path so <Arduino.h> resolves to the stub instead of
# the real framework. See README.md for what that does and does not prove.

$ErrorActionPreference = 'Stop'

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$core = Join-Path $here '..\..\firmware\core'
$navcam = Join-Path $here '..\..\firmware\navcam'
$build = Join-Path $here '.build'
New-Item -ItemType Directory -Force -Path $build | Out-Null

# Visual Studio through vswhere: the build tools are installed on this machine but
# cl.exe is not on PATH, and vcvars64.bat is the supported way to get it there.
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found - install the MSVC build tools" }
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw "no Visual Studio with C++ tools found" }
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $vcvars)) { throw "vcvars64.bat not found under $vsPath" }

# The Windows SDK is installed on this machine but this vcvars64.bat does not put
# it on INCLUDE (only the MSVC headers), so the paths are added here. Newest SDK
# wins; the version is discovered rather than hardcoded so a machine update does
# not quietly break the test.
$kits = "${env:ProgramFiles(x86)}\Windows Kits\10"
$sdkVersion = Get-ChildItem (Join-Path $kits 'Include') -Directory |
  Where-Object { $_.Name -like '10.*' -and (Test-Path (Join-Path $_.FullName 'ucrt')) } |
  Sort-Object Name -Descending | Select-Object -First 1
if (-not $sdkVersion) { throw "no Windows SDK with the UCRT found under $kits" }
$sdkInc = Join-Path $kits ('Include\' + $sdkVersion.Name)
$sdkLib = Join-Path $kits ('Lib\' + $sdkVersion.Name)

$includes = @(
  (Join-Path $here 'stubs'),
  (Join-Path $core 'include'),
  (Join-Path $core 'src'),
  (Join-Path $navcam 'src'),
  (Join-Path $core '.pio\libdeps\core\ArduinoJson\src')
)

# One entry per test program: its own main(), its own sources.
$tests = @(
  @{
    name = 'safety'
    sources = @(
      (Join-Path $here 'safety_test.cpp'),
      (Join-Path $core 'src\safety.cpp'),
      (Join-Path $core 'src\drive.cpp')
    )
  },
  @{
    name = 'grab'
    sources = @(
      (Join-Path $here 'grab_test.cpp')
    )
  },
  @{
    name = 'blank'
    sources = @(
      (Join-Path $here 'blank_test.cpp')
    )
  },
  @{
    name = 'env'
    sources = @(
      (Join-Path $here 'env_test.cpp'),
      (Join-Path $core 'src\environment_sensor.cpp')
    )
  },
  @{
    name = 'battery'
    sources = @(
      (Join-Path $here 'battery_test.cpp')
    )
  }
)

$failed = $false
foreach ($test in $tests) {
  # Everything goes into one batch file: inside a single cmd line `%INCLUDE%` would be
  # expanded before vcvars64.bat ever runs, which silently drops the MSVC paths.
  $exe = Join-Path $build ($test.name + '-test.exe')
  $bat = @(
    '@echo off',
    ('call "' + $vcvars + '" >nul'),
    ('set INCLUDE=' + (Join-Path $sdkInc 'ucrt') + ';' + (Join-Path $sdkInc 'um') + ';' + (Join-Path $sdkInc 'shared') + ';%INCLUDE%'),
    ('set LIB=' + (Join-Path $sdkLib 'ucrt\x64') + ';' + (Join-Path $sdkLib 'um\x64') + ';%LIB%'),
    ('cl /nologo /std:c++17 /EHsc /W4 /I"' + ($includes -join '" /I"') + '" ' +
     (($test.sources | ForEach-Object { '"' + $_ + '"' }) -join ' ') +
     ' /Fe:"' + $exe + '" /Fo:"' + $build + '\\"')
  )
  $batPath = Join-Path $build ($test.name + '-build.bat')
  $bat | Set-Content -Path $batPath -Encoding ASCII

  Write-Host "=== $($test.name) ==="
  & $env:ComSpec /c "`"$batPath`""
  if ($LASTEXITCODE -ne 0) { throw "compilation of $($test.name) failed" }

  & $exe
  if ($LASTEXITCODE -ne 0) {
    # Keep going so one failure does not hide the state of the other programs, but
    # do not let the last program's success be mistaken for all of them passing.
    Write-Host "$($test.name) tests failed" -ForegroundColor Red
    $failed = $true
  }
}

if ($failed) { throw "at least one host test failed" }
