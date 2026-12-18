# win-htop

Real-time Windows system performance monitor built with [`vercel-labs/tui`](https://github.com/vercel-labs/tui) and compiled to a ~2 MB native Windows executable with `scriptc`, styled after the [`tui-sdk.dev`](https://tui-sdk.dev/) Dashboard.

## Features

- **Vercel/Linear dark observability aesthetic**: Pure `#000000` canvas, `#0a0a0a` cut-corner borderless panels, half-block (`▀`) 2× pixel framebuffer with 4×4 Bayer ordered dithering, eighth-cell (`▁▂▃▄▅▆▇█`) anti-aliased area curves, 3×5 pixel KPI digits, 1px gradient bars, live animated Network I/O comet strip, and interactive mouse crosshair + floating tooltip.
- **All 12 live Windows telemetry metrics** (embedded directly in `dist\win-htop.exe` via zero-dependency Win32 C FFI — no external sidecar required):
  1. **CPU usage**: Overall % + per-logical-core % (`NtQuerySystemInformation`), model, P/E topology, live Turbo MHz.
  2. **GPU usage (Multi-GPU `GPU 0` / `GPU 1`)**: Core utilization % + GPU model name for all hardware adapters (`nvml.dll` for NVIDIA; `DXGI + PDH` for Intel Iris Xe/UHD/Arc and AMD Radeon, including dual-GPU Optimus laptops with integrated + discrete GPUs). Press `v` to cycle the active GPU on multi-GPU systems.
  3. **CPU temperature**: 5-tier sensor chain (**Tier 0: direct Intel DTS / AMD Ryzen Tctl via official Microsoft-signed [PawnIO](https://pawnio.eu/)** — zero background apps required when PawnIO is installed → Tier 1: HWiNFO / CoreTemp / Afterburner / AIDA64 shared memory → Tier 2: LibreHardwareMonitor / OpenHardwareMonitor HTTP → Tier 3: PDH ACPI with static-stub detection → honest `N/A`, never faking a frozen BIOS dummy reading).
  4. **GPU temperature**: Live °C (+ power draw W and fan %) via NVML / vendor fallback.
  5. **VRAM usage**: Used / Total GiB & MiB.
  6. **RAM / Memory**: Used / Available / Total GiB, Commit Charge, Swap/Pagefile, Cache.
  7. **Network I/O**: Real-time RX ↓ and TX ↑ speeds (bytes/sec), link speed, interface name, cumulative totals (filters out proxy TUN adapters like Clash/FlClash and virtual switches).
  8. **Hostname**
  9. **Local time** (live `HH:MM:SS` + date + UTC offset)
  10. **Boot time & Uptime** (`Boot HH:MM:SS · Up Xh YYm`)
  11. **Intranet IPv4** (prefers physical LAN IP over TUN/vEthernet)
  12. **Interactive htop Process Table**: PID, Name, State (`R`/`S`/`T`), CPU% with inline gradient bar, Memory (MiB + %), Threads — with live sorting, filtering, mouse click/scroll, and confirmed termination.
- **3 Views**: `Overview` (`1`), `Processes` (`2`), and `Cores & GPU` (`3`), responsive from compact `80×24` up to ultrawide terminals with full CJK/Unicode display-width handling.
- **Single Self-Contained Executable**: Copy `dist\win-htop.exe` (~2.2 MB) alone to any Windows 10/11 x64 PC or laptop — zero Node.js, zero sidecar binaries, zero runtime dependencies. Also runs directly under Node.js 24+ (`node src/index.ts`).

## Quick Start

### Run the compiled native binary (recommended)

Open **Windows Terminal** (recommended for truecolor + mouse support) and run:

```powershell
.\dist\win-htop.exe
```

`dist\win-htop.exe` is a **single self-contained ~2.2 MB native Windows executable** with the Win32 telemetry collector embedded directly inside it — copy `win-htop.exe` alone to any Windows 10/11 x64 PC or laptop and run it directly. No `win-metricsd.exe` sidecar or runtime installation is required.

**Double-clicking `dist\win-htop.exe` in Windows Explorer**: When launched standalone in a legacy `conhost.exe` window (rather than an existing terminal/shell), `win-htop.exe` automatically relaunches into **PowerShell 7 (`pwsh.exe`)** inside **Windows Terminal (`wt.exe`)** (or standalone `pwsh.exe` if `wt.exe` is unavailable; if neither is installed, it continues running in-place). Set `WIN_HTOP_NO_RELAUNCH=1` or pass `--no-relaunch` to disable auto-relaunch.

### Run directly with Node.js 24+

```powershell
node src/index.ts
```

## Keybindings & Mouse

| Input | Action |
| --- | --- |
| `1` / `2` / `3` or `Tab` / `Shift+Tab` | Switch views (`Overview`, `Processes`, `Cores & GPU`) |
| Click header tab pills | Switch views |
| `↑` / `↓` or `k` / `j` / `PgUp` / `PgDn` / `Home` / `End` | Select process row |
| Click / scroll wheel on process list | Select / scroll processes |
| Hover over main chart / core heatmap | Move interactive crosshair & tooltip / inspect core % |
| `s` / `S` | Cycle sort column (`CPU`, `MEM`, `PID`, `NAME`) / flip sort direction |
| `c` / `m` / `p` / `n` | Sort directly by CPU / Memory / PID / Name |
| `/` | Filter processes by name or PID (`Enter` apply, `Esc` clear) |
| `x` or `F9` | Terminate selected process (prompts `[y/N]` confirmation) |
| `v` | Cycle active GPU (`GPU 0` / `GPU 1`) on multi-GPU laptops & desktops |
| `g` or click `GitHub ↗` pill | Open the GitHub repository (`github.com/wuanshixue/win-htop`) in default browser |
| `Space` | Pause / resume live telemetry updates |
| `q` or `Ctrl+C` | Quit cleanly |

## Note on CPU Temperature on Desktop Windows

Windows does not expose Intel/AMD CPU package digital thermal sensors (MSR `IA32_THERM_STATUS`) to standard user-mode APIs without a kernel sensor driver. Many desktop motherboards expose a hardcoded static ACPI thermal zone dummy value (e.g., `27.85°C` / `3010 dK`) that never changes under load.

`win-htop` detects static ACPI stubs and displays `Temp N/A` instead of a misleading constant. For live per-second CPU die temperatures on desktop Windows, `win-htop` supports:

- **Direct hardware sensor via [PawnIO](https://pawnio.eu/) (recommended, zero background apps)**: Install the official Microsoft-signed open-source PawnIO driver (`winget install namazso.PawnIO`). `win-htop` automatically detects `PawnIOLib.dll` and reads real Intel DTS (`IA32_PACKAGE_THERM_STATUS`) and AMD Family 17h–1Ah Tctl temperatures directly in `< 0.1 ms` with zero WinRing0 dependency.
- **Background sensor apps** (no PawnIO required if already running with shared memory / web server enabled):
  - **HWiNFO64** (Sensors-only mode with *Shared Memory Support* enabled)
  - **Core Temp**
  - **MSI Afterburner** or **AIDA64**
  - **LibreHardwareMonitor** / **OpenHardwareMonitor** (with Remote Web Server on port `8085`)

### Third-Party Notices

- **`namazso/PawnIO.Modules` (`v0.2.12`)**: Signed `IntelMSR.bin` and `AMDFamily17.bin` modules embedded in `native/pawnio_modules.h` and `collector/pawnio_modules.go` are Copyright (C) 2025 namazso and licensed under **LGPL-2.1-or-later** ([release v0.2.12](https://github.com/namazso/PawnIO.Modules/releases/tag/0.2.12)).

## Rebuilding from Source

### Prerequisites

- **Node.js >= 24**
- **Go >= 1.22** (to rebuild `dist\win-metricsd.exe`)
- **Zig** on `PATH` (or passed via `-ZigDir`, required by `scriptc` to link native Windows `.exe` binaries)

### Commands

```powershell
npm.cmd install
node node_modules/scriptc/scripts/install-native.mjs   # if npm 12 blocked postinstall

# Run headless UI + parser tests
node --test test/ui.test.ts

# Check 100% static scriptc coverage
.\node_modules\.bin\tui.cmd check src/index.ts

# Single-file native build (Win32 console + embedded telemetry FFI -> dist\win-htop.exe)
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1
# Or with a portable Zig folder:
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -ZigDir C:\path\to\zig
# Optional: also build dist\win-metricsd.exe for `node src/index.ts` dev mode:
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -WithCollector
```

## Project Layout

- `src/index.ts` — Pure TypeScript entry point (Node.js 24+ & `tui check`)
- `src/native-entry.ts` — Native entry point with Win32 VT console + embedded native telemetry FFI
- `src/app.ts` — Main app loop, header/footer, keybindings, mouse handling
- `src/pixel.ts` — Half-block pixel framebuffer, Bayer dithering, eighth-cell curves, 3×5 pixel digits, 1px bars
- `src/views/` — `overview.ts`, `processes.ts`, `cores-gpu.ts`
- `src/procs.ts` — Process filtering, sorting, rendering, hit-testing
- `src/collector.ts` — Pluggable native FFI / sidecar NDJSON telemetry client + `node:os` fallback
- `src/win-tty.ts` — Windows resize-polling `TerminalOutput` wrapper
- `native/win_console.c`, `native/win_metrics.c`, `native/ffi.json` — Minimal Win32 FFI helpers for native VT input/output, Explorer relaunch, and embedded system telemetry
- `collector/` — Optional Go telemetry sidecar (`dist\win-metricsd.exe`) for `node src/index.ts` dev mode
- `test/ui.test.ts` — Headless `createTestApp` & parser unit tests
