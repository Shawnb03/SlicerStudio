# SlicerStudio - build the real PrusaSlicer engine (libslic3r + prusa-slicer-console.exe) once on Windows.
# Pins PrusaSlicer tag version_2.9.8 and uses the Visual Studio 17 2022 generator (VS 2022 Build Tools).
# Output: dist-prusaslicer\prusa\ (prusa-slicer-console.exe + DLLs + resources) and dist-prusaslicer\prusaslicer-engine.zip
#
# Usage (normal PowerShell or cmd):
#   powershell -ExecutionPolicy Bypass -File scripts\build-prusaslicer.ps1
# Optional parameters:
#   -Root C:\src\PrusaSlicer     source/build folder (default C:\src\PrusaSlicer)
#   -OutDir dist-prusaslicer     output folder for the zip (default: repo root\dist-prusaslicer)
#   -CMake "C:\...\cmake.exe"    cmake path (default: cmake on PATH, then the VS 2026 bundled cmake)
#   -Config Release              build configuration
#   -SkipDeps                    skip the dependency build (when it already succeeded)
param(
    [string]$Tag = "version_2.9.8",
    [string]$Root = "C:\src\PrusaSlicer",
    [string]$OutDir = "",
    [string]$CMake = "",
    [string]$Config = "Release",
    [switch]$SkipDeps
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($OutDir)) { $OutDir = Join-Path $RepoRoot "dist-prusaslicer" }
$RepoUrl = "https://github.com/prusa3d/PrusaSlicer.git"
$Generator = "Visual Studio 17 2022"

function Fail([string]$msg) { Write-Host "ERROR: $msg" -ForegroundColor Red; exit 1 }
function Step([string]$msg) { Write-Host "== $msg" -ForegroundColor Cyan }

Step "PrusaSlicer $Tag -> console target ($Generator)"

# --- 1. cmake ---
if ([string]::IsNullOrWhiteSpace($CMake)) {
    $cmd = Get-Command cmake -ErrorAction SilentlyContinue
    if ($cmd) { $CMake = $cmd.Source }
}
if ([string]::IsNullOrWhiteSpace($CMake)) {
    $bundled = "C:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    if (Test-Path $bundled) { $CMake = $bundled }
}
if ([string]::IsNullOrWhiteSpace($CMake) -or -not (Test-Path $CMake)) {
    Fail "cmake not found. Install CMake 4.2+ or pass -CMake <path to cmake.exe>."
}
$cmakeVersion = (& $CMake --version | Select-Object -First 1)
Write-Host "Using $cmakeVersion ($CMake)"

# --- 2. Visual Studio 2022 (Build Tools or IDE) with the C++ compiler ---
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { Fail "vswhere.exe not found. Install Visual Studio 2022 Build Tools with 'Desktop development with C++'." }
$vsPath = (& $vswhere -products * -version "[17.0,18.0)" -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
if ([string]::IsNullOrWhiteSpace($vsPath)) {
    Fail "Visual Studio 2022 with the C++ workload was not found (the build uses the 'Visual Studio 17 2022' generator). Install VS 2022 Build Tools and tick 'Desktop development with C++'."
}
Write-Host "Visual Studio 2022: $vsPath"

# --- 3. Clone the pinned tag ---
if (-not (Test-Path (Join-Path $Root ".git"))) {
    Step "Cloning $RepoUrl ($Tag) into $Root"
    $parent = Split-Path -Parent $Root
    if (-not (Test-Path $parent)) { New-Item -ItemType Directory -Path $parent | Out-Null }
    & git clone --depth 1 --branch $Tag $RepoUrl $Root
    if ($LASTEXITCODE -ne 0) { Fail "git clone failed" }
} else {
    $head = (& git -C $Root describe --tags --always 2>$null)
    Write-Host "Source already present at $Root ($head)"
}
Set-Location $Root

# --- 4. Dependencies (long: 1.5-3 hours on the first run) ---
if (-not $SkipDeps) {
    Step "Configuring dependencies"
    & $CMake -S deps -B deps\build -G $Generator -A x64 -DDEP_DEBUG=OFF
    if ($LASTEXITCODE -ne 0) { Fail "deps configure failed" }
    Step "Building dependencies (Release, this takes hours)"
    & $CMake --build deps\build --config $Config -- /m
    if ($LASTEXITCODE -ne 0) { Fail "deps build failed" }
} else {
    Step "Skipping dependencies (-SkipDeps)"
}
$depsPrefix = Join-Path $Root "deps\build\destdir\usr\local"
if (-not (Test-Path $depsPrefix)) { Fail "Dependencies prefix not found: $depsPrefix" }

# --- 5. Configure + build the console target ---
Step "Configuring PrusaSlicer"
& $CMake -S . -B build -G $Generator -A x64 -DCMAKE_BUILD_TYPE=$Config -DCMAKE_CONFIGURATION_TYPES=$Config -DSLIC3R_BUILD_TESTS=OFF -DSLIC3R_GUI=OFF "-DCMAKE_PREFIX_PATH=$($depsPrefix -replace '\\','/')"
if ($LASTEXITCODE -ne 0) { Fail "PrusaSlicer configure failed" }

Step "Building prusa-slicer-console ($Config)"
& $CMake --build build --config $Config --target PrusaSlicer_app_console -- /m
& $CMake --build build --config $Config --target PrusaSlicerDllsCopy -- /m
if ($LASTEXITCODE -ne 0) { Fail "prusa-slicer-console build failed" }

# --- 6. Collect the output ---
$binDir = Join-Path $Root "build\src\$Config"
$exe = Join-Path $binDir "prusa-slicer-console.exe"
if (-not (Test-Path $exe)) {
    # Some configurations put the binaries in build\src\Release or a sub-folder; search for the exe.
    $found = Get-ChildItem -Path (Join-Path $Root "build") -Filter "prusa-slicer-console.exe" -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($found) { $exe = $found.FullName; $binDir = $found.DirectoryName }
}
if (-not (Test-Path $exe)) { Fail "prusa-slicer-console.exe was not found under build\src" }

$stage = Join-Path $OutDir "prusa"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Path $stage | Out-Null
Copy-Item $exe $stage
Get-ChildItem -Path $binDir -Filter "*.dll" -ErrorAction SilentlyContinue | Copy-Item -Destination $stage
$resources = Join-Path $Root "resources"
if (Test-Path $resources) { Copy-Item -Recurse $resources (Join-Path $stage "resources") }

Step "Testing the console tool"
$help = & (Join-Path $stage "prusa-slicer-console.exe") --help 2>&1 | Select-Object -First 3
if ($LASTEXITCODE -ne 0) { Write-Host "WARNING: prusa-slicer-console.exe --help returned $LASTEXITCODE" -ForegroundColor Yellow }
Write-Host ($help -join "`n")

$zip = Join-Path $OutDir "prusaslicer-engine.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path $stage -DestinationPath $zip
Write-Host ""
Write-Host "Done." -ForegroundColor Green
Write-Host "  Console tool folder: $stage"
Write-Host "  Upload zip:          $zip"
Write-Host "  SlicerStudio looks for prusa-slicer-console.exe in the 'prusa' folder next to SlicerStudio.exe"
Write-Host "  or at the path in the SLICERSTUDIO_PRUSA_CONSOLE environment variable."
