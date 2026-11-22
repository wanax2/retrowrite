# Builds Amber Pro on Windows and collects a ready-to-run folder in .\dist
#
#   powershell -ExecutionPolicy Bypass -File .\build.ps1
#   powershell -ExecutionPolicy Bypass -File .\build.ps1 -QtDir C:\Qt\6.8.3\mingw_64
#
# Needs Qt 6 (6.4 or newer) from the Qt Online Installer with these components:
#   Qt 6.x > MinGW 64-bit, and Developer and Designer Tools > MinGW, CMake, Ninja
param(
    [string]$QtDir = "",
    [string]$QtRoot = "C:\Qt",
    [switch]$Clean
)
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

function Fail($msg) { Write-Host "`n$msg" -ForegroundColor Red; exit 1 }

if (-not $QtDir) {
    if (-not (Test-Path $QtRoot)) { Fail "Qt was not found in $QtRoot. Install it from https://www.qt.io/download-qt-installer or pass -QtDir." }
    $kits = Get-ChildItem $QtRoot -Directory | Where-Object { $_.Name -match '^6\.\d+' } |
        Sort-Object { [version]($_.Name -replace '[^\d\.].*$', '') } -Descending |
        ForEach-Object { Get-ChildItem $_.FullName -Directory | Where-Object { $_.Name -like 'mingw*_64' } }
    if (-not $kits) { Fail "No Qt 6 MinGW kit under $QtRoot. In the Qt Maintenance Tool add 'Qt 6.x > MinGW 64-bit'." }
    $QtDir = $kits[0].FullName
}
Write-Host "Qt kit:    $QtDir"

# Toolchain that ships with the Qt installer
$tools = Join-Path $QtRoot "Tools"
$mingw = Get-ChildItem $tools -Directory -ErrorAction SilentlyContinue | Where-Object { $_.Name -like 'mingw*_64' } | Sort-Object Name -Descending | Select-Object -First 1
$cmakeDir = Join-Path $tools "CMake_64\bin"
$ninjaDir = Join-Path $tools "Ninja"
$paths = @("$QtDir\bin")
if ($mingw) { $paths += "$($mingw.FullName)\bin" }
if (Test-Path $cmakeDir) { $paths += $cmakeDir }
if (Test-Path $ninjaDir) { $paths += $ninjaDir }
$env:PATH = ($paths -join ';') + ';' + $env:PATH

if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) { Fail "CMake was not found. Add 'Developer and Designer Tools > CMake' in the Qt Maintenance Tool." }
if (-not (Get-Command g++ -ErrorAction SilentlyContinue)) { Fail "The MinGW compiler was not found. Add 'Developer and Designer Tools > MinGW' in the Qt Maintenance Tool." }
$generator = if (Get-Command ninja -ErrorAction SilentlyContinue) { "Ninja" } else { "MinGW Makefiles" }
Write-Host "Compiler:  $((Get-Command g++).Source)"
Write-Host "Generator: $generator`n"

if ($Clean -and (Test-Path build)) { Remove-Item -Recurse -Force build }
cmake -S . -B build -G $generator -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$QtDir"
if ($LASTEXITCODE) { Fail "CMake configuration failed." }
cmake --build build --parallel
if ($LASTEXITCODE) { Fail "The build failed." }

if (Test-Path dist) { Remove-Item -Recurse -Force dist }
New-Item -ItemType Directory dist | Out-Null
Copy-Item build\AmberPro.exe dist\
# spelling dictionary and thesaurus
New-Item -ItemType Directory dist\dict | Out-Null
Copy-Item dict\*.aff, dict\*.dic, dict\*.amt, dict\*.txt dist\dict\
windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw dist\AmberPro.exe | Out-Null
if ($LASTEXITCODE) { Fail "windeployqt could not copy the Qt libraries." }

Write-Host "`nDone. Run dist\AmberPro.exe" -ForegroundColor Green
