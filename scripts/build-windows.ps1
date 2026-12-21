#Requires -Version 5.1
<#
.SYNOPSIS
    Builds SlicerStudio for Windows 11 (64-bit) from C++20 source with CMake, Ninja and Qt 6.

.DESCRIPTION
    Configures and builds the C++ project (Release), runs SlicerStudioCoreTests.exe, copies
    SlicerStudio.exe into dist\SlicerStudio-win64-portable, runs windeployqt to add the Qt 6
    DLLs and plugins (including the software OpenGL fallback opengl32sw.dll), checks that
    SlicerStudio.exe is a 64-bit binary, runs the headless slicing smoke test and the GUI
    self-test (offscreen OpenGL 2.0 render, software GL forced), and with -Package creates
    dist\SlicerStudio-0.2.0-win64-portable.zip and (when Inno Setup 6 is installed) the
    installer dist\SlicerStudio-0.2.0-win64-setup.exe.

    Qt 6 is found in this order: -QtDir parameter, $env:QT_ROOT_DIR, $env:QTDIR, or the
    Qt installer default C:\Qt\6.5.3\msvc2019_64. Run the script from a "x64 Native Tools
    Command Prompt for VS 2022" (or any shell with cmake, ninja, cl and Qt 6 on PATH /
    QT_ROOT_DIR set).

.PARAMETER Config
    Release (default) or Debug. The installer and portable zip are only built for Release.

.PARAMETER Package
    Also create the portable zip and the Inno Setup installer.

.PARAMETER QtDir
    Qt 6 kit folder, for example C:\Qt\6.5.3\msvc2019_64.

.PARAMETER SkipTests
    Skip the core tests and the GUI self-test.

.EXAMPLE
    .\scripts\build-windows.ps1 -QtDir C:\Qt\6.5.3\msvc2019_64 -Package
#>
param(
    [ValidateSet("Release", "Debug")]
    [string]$Config = "Release",
    [switch]$Package,
    [switch]$SkipTests,
    [string]$QtDir = ""
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root
$Version = "0.2.0"

function Fail([string]$Message) {
    Write-Host "ERROR: $Message" -ForegroundColor Red
    exit 1
}

# --- 1. Check the toolchain -----------------------------------------------------------
if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    Fail @"
cmake was not found in PATH.
Install CMake 3.20+ from https://cmake.org/download/ (or: winget install Kitware.CMake),
install Ninja (winget install Ninja-build.Ninja), and run this script from the
"x64 Native Tools Command Prompt for VS 2022" so that cl.exe is on PATH.
"@
}
if (-not (Get-Command ninja -ErrorAction SilentlyContinue)) {
    Fail "ninja was not found in PATH. Install it with: winget install Ninja-build.Ninja"
}
if (-not (Get-Command cl -ErrorAction SilentlyContinue)) {
    Fail @"
cl.exe (MSVC) was not found in PATH.
Open the "x64 Native Tools Command Prompt for VS 2022" (or run vcvars64.bat) and run this script again.
Visual Studio 2022 Build Tools: https://visualstudio.microsoft.com/downloads/
"@
}

if (-not $QtDir) {
    if ($env:QT_ROOT_DIR) { $QtDir = $env:QT_ROOT_DIR }
    elseif ($env:QTDIR) { $QtDir = $env:QTDIR }
    else {
        $candidate = "C:\Qt\6.5.3\msvc2019_64"
        if (Test-Path $candidate) { $QtDir = $candidate }
    }
}
if (-not $QtDir -or -not (Test-Path (Join-Path $QtDir "bin\windeployqt.exe"))) {
    Fail @"
Qt 6 was not found.
Install Qt 6 with the Qt Online Installer (https://www.qt.io/download-qt-installer), select
Qt 6.x > MSVC 2019 64-bit (works with VS 2022), then either set QT_ROOT_DIR or pass -QtDir,
for example:
    .\scripts\build-windows.ps1 -QtDir C:\Qt\6.5.3\msvc2019_64 -Package
"@
}
Write-Host "Qt 6: $QtDir"
$windeployqt = Join-Path $QtDir "bin\windeployqt.exe"

# --- 2. Configure and build -----------------------------------------------------------
$build = "build-cpp"
& cmake -S . -B $build -G Ninja "-DCMAKE_BUILD_TYPE=$Config" "-DCMAKE_PREFIX_PATH=$QtDir"
if ($LASTEXITCODE -ne 0) { Fail "CMake configure failed." }
& cmake --build $build --parallel
if ($LASTEXITCODE -ne 0) { Fail "Build failed." }

# --- 3. Core tests --------------------------------------------------------------------
if (-not $SkipTests) {
    $tests = Join-Path $build "SlicerStudioCoreTests.exe"
    if (-not (Test-Path $tests)) { $tests = Join-Path $build "$Config\SlicerStudioCoreTests.exe" }
    & $tests
    if ($LASTEXITCODE -ne 0) { Fail "Core tests failed." }
}

# --- 4. Assemble the portable folder + windeployqt ------------------------------------
$publish = "dist/SlicerStudio-win64-portable"
if (Test-Path $publish) { Remove-Item $publish -Recurse -Force }
New-Item -ItemType Directory -Force -Path $publish | Out-Null
$builtExe = Join-Path $build "SlicerStudio.exe"
if (-not (Test-Path $builtExe)) { $builtExe = Join-Path $build "$Config\SlicerStudio.exe" }
if (-not (Test-Path $builtExe)) { Fail "Build finished but SlicerStudio.exe was not found." }
Copy-Item $builtExe $publish

$exe = Join-Path $publish "SlicerStudio.exe"
$deployArgs = @("--release")
if ($Config -eq "Debug") { $deployArgs = @("--debug") }
$deployArgs += (Resolve-Path $exe).Path
& $windeployqt @deployArgs
if ($LASTEXITCODE -ne 0) { Fail "windeployqt failed." }
Copy-Item README.md, LICENSE, NOTICE.md $publish
Copy-Item examples "$publish/examples" -Recurse
Write-Host "Published: $((Resolve-Path $exe).Path)"

# --- 5. 64-bit check ------------------------------------------------------------------
$bytes = [System.IO.File]::ReadAllBytes((Resolve-Path $exe))
$peOffset = [BitConverter]::ToInt32($bytes, 0x3C)
$sig = [System.Text.Encoding]::ASCII.GetString($bytes, $peOffset, 4)
$machine = [BitConverter]::ToUInt16($bytes, $peOffset + 4)
$magic = [BitConverter]::ToUInt16($bytes, $peOffset + 24)
if ($sig -ne "PE`0`0" -or $machine -ne 0x8664 -or $magic -ne 0x20B) {
    Fail ("SlicerStudio.exe is not a 64-bit x64 PE32+ binary (sig={0}, machine=0x{1:X4}, magic=0x{2:X4})." -f $sig, $machine, $magic)
}
Write-Host "OK: SlicerStudio.exe is a 64-bit x64 PE32+ binary."

# --- 6. Smoke tests -------------------------------------------------------------------
New-Item -ItemType Directory -Force -Path "build/smoke" | Out-Null
$fullExe = (Resolve-Path $exe).Path
$fullModel = (Resolve-Path "examples/table_overhang.stl").Path
$sliceArgs = @($fullModel, "--slice", "-o", "build/smoke/table.gcode", "--supports", "tree", "--z-contour", "auto", "--infill", "20")
$p = Start-Process -FilePath $fullExe -ArgumentList $sliceArgs -Wait -PassThru
if ($p.ExitCode -ne 0) { Fail "Headless slice failed with exit code $($p.ExitCode)." }
if (-not (Select-String -Path "build/smoke/table.gcode" -Pattern ";TYPE:Support" -Quiet)) { Fail "The G-code has no support moves." }
Write-Host "OK: headless slice with tree supports and Z-axis contouring wrote build/smoke/table.gcode."

if (-not $SkipTests) {
    $env:QT_OPENGL = "software"
    $selfArgs = @($fullModel, "--supports", "tree", "--z-contour", "auto", "--self-test", "build/smoke/selftest-report.txt")
    $p = Start-Process -FilePath $fullExe -ArgumentList $selfArgs -Wait -PassThru
    if (Test-Path "build/smoke/selftest-report.txt") { Get-Content "build/smoke/selftest-report.txt" }
    if ($p.ExitCode -ne 0) { Fail "GUI self-test failed with exit code $($p.ExitCode)." }
    $report = Get-Content "build/smoke/selftest-report.txt" -Raw
    if ($report -notmatch "RESULT: PASS") { Fail "GUI self-test report does not say RESULT: PASS." }
    Write-Host "OK: GUI self-test passed (load, slice, G-code export, project save/open, OpenGL 2.0 screenshots)."
}

# --- 7. Package -----------------------------------------------------------------------
if ($Package) {
    if ($Config -ne "Release") { Fail "-Package is only supported with -Config Release." }
    $zip = "dist/SlicerStudio-$Version-win64-portable.zip"
    Compress-Archive -Path "$publish/*" -DestinationPath $zip -Force
    Write-Host "OK: $zip"

    $pf86 = [Environment]::GetFolderPath('ProgramFilesX86')
    $iscc = Join-Path $pf86 "Inno Setup 6\ISCC.exe"
    if (Test-Path $iscc) {
        & $iscc "installer\SlicerStudio.iss"
        if ($LASTEXITCODE -ne 0) { Fail "Inno Setup compilation failed." }
        Write-Host "OK: dist\SlicerStudio-$Version-win64-setup.exe"
    } else {
        Write-Host "Inno Setup 6 was not found; skipped the installer. Install it from https://jrsoftware.org/isdl.php to build the setup EXE." -ForegroundColor Yellow
    }
}

Write-Host ""
Write-Host "Done." -ForegroundColor Green
Write-Host "Run the app:      $exe"
if ($Package) { Write-Host "Portable folder:  $publish" }
