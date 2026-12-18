import { type ChildProcess, spawn } from "node:child_process"
import { existsSync } from "node:fs"
import { cpus, freemem, hostname, networkInterfaces, totalmem, uptime } from "node:os"
import { dirname, join, resolve } from "node:path"
import { formatLocalDateTime, formatTzLabel } from "./format.ts"
import { clamp, type CollectorStatus, type GpuDevice, type MetricsSnapshot } from "./types.ts"

interface CpuTickPair {
  idle: number
  total: number
}

function readCpuTicks(): CpuTickPair[] {
  const list = cpus()
  const out: CpuTickPair[] = []
  for (let i = 0; i < list.length; i++) {
    const t = list[i]?.times
    if (!t) {
      out.push({ idle: 0, total: 0 })
      continue
    }
    const idle = t.idle
    const total = t.user + t.nice + t.sys + t.idle + t.irq
    out.push({ idle, total })
  }
  return out
}

function pickLocalIpv4(): { ipv4: string; iface: string } {
  const map = networkInterfaces()
  let bestScore = -1000
  let bestIp = "127.0.0.1"
  let bestIface = "lo"
  const names = Object.keys(map)
  for (let i = 0; i < names.length; i++) {
    const name = names[i] ?? ""
    const entries = map[name]
    if (!entries) continue
    const lower = name.toLowerCase()
    const isVirtual =
      lower.includes("vethernet") ||
      lower.includes("wsl") ||
      lower.includes("clash") ||
      lower.includes("mihomo") ||
      lower.includes("tun") ||
      lower.includes("tap") ||
      lower.includes("tailscale") ||
      lower.includes("zerotier") ||
      lower.includes("vmware") ||
      lower.includes("virtualbox") ||
      lower.includes("loopback")
    for (let j = 0; j < entries.length; j++) {
      const e = entries[j]
      if (!e || e.family !== "IPv4" || e.internal) continue
      const addr = e.address
      if (addr.startsWith("169.254.") || addr.startsWith("127.")) continue
      let score = 0
      if (addr.startsWith("198.18.") || addr.startsWith("198.19.")) {
        score -= 100
      } else if (
        addr.startsWith("192.168.") ||
        addr.startsWith("10.") ||
        addr.startsWith("172.")
      ) {
        score += 40
      } else {
        score += 20
      }
      if (isVirtual) score -= 60
      else score += 30
      if (score > bestScore) {
        bestScore = score
        bestIp = addr
        bestIface = name
      }
    }
  }
  return { ipv4: bestIp, iface: bestIface }
}

export function createInitialSnapshot(note = "Starting telemetry collector..."): MetricsSnapshot {
  const now = new Date()
  const upSec = Math.max(0, uptime())
  const boot = new Date(now.getTime() - upSec * 1000)
  const cpuList = cpus()
  const model = cpuList[0]?.model ?? "Windows CPU"
  const freq = cpuList[0]?.speed ?? 0
  const logical = Math.max(1, cpuList.length)
  const totalMb = totalmem() / (1024 * 1024)
  const availMb = freemem() / (1024 * 1024)
  const usedMb = Math.max(0, totalMb - availMb)
  const memPct = totalMb > 0 ? clamp((usedMb / totalMb) * 100, 0, 100) : 0
  const ip = pickLocalIpv4()
  const coresPct: number[] = []
  for (let i = 0; i < logical; i++) {
    coresPct.push(0)
  }
  return {
    v: 1,
    ts_ms: now.getTime(),
    local_time: formatLocalDateTime(now),
    tz_label: formatTzLabel(now),
    hostname: hostname() || "WINDOWS",
    boot_time: formatLocalDateTime(boot),
    uptime_sec: upSec,
    ip: { ipv4: ip.ipv4, iface: ip.iface, gateway: "" },
    cpu: {
      model,
      physical_cores: Math.max(1, Math.floor(logical / 2)),
      p_cores: 0,
      e_cores: 0,
      logical_cores: logical,
      usage_pct: 0,
      freq_mhz: freq,
      cores_pct: coresPct,
      temp_c: null,
      temp_source: "starting",
      temp_note: note,
    },
    gpu: {
      available: false,
      name: "Unavailable",
      vendor: "none",
      source: "none",
      usage_pct: null,
      temp_c: null,
      vram_used_mb: null,
      vram_total_mb: null,
      power_w: null,
      fan_pct: null,
    },
    gpus: [],
    mem: {
      used_mb: usedMb,
      avail_mb: availMb,
      total_mb: totalMb,
      pct: memPct,
      commit_used_mb: usedMb,
      commit_limit_mb: totalMb,
      swap_used_mb: 0,
      swap_total_mb: 0,
      cache_mb: 0,
      proc_count: 0,
      thread_count: 0,
      handle_count: 0,
    },
    net: {
      iface: ip.iface,
      link_mbps: 0,
      rx_bps: 0,
      tx_bps: 0,
      rx_total_bytes: 0,
      tx_total_bytes: 0,
    },
    procs: [],
    collect_ms: 0,
  }
}

export function findCollectorBinary(): string | null {
  const envPath = process.env.WIN_HTOP_COLLECTOR
  if (envPath !== undefined && envPath.trim().length > 0) {
    return existsSync(envPath) ? envPath : null
  }
  const besideExe = join(dirname(process.execPath), "win-metricsd.exe")
  if (existsSync(besideExe)) {
    return besideExe
  }
  const cwdDist = join(process.cwd(), "dist", "win-metricsd.exe")
  if (existsSync(cwdDist)) {
    return cwdDist
  }
  const relDist = resolve("dist", "win-metricsd.exe")
  if (existsSync(relDist)) {
    return relDist
  }
  const relLocal = resolve("win-metricsd.exe")
  if (existsSync(relLocal)) {
    return relLocal
  }
  return null
}

function finiteOr(value: number, fallback: number) {
  return Number.isFinite(value) ? value : fallback
}

function nullableFinite(value: number | null): number | null {
  return value !== null && Number.isFinite(value) ? value : null
}

export function parseSnapshotLine(line: string): MetricsSnapshot | null {
  const trimmed = line.trim()
  if (trimmed.length < 2 || trimmed.charCodeAt(0) !== 0x7b) {
    return null
  }
  try {
    const raw = JSON.parse(trimmed) as MetricsSnapshot
    if (
      !raw ||
      raw.v !== 1 ||
      !raw.ip ||
      !raw.cpu ||
      !Array.isArray(raw.cpu.cores_pct) ||
      !raw.gpu ||
      !raw.mem ||
      !raw.net ||
      !Array.isArray(raw.procs)
    ) {
      return null
    }
    const cores: number[] = []
    for (let i = 0; i < raw.cpu.cores_pct.length; i++) {
      cores.push(clamp(raw.cpu.cores_pct[i] ?? 0, 0, 100))
    }
    raw.cpu.cores_pct = cores
    raw.cpu.usage_pct = clamp(raw.cpu.usage_pct, 0, 100)
    raw.cpu.freq_mhz = Math.max(0, finiteOr(raw.cpu.freq_mhz, 0))
    raw.cpu.temp_c = nullableFinite(raw.cpu.temp_c)
    raw.gpu.usage_pct =
      raw.gpu.usage_pct !== null ? clamp(raw.gpu.usage_pct, 0, 100) : null
    raw.gpu.temp_c = nullableFinite(raw.gpu.temp_c)
    raw.gpu.vram_used_mb = nullableFinite(raw.gpu.vram_used_mb)
    raw.gpu.vram_total_mb = nullableFinite(raw.gpu.vram_total_mb)
    raw.gpu.power_w = nullableFinite(raw.gpu.power_w)
    raw.gpu.fan_pct = nullableFinite(raw.gpu.fan_pct)
    const gpus: GpuDevice[] = []
    if (Array.isArray(raw.gpus)) {
      for (let i = 0; i < raw.gpus.length; i++) {
        const g = raw.gpus[i]
        if (!g) continue
        gpus.push({
          index: Number.isFinite(g.index) ? Math.max(0, Math.floor(g.index)) : i,
          name: typeof g.name === "string" && g.name.length > 0 ? g.name : `GPU ${i}`,
          vendor: typeof g.vendor === "string" ? g.vendor : "unknown",
          kind: typeof g.kind === "string" ? g.kind : "discrete",
          source: typeof g.source === "string" ? g.source : "dxgi+pdh",
          usage_pct: g.usage_pct !== null && Number.isFinite(g.usage_pct) ? clamp(g.usage_pct, 0, 100) : null,
          temp_c: nullableFinite(g.temp_c),
          vram_used_mb: nullableFinite(g.vram_used_mb),
          vram_total_mb: nullableFinite(g.vram_total_mb),
          shared_vram: Boolean(g.shared_vram),
          power_w: nullableFinite(g.power_w),
          fan_pct: nullableFinite(g.fan_pct),
        })
      }
    } else if (raw.gpu.available) {
      gpus.push({
        index: 0,
        name: raw.gpu.name,
        vendor: raw.gpu.vendor,
        kind: "discrete",
        source: raw.gpu.source,
        usage_pct: raw.gpu.usage_pct,
        temp_c: raw.gpu.temp_c,
        vram_used_mb: raw.gpu.vram_used_mb,
        vram_total_mb: raw.gpu.vram_total_mb,
        shared_vram: false,
        power_w: raw.gpu.power_w,
        fan_pct: raw.gpu.fan_pct,
      })
    }
    raw.gpus = gpus
    raw.mem.pct = clamp(raw.mem.pct, 0, 100)
    raw.net.rx_bps = Math.max(0, finiteOr(raw.net.rx_bps, 0))
    raw.net.tx_bps = Math.max(0, finiteOr(raw.net.tx_bps, 0))
    raw.uptime_sec = Math.max(0, finiteOr(raw.uptime_sec, 0))
    raw.collect_ms = Math.max(0, finiteOr(raw.collect_ms, 0))
    return raw
  } catch {
    return null
  }
}

export interface CollectorCallbacks {
  onSnapshot: (snapshot: MetricsSnapshot, status: CollectorStatus) => void
  onStatus: (status: CollectorStatus, detail: string) => void
}

export interface NativeMetricsProvider {
  start: (intervalMs: number, maxProcs: number) => boolean
  stop: () => void
  pollSnapshotJson: () => string | null
}

export interface CollectorClient {
  stop: () => void
  status: () => CollectorStatus
  binaryPath: () => string | null
}

export function startCollector(
  callbacks: CollectorCallbacks,
  intervalMs = 1000,
  nativeMetrics?: NativeMetricsProvider,
): CollectorClient {
  let stopped = false
  let currentStatus: CollectorStatus = "starting"
  let child: ChildProcess | null = null
  let binaryPath: string | null = null
  let lineBuffer = ""
  let fallbackTimer: ReturnType<typeof setInterval> | null = null
  let retryTimer: ReturnType<typeof setTimeout> | null = null
  let nativePollTimer: ReturnType<typeof setInterval> | null = null
  let nativeStarted = false
  let prevCpuTicks = readCpuTicks()

  function stopFallback() {
    if (fallbackTimer !== null) {
      clearInterval(fallbackTimer)
      fallbackTimer = null
    }
  }

  function stopNativePoll() {
    if (nativePollTimer !== null) {
      clearInterval(nativePollTimer)
      nativePollTimer = null
    }
  }

  function pollFallback() {
    if (stopped) return
    const nowTicks = readCpuTicks()
    const base = createInitialSnapshot("win-metricsd.exe not running (node:os fallback)")
    base.cpu.temp_source = "fallback"
    let sumBusy = 0
    let sumTotal = 0
    const count = Math.min(nowTicks.length, prevCpuTicks.length)
    const cores: number[] = []
    for (let i = 0; i < nowTicks.length; i++) {
      const cur = nowTicks[i]
      const old = i < count ? prevCpuTicks[i] : cur
      if (!cur || !old) {
        cores.push(0)
        continue
      }
      const dTotal = Math.max(0, cur.total - old.total)
      const dIdle = Math.max(0, cur.idle - old.idle)
      const busy = Math.max(0, dTotal - dIdle)
      sumBusy += busy
      sumTotal += dTotal
      cores.push(dTotal > 0 ? clamp((busy / dTotal) * 100, 0, 100) : 0)
    }
    prevCpuTicks = nowTicks
    base.cpu.cores_pct = cores
    base.cpu.usage_pct = sumTotal > 0 ? clamp((sumBusy / sumTotal) * 100, 0, 100) : 0
    callbacks.onSnapshot(base, "fallback")
  }

  function enterFallback(reason: string) {
    if (stopped) return
    currentStatus = "fallback"
    callbacks.onStatus("fallback", reason)
    if (fallbackTimer === null) {
      prevCpuTicks = readCpuTicks()
      fallbackTimer = setInterval(pollFallback, intervalMs)
    }
    if (retryTimer === null) {
      retryTimer = setTimeout(() => {
        retryTimer = null
        if (!stopped && child === null) {
          launchSidecar()
        }
      }, 5000)
    }
  }

  function launchSidecar() {
    if (stopped) return
    const found = findCollectorBinary()
    binaryPath = found
    if (!found) {
      enterFallback("win-metricsd.exe not found (keep beside win-htop.exe)")
      return
    }
    lineBuffer = ""
    currentStatus = "starting"
    callbacks.onStatus("starting", found)
    const spawned = spawn(found, ["--interval", String(intervalMs), "--procs", "120"], {
      stdio: ["pipe", "pipe", "ignore"],
      windowsHide: true,
    })
    child = spawned
    spawned.stdout?.setEncoding("utf8")
    spawned.stdout?.on("data", (chunk: string) => {
      if (stopped) return
      lineBuffer += chunk
      let nl = lineBuffer.indexOf("\n")
      while (nl >= 0) {
        const line = lineBuffer.slice(0, nl)
        lineBuffer = lineBuffer.slice(nl + 1)
        const snap = parseSnapshotLine(line)
        if (snap) {
          stopFallback()
          if (currentStatus !== "live") {
            currentStatus = "live"
            callbacks.onStatus("live", found)
          }
          callbacks.onSnapshot(snap, "live")
        }
        nl = lineBuffer.indexOf("\n")
      }
      if (lineBuffer.length > 1024 * 1024) {
        lineBuffer = ""
      }
    })
    spawned.on("error", () => {
      if (child === spawned) {
        child = null
      }
      enterFallback("Failed to launch win-metricsd.exe")
    })
    spawned.on("close", () => {
      if (child === spawned) {
        child = null
      }
      if (!stopped) {
        enterFallback("Collector exited; running fallback")
      }
    })
  }

  const envOverride = process.env.WIN_HTOP_COLLECTOR
  const hasEnvOverride = envOverride !== undefined && envOverride.trim().length > 0

  if (nativeMetrics && !hasEnvOverride) {
    binaryPath = "embedded"
    currentStatus = "starting"
    callbacks.onStatus("starting", "embedded")
    if (nativeMetrics.start(intervalMs, 120)) {
      nativeStarted = true
      nativePollTimer = setInterval(() => {
        if (stopped) return
        const line = nativeMetrics.pollSnapshotJson()
        if (!line) return
        const snap = parseSnapshotLine(line)
        if (snap) {
          stopFallback()
          if (currentStatus !== "live") {
            currentStatus = "live"
            callbacks.onStatus("live", "embedded")
          }
          callbacks.onSnapshot(snap, "live")
        }
      }, 50)
    } else {
      enterFallback("Embedded native collector failed to start")
    }
  } else {
    launchSidecar()
  }

  return {
    stop() {
      stopped = true
      stopFallback()
      stopNativePoll()
      if (retryTimer !== null) {
        clearTimeout(retryTimer)
        retryTimer = null
      }
      if (nativeStarted && nativeMetrics) {
        nativeStarted = false
        try {
          nativeMetrics.stop()
        } catch {
          // ignore
        }
      }
      if (child !== null) {
        const active = child
        child = null
        try {
          active.stdin?.end()
        } catch {
          // ignore
        }
        try {
          active.kill()
        } catch {
          // ignore
        }
      }
    },
    status() {
      return currentStatus
    },
    binaryPath() {
      return binaryPath
    },
  }
}

export function killProcessByPid(
  pid: number,
  onDone: (ok: boolean, message: string) => void,
) {
  if (!Number.isFinite(pid) || pid <= 4) {
    onDone(false, `Refusing to terminate protected PID ${pid}`)
    return
  }
  const killer = spawn("taskkill.exe", ["/PID", String(Math.floor(pid)), "/T", "/F"], {
    stdio: ["ignore", "pipe", "pipe"],
    windowsHide: true,
  })
  let stderr = ""
  killer.stderr?.setEncoding("utf8")
  killer.stderr?.on("data", (chunk: string) => {
    stderr += chunk
  })
  killer.on("error", (err) => {
    onDone(false, `Kill PID ${pid} failed: ${err.message}`)
  })
  killer.on("close", (code) => {
    if (code === 0) {
      onDone(true, `Terminated PID ${pid}`)
    } else {
      const detail = stderr.trim().split("\n")[0] ?? `exit ${code ?? 1}`
      onDone(false, `Kill PID ${pid} failed: ${detail}`)
    }
  })
}

export const REPO_URL = "https://github.com/wuanshixue/win-htop"

export function openRepoInBrowser(): boolean {
  try {
    const child = spawn("rundll32.exe", ["url.dll,FileProtocolHandler", REPO_URL], {
      detached: true,
      stdio: "ignore",
      windowsHide: true,
    })
    child.unref()
    return true
  } catch {
    return false
  }
}
