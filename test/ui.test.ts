import assert from "node:assert/strict"
import { test } from "node:test"
import { createTestApp } from "tui"
import { createDashboardController } from "../src/app.ts"
import {
  findCollectorBinary,
  type NativeMetricsProvider,
  parseSnapshotLine,
  startCollector,
} from "../src/collector.ts"
import { formatBytes, formatRate, formatUptime, padEndWidth, padStartWidth } from "../src/format.ts"
import { filterAndSortProcs } from "../src/procs.ts"
import type { MetricsSnapshot } from "../src/types.ts"

function sampleSnapshot(cpuTempC: number | null = null): MetricsSnapshot {
  return {
    v: 1,
    ts_ms: 1797492376123,
    local_time: "2026-12-17 15:26:16",
    tz_label: "UTC+08:00",
    hostname: "DESKTOP-7KPVDI6",
    boot_time: "2026-12-17 08:58:34",
    uptime_sec: 23261.8,
    ip: { ipv4: "192.168.112.159", iface: "以太网", gateway: "192.168.112.1" },
    cpu: {
      model: "Intel(R) Core(TM) i5-14490F",
      physical_cores: 10,
      p_cores: 6,
      e_cores: 4,
      logical_cores: 16,
      usage_pct: 18.4,
      freq_mhz: 3466,
      cores_pct: [12.5, 45.2, 8.1, 0.0, 22.4, 71.0, 15.0, 4.2, 88.5, 10.1, 3.0, 1.5, 9.0, 2.0, 6.5, 0.5],
      temp_c: cpuTempC,
      temp_source: cpuTempC === null ? "acpi-stub" : "hwinfo",
      temp_note:
        cpuTempC === null ? "ACPI static (run HWiNFO/LHM for live CPU temp)" : "",
    },
    gpu: {
      available: true,
      name: "NVIDIA GeForce RTX 3050",
      vendor: "nvidia",
      source: "nvml",
      usage_pct: 27.0,
      temp_c: 31.0,
      vram_used_mb: 2150.4,
      vram_total_mb: 6144.0,
      power_w: 8.2,
      fan_pct: 34.0,
    },
    gpus: [
      {
        index: 0,
        name: "NVIDIA GeForce RTX 3050",
        vendor: "nvidia",
        kind: "discrete",
        source: "nvml",
        usage_pct: 27.0,
        temp_c: 31.0,
        vram_used_mb: 2150.4,
        vram_total_mb: 6144.0,
        shared_vram: false,
        power_w: 8.2,
        fan_pct: 34.0,
      },
    ],
    mem: {
      used_mb: 10844.6,
      avail_mb: 5352.8,
      total_mb: 16197.4,
      pct: 66.9,
      commit_used_mb: 16759.9,
      commit_limit_mb: 20263.1,
      swap_used_mb: 1200.0,
      swap_total_mb: 4065.7,
      cache_mb: 5017.8,
      proc_count: 277,
      thread_count: 4962,
      handle_count: 136847,
    },
    net: {
      iface: "以太网",
      link_mbps: 1000,
      rx_bps: 29984.6,
      tx_bps: 2048.0,
      rx_total_bytes: 123456789,
      tx_total_bytes: 98765432,
    },
    procs: [
      { pid: 17608, name: "firefox.exe", cpu_pct: 12.5, mem_mb: 820.5, priv_mb: 610.2, mem_pct: 5.1, threads: 42, state: "R" },
      { pid: 4412, name: "Code.exe", cpu_pct: 4.2, mem_mb: 1420.0, priv_mb: 1100.0, mem_pct: 8.8, threads: 31, state: "S" },
      { pid: 992, name: "node.exe", cpu_pct: 1.1, mem_mb: 185.0, priv_mb: 120.4, mem_pct: 1.1, threads: 11, state: "S" },
    ],
    collect_ms: 3.4,
  }
}

test("format helpers and CJK width alignment", () => {
  assert.equal(formatUptime(23261), "6h 27m")
  assert.equal(formatUptime(90061), "1d 1h 01m")
  assert.equal(formatRate(29984.6), "29.3K")
  assert.equal(formatBytes(1024 * 1024 * 2), "2.0 MiB")
  assert.equal(padEndWidth("以太网", 8), "以太网  ")
  assert.equal(padStartWidth("以太网", 8), "  以太网")
})

test("parseSnapshotLine validates locked schema and nullable fields", () => {
  const snap = sampleSnapshot(null)
  const parsed = parseSnapshotLine(JSON.stringify(snap))
  assert.ok(parsed)
  assert.equal(parsed.hostname, "DESKTOP-7KPVDI6")
  assert.equal(parsed.cpu.temp_c, null)
  assert.equal(parsed.ip.iface, "以太网")
  assert.equal(parsed.gpu.temp_c, 31)
  assert.equal(parseSnapshotLine("not json"), null)
  assert.equal(parseSnapshotLine('{"v":2}'), null)
  assert.equal(parseSnapshotLine('{"v":1}'), null)
  assert.equal(parseSnapshotLine('{"v":1,"ip":{},"cpu":{}}'), null)
})

test("WIN_HTOP_COLLECTOR override does not fall through when path is missing", () => {
  const prev = process.env.WIN_HTOP_COLLECTOR
  try {
    process.env.WIN_HTOP_COLLECTOR = "C:\\nonexistent\\definitely-missing-collector.exe"
    assert.equal(findCollectorBinary(), null)
  } finally {
    if (prev === undefined) {
      delete process.env.WIN_HTOP_COLLECTOR
    } else {
      process.env.WIN_HTOP_COLLECTOR = prev
    }
  }
})

test("process sorting and filtering", () => {
  const procs = sampleSnapshot().procs
  assert.equal(filterAndSortProcs(procs, "", "cpu", false)[0]?.name, "firefox.exe")
  assert.equal(filterAndSortProcs(procs, "", "mem", false)[0]?.name, "Code.exe")
  assert.equal(filterAndSortProcs(procs, "", "pid", true)[0]?.pid, 992)
  const filtered = filterAndSortProcs(procs, "code", "cpu", false)
  assert.equal(filtered.length, 1)
  assert.equal(filtered[0]?.name, "Code.exe")
})

test("Overview renders all 12 metrics cleanly at 160x45 (wide)", () => {
  const snap = sampleSnapshot(null)
  const controller = createDashboardController({ initialSnapshot: snap })
  controller.ingestSnapshot(snap, "live")
  const app = createTestApp({
    columns: 160,
    rows: 45,
    colors: "truecolor",
    view: controller.view,
    keys: controller.onKey,
  })
  const screen = app.screen().join("\n")
  assert.match(screen, /win-htop/)
  assert.match(screen, /DESKTOP-7KPVDI6/)
  assert.match(screen, /192\.168\.112\.159/)
  assert.match(screen, /以太网/)
  assert.match(screen, /15:26:16/)
  assert.match(screen, /Boot 08:58:34/)
  assert.match(screen, /Up 6h 27m/)
  assert.match(screen, /CPU & GPU utilization/)
  assert.match(screen, /CPU cores/)
  assert.match(screen, /Resources & thermals/)
  assert.match(screen, /Processes/)
  assert.match(screen, /firefox\.exe/)
  assert.match(screen, /31°C/)
  assert.match(screen, /Temp N\/A/)
  // Never fake a bogus 27.9°C ACPI reading
  assert.doesNotMatch(screen, /27\.9°C/)
})

test("Overview renders cleanly at compact 80x24 with all essential metrics visible", () => {
  const snap = sampleSnapshot(54)
  const controller = createDashboardController({ initialSnapshot: snap })
  controller.ingestSnapshot(snap, "live")
  const app = createTestApp({
    columns: 80,
    rows: 24,
    colors: "truecolor",
    view: controller.view,
    keys: controller.onKey,
  })
  const screen = app.screen().join("\n")
  assert.match(screen, /DESKTOP-7KPVDI6/)
  assert.match(screen, /192\.168\.112\.159/)
  assert.match(screen, /15:26:16/)
  assert.match(screen, /Boot 08:58:34/)
  assert.match(screen, /54°C/)
  assert.match(screen, /31°C/)
  assert.match(screen, /VRAM/)
  assert.match(screen, /NET ↓/)
})

test("Tab navigation, process filter, sort, pause, and kill confirmation", () => {
  let killedPid = -1
  const snap = sampleSnapshot(52)
  const controller = createDashboardController({
    initialSnapshot: snap,
    onKillPid: (pid, done) => {
      killedPid = pid
      done(true, `Terminated PID ${pid}`)
    },
  })
  controller.ingestSnapshot(snap, "live")
  const app = createTestApp({
    columns: 120,
    rows: 32,
    colors: "truecolor",
    view: controller.view,
    keys: controller.onKey,
  })

  // Switch to Processes tab via '2'
  app.press("2")
  assert.equal(controller.getTab(), "processes")
  assert.match(app.screen().join("\n"), /Processes · 277 total/)

  // Filter for "node"
  app.press("/")
  app.type("node")
  app.press("enter")
  const filteredScreen = app.screen().join("\n")
  assert.match(filteredScreen, /node\.exe/)
  assert.doesNotMatch(filteredScreen, /firefox\.exe/)

  // Kill confirmation flow
  app.press("x")
  assert.match(app.screen().join("\n"), /Terminate PID 992/)
  app.press("y")
  assert.equal(killedPid, 992)

  // Clear filter with Escape and switch to Cores & GPU tab via '3'
  app.press("escape")
  app.press("3")
  assert.equal(controller.getTab(), "cores")
  const coresScreen = app.screen().join("\n")
  assert.match(coresScreen, /CPU Cores/)
  assert.match(coresScreen, /GPU Hardware/)
  assert.match(coresScreen, /Host & Network/)
  assert.match(coresScreen, /NVIDIA GeForce RTX 3050/)
  assert.match(coresScreen, /192\.168\.112\.159/)

  // Pause via Space
  app.press("space")
  assert.match(app.screen().join("\n"), /Paused/)
})

test("Tab 3 (Cores & GPU) shows GPU and Host/Network data at compact 80x24", () => {
  const snap = sampleSnapshot(null)
  const controller = createDashboardController({ initialSnapshot: snap })
  controller.ingestSnapshot(snap, "live")
  controller.setTab("cores")
  const app = createTestApp({
    columns: 80,
    rows: 24,
    colors: "truecolor",
    view: controller.view,
    keys: controller.onKey,
  })
  const screen = app.screen().join("\n")
  assert.match(screen, /GPU Hardware/)
  assert.match(screen, /RTX 3050/)
  assert.match(screen, /VRAM/)
  assert.match(screen, /31°C/)
  assert.match(screen, /Host & Network/)
  assert.match(screen, /DESKTOP-7KPVDI6/)
  assert.match(screen, /192\.168\.112\.159/)
  assert.match(screen, /6h 27m/)
})

test("Process sort arrows update dynamically across all 4 columns and asc/desc", () => {
  const snap = sampleSnapshot(null)
  const controller = createDashboardController({ initialSnapshot: snap })
  controller.ingestSnapshot(snap, "live")
  controller.setTab("processes")
  const app = createTestApp({
    columns: 120,
    rows: 28,
    colors: "truecolor",
    view: controller.view,
    keys: controller.onKey,
  })
  assert.match(app.screen().join("\n"), /CPU%▼/)
  app.press("c")
  assert.match(app.screen().join("\n"), /CPU%▲/)
  app.press("m")
  assert.match(app.screen().join("\n"), /MEM▼/)
  app.press("p")
  assert.match(app.screen().join("\n"), /PID▲/)
  app.press("n")
  assert.match(app.screen().join("\n"), /NAME▲/)
})

test("Chart at 0% utilization keeps live dot above X-axis timestamps", () => {
  const snap = sampleSnapshot(null)
  snap.cpu.usage_pct = 0
  snap.gpu.usage_pct = 0
  const controller = createDashboardController({ initialSnapshot: snap })
  controller.ingestSnapshot(snap, "live")
  const app = createTestApp({
    columns: 140,
    rows: 36,
    colors: "truecolor",
    view: controller.view,
    keys: controller.onKey,
  })
  const lines = app.screen()
  // Find X-axis row with HH:MM:SS timestamps and confirm no ● dot sits on that row in the chart area
  const axisLine = lines.find((l) => /\d{2}:\d{2}:\d{2}/.test(l) && !l.includes("win-htop"))
  assert.ok(axisLine, "expected X-axis timestamp row")
  const chartPart = axisLine.slice(0, 82)
  assert.doesNotMatch(chartPart, /●/)
})

test("startCollector uses NativeMetricsProvider when WIN_HTOP_COLLECTOR is unset", async () => {
  const prev = process.env.WIN_HTOP_COLLECTOR
  delete process.env.WIN_HTOP_COLLECTOR
  const sample = sampleSnapshot(55)
  let started = false
  let stopped = false
  let delivered = false
  const provider: NativeMetricsProvider = {
    start() {
      started = true
      return true
    },
    stop() {
      stopped = true
    },
    pollSnapshotJson() {
      if (delivered) return null
      delivered = true
      return JSON.stringify(sample)
    },
  }
  const gotSnapshots: MetricsSnapshot[] = []
  const statuses: string[] = []
  const client = startCollector(
    {
      onSnapshot(snap) {
        gotSnapshots.push(snap)
      },
      onStatus(status) {
        statuses.push(status)
      },
    },
    1000,
    provider,
  )
  try {
    await new Promise((r) => setTimeout(r, 120))
    assert.equal(started, true)
    assert.equal(client.binaryPath(), "embedded")
    assert.equal(client.status(), "live")
    assert.ok(gotSnapshots.length >= 1)
    assert.equal(gotSnapshots[0]?.hostname, sample.hostname)
    assert.ok(statuses.includes("live"))
  } finally {
    client.stop()
    assert.equal(stopped, true)
    if (prev === undefined) delete process.env.WIN_HTOP_COLLECTOR
    else process.env.WIN_HTOP_COLLECTOR = prev
  }
})

test("Fallback status renders clear diagnostic hint in footer", () => {
  const snap = sampleSnapshot(null)
  const controller = createDashboardController({ initialSnapshot: snap })
  controller.setStatus("fallback", "win-metricsd.exe not found (keep beside win-htop.exe)")
  const app = createTestApp({
    columns: 120,
    rows: 28,
    colors: "truecolor",
    view: controller.view,
    keys: controller.onKey,
  })
  const screen = app.screen().join("\n")
  assert.match(screen, /Fallback/)
  assert.match(screen, /Fallback mode: win-metricsd\.exe not found/)
})

test("Top-left GitHub button renders cleanly at 160x45 and 80x24 and opens repo on click or g", () => {
  const snap = sampleSnapshot(55)
  let openCount = 0
  const controller = createDashboardController({
    initialSnapshot: snap,
    openRepoUrl: () => {
      openCount++
      return true
    },
  })
  controller.ingestSnapshot(snap, "live")

  // Wide 160x45: full " GitHub ↗ " pill, tabs and clock remain visible
  const wide = createTestApp({
    columns: 160,
    rows: 45,
    colors: "truecolor",
    view: controller.view,
    keys: controller.onKey,
  })
  const wideRow0 = wide.screen()[0] ?? ""
  assert.match(wideRow0, /win-htop\s+GitHub ↗/)
  assert.match(wideRow0, /Overview/)
  assert.match(wideRow0, /15:26:16/)

  // Click inside the GitHub pill hitbox (x=12, y=0)
  const clicked = controller.onKey({
    name: "mouse",
    text: "",
    ctrl: false,
    alt: false,
    shift: false,
    alone: false,
    mouse: { x: 12, y: 0, button: "left", action: "press" },
  })
  assert.equal(clicked, true)
  assert.equal(openCount, 1)

  // Press 'g' shortcut -> opens repo and shows feedback toast
  wide.press("g")
  assert.equal(openCount, 2)
  assert.match(wide.screen().join("\n"), /Opened github\.com\/wuanshixue\/win-htop/)

  // Compact 80x24: compact " GH ↗ " pill does not crowd out tabs or clock
  const compact = createTestApp({
    columns: 80,
    rows: 24,
    colors: "truecolor",
    view: controller.view,
    keys: controller.onKey,
  })
  const compactRow0 = compact.screen()[0] ?? ""
  assert.match(compactRow0, /win-htop\s+GH ↗/)
  assert.match(compactRow0, /1:Ov/)
  assert.match(compactRow0, /15:26:16/)
})

test("Dual-GPU laptop renders GPU 0 + GPU 1 across 160x45 and 80x24 and cycles with v", () => {
  const snap = sampleSnapshot(48)
  snap.gpus = [
    {
      index: 0,
      name: "Intel(R) Iris(R) Xe Graphics",
      vendor: "intel",
      kind: "integrated",
      source: "dxgi+pdh",
      usage_pct: 18.2,
      temp_c: null,
      vram_used_mb: 1240.5,
      vram_total_mb: 8192.0,
      shared_vram: true,
      power_w: null,
      fan_pct: null,
    },
    {
      index: 1,
      name: "NVIDIA GeForce RTX 4060 Laptop GPU",
      vendor: "nvidia",
      kind: "discrete",
      source: "nvml",
      usage_pct: 42.0,
      temp_c: 38.0,
      vram_used_mb: 2048.0,
      vram_total_mb: 8188.0,
      shared_vram: false,
      power_w: 15.2,
      fan_pct: 25.0,
    },
  ]

  // Verify backward-compatible parseSnapshotLine synthesizes gpus[] when omitted
  const legacyObj = JSON.parse(JSON.stringify(snap))
  delete legacyObj.gpus
  const legacyParsed = parseSnapshotLine(JSON.stringify(legacyObj))
  assert.ok(legacyParsed)
  assert.equal(legacyParsed.gpus.length, 1)
  assert.equal(legacyParsed.gpus[0]?.name, "NVIDIA GeForce RTX 3050")

  const controller = createDashboardController({ initialSnapshot: snap })
  controller.ingestSnapshot(snap, "live")

  // Wide 160x45 Overview: shows GPU 0 iGPU KPI, G0/G1 summary, sidebar GPU 0 & GPU 1, footer v gpu
  const wide = createTestApp({
    columns: 160,
    rows: 45,
    colors: "truecolor",
    view: controller.view,
    keys: controller.onKey,
  })
  const wideOverview = wide.screen().join("\n")
  assert.match(wideOverview, /GPU 0/)
  assert.match(wideOverview, /iGPU/)
  assert.match(wideOverview, /G0 18% · G1 42%/)
  assert.match(wideOverview, /GPU 1/)
  assert.match(wideOverview, /v gpu/)

  // Press 'v' -> cycles to GPU 1 dGPU and updates KPI card + chart legend + toast
  wide.press("v")
  const afterV = wide.screen().join("\n")
  assert.match(afterV, /GPU 1.dGPU/)
  assert.match(afterV, /Selected GPU 1/)
  assert.match(afterV, /●.GPU 1/)

  // Wide Tab 3 (Cores & GPU): shows both GPU 0 (shared) and GPU 1 (thermal/power)
  wide.press("3")
  const wideCores = wide.screen().join("\n")
  assert.match(wideCores, /2 GPUs · v cycle/)
  assert.match(wideCores, /GPU 0 · iGPU/)
  assert.match(wideCores, /GPU 1 · dGPU/)
  assert.match(wideCores, /shared/)
  assert.match(wideCores, /38°C/)

  // Compact 80x24 Overview & Tab 3: renders both GPUs cleanly without overflow
  controller.setTab("overview")
  const compact = createTestApp({
    columns: 80,
    rows: 24,
    colors: "truecolor",
    view: controller.view,
    keys: controller.onKey,
  })
  const compactOv = compact.screen().join("\n")
  assert.match(compactOv, /G0 18% · G1 42%/)

  compact.press("3")
  const compactCores = compact.screen().join("\n")
  assert.match(compactCores, /GPU 0 · iGPU/)
  assert.match(compactCores, /GPU 1 · dGPU/)
})
