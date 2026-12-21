param(
  [string]$BuildDir = "",
  [string]$OutDir = "",
  [int]$Parallel = 2,
  [switch]$SkipTests
)

$ErrorActionPreference = "Stop"

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RepoRoot = (Resolve-Path (Join-Path $ScriptDir "..\..\..")).Path

if ([string]::IsNullOrWhiteSpace($BuildDir)) {
  $BuildDir = Join-Path $RepoRoot "build-go-windows-amd64"
}
if ([string]::IsNullOrWhiteSpace($OutDir)) {
  $OutDir = Join-Path $RepoRoot "release\golang\autolang\libs\windows_amd64"
}

Write-Host "=== Windows MinGW Toolchain ==="
& gcc -v
if ($LASTEXITCODE -ne 0) {
  throw "gcc not found in PATH. Install MinGW-w64 (GCC/G++) to build autolang_cabi.dll."
}

$Generator = if (Get-Command ninja -ErrorAction SilentlyContinue) { "Ninja" } else { "MinGW Makefiles" }
Write-Host "Using CMake generator: $Generator"

cmake -S $RepoRoot -B $BuildDir -G $Generator `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER=gcc `
  -DCMAKE_CXX_COMPILER=g++ `
  -DFETCHCONTENT_UPDATES_DISCONNECTED=OFF
if ($LASTEXITCODE -ne 0) {
  throw "CMake configure failed."
}

cmake --build $BuildDir --config Release --target autolang_cabi_shared --parallel $Parallel
if ($LASTEXITCODE -ne 0) {
  throw "CMake build failed."
}

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$DllPath = Join-Path $OutDir "autolang_cabi.dll"
Copy-Item -Force (Join-Path $BuildDir "autolang_cabi.dll") $DllPath

Write-Host "=== Checking DLL dependencies ==="
$deps = & objdump -p $DllPath 2>$null | Select-String "DLL Name:"
$deps | ForEach-Object { Write-Host $_.Line.Trim() }
$badDeps = $deps | Where-Object { $_.Line -match "(libstdc\+\+|libgcc_s|libwinpthread)" }
if ($badDeps) {
  throw "autolang_cabi.dll has non-static MinGW runtime dependencies: $($badDeps -join ', ')"
}
Write-Host "OK: No dynamic MinGW C++/pthread runtime dependencies found."

if (-not $SkipTests) {
  Write-Host "=== Running Go tests ==="
  Push-Location (Join-Path $RepoRoot "release\golang\autolang")
  try {
    $env:CGO_ENABLED = "1"
    go test -v ./...
    if ($LASTEXITCODE -ne 0) {
      throw "Go tests failed."
    }
  } finally {
    Pop-Location
  }
}

Write-Host "Done. Embedded Windows DLL staged at: $DllPath"
