param(
  [string]$ZigDir = "",
  [switch]$WithCollector,
  [switch]$SkipCollector,
  [switch]$SkipFfi
)

$ErrorActionPreference = "Stop"
$Root = Resolve-Path (Join-Path $PSScriptRoot "..")
Set-Location $Root

# 1. Ensure Zig is available on PATH (required by scriptc on Windows to link native PE binaries)
if ($ZigDir -ne "") {
  if (-not (Test-Path (Join-Path $ZigDir "zig.exe"))) {
    throw "zig.exe not found in -ZigDir '$ZigDir'"
  }
  $env:PATH = "$ZigDir;$env:PATH"
} elseif (-not (Get-Command zig -ErrorAction SilentlyContinue)) {
  throw "zig is required on PATH to link native Windows executables with scriptc. Install Zig (https://ziglang.org/download/) or pass -ZigDir <path>."
}

New-Item -ItemType Directory -Force -Path (Join-Path $Root "dist") | Out-Null

# 2. Optionally build Go telemetry collector sidecar (only needed for `node src/index.ts` dev mode)
if ($WithCollector -and -not $SkipCollector -and (Test-Path (Join-Path $Root "collector\go.mod"))) {
  if (Get-Command go -ErrorAction SilentlyContinue) {
    Write-Host "[1/4] Building dist\win-metricsd.exe (Go CGO_ENABLED=0)..." -ForegroundColor Cyan
    Push-Location (Join-Path $Root "collector")
    try {
      $env:CGO_ENABLED = "0"
      & go build -buildvcs=false -ldflags="-s -w" -o "..\dist\win-metricsd.exe" .
      if ($LASTEXITCODE -ne 0) { throw "go build failed with exit code $LASTEXITCODE" }
    } finally {
      Pop-Location
    }
  } else {
    Write-Warning "Go not found on PATH; skipping collector build."
  }
}

# 3. Ensure scriptc native compiler binary is materialized (npm 12 may block postinstall)
$scriptcExe = Join-Path $Root "node_modules\scriptc\bin\scriptc.exe"
if (-not (Test-Path $scriptcExe) -or (Get-Item $scriptcExe).Length -le 4096) {
  Write-Host "[2/4] Materializing scriptc native binary..." -ForegroundColor Cyan
  & node (Join-Path $Root "node_modules\scriptc\scripts\install-native.mjs")
  if ($LASTEXITCODE -ne 0) { throw "scriptc install-native.mjs failed" }
}

# 4. Run static coverage check on pure TypeScript entry
Write-Host "[3/4] Checking static coverage (tui check src/index.ts)..." -ForegroundColor Cyan
& (Join-Path $Root "node_modules\.bin\tui.cmd") check src/index.ts
if ($LASTEXITCODE -ne 0) { throw "tui check failed" }

# 5. Compile native Win32 console + embedded telemetry FFI helpers and build dist\win-htop.exe
if (-not $SkipFfi) {
  Write-Host "[4/4] Building native Win32 FFI helpers (console + metrics) and dist\win-htop.exe..." -ForegroundColor Cyan
  & zig cc -target x86_64-windows-gnu -O2 -c native/win_console.c -o native/win_console.o
  if ($LASTEXITCODE -ne 0) { throw "zig cc failed for native/win_console.c" }
  & zig ar rcs native/libwin_console.a native/win_console.o
  if ($LASTEXITCODE -ne 0) { throw "zig ar failed for native/libwin_console.a" }

  & zig cc -target x86_64-windows-gnu -O2 -c native/win_metrics.c -o native/win_metrics.o
  if ($LASTEXITCODE -ne 0) { throw "zig cc failed for native/win_metrics.c" }
  & zig ar rcs native/libwin_metrics.a native/win_metrics.o
  if ($LASTEXITCODE -ne 0) { throw "zig ar failed for native/libwin_metrics.a" }

  & $scriptcExe build src/native-entry.ts --ffi native/ffi.json -o dist/win-htop.exe --no-keep-llvm --optimization release --strip --define 'process.env.NODE_ENV=\"production\"'
} else {
  Write-Host "[4/4] Building dist\win-htop.exe (pure TS, no FFI)..." -ForegroundColor Cyan
  & $scriptcExe build src/index.ts -o dist/win-htop.exe --no-keep-llvm --optimization release --strip --define 'process.env.NODE_ENV=\"production\"'
}
if ($LASTEXITCODE -ne 0) { throw "scriptc build failed with exit code $LASTEXITCODE" }

Write-Host "`nBuild succeeded:" -ForegroundColor Green
Get-Item (Join-Path $Root "dist\*.exe") -ErrorAction SilentlyContinue |
  Select-Object Name, Length, @{Name="MiB";Expression={[math]::Round($_.Length / 1MB, 2)}} |
  Format-Table -AutoSize
