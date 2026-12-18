export interface IpInfo {
  ipv4: string
  iface: string
  gateway: string
}

export interface CpuInfo {
  model: string
  physical_cores: number
  p_cores: number
  e_cores: number
  logical_cores: number
  usage_pct: number
  freq_mhz: number
  cores_pct: number[]
  temp_c: number | null
  temp_source: string
  temp_note: string
}

export interface GpuInfo {
  available: boolean
  name: string
  vendor: string
  source: string
  usage_pct: number | null
  temp_c: number | null
  vram_used_mb: number | null
  vram_total_mb: number | null
  power_w: number | null
  fan_pct: number | null
}

export interface GpuDevice {
  index: number
  name: string
  vendor: string
  kind: string
  source: string
  usage_pct: number | null
  temp_c: number | null
  vram_used_mb: number | null
  vram_total_mb: number | null
  shared_vram: boolean
  power_w: number | null
  fan_pct: number | null
}

export interface MemInfo {
  used_mb: number
  avail_mb: number
  total_mb: number
  pct: number
  commit_used_mb: number
  commit_limit_mb: number
  swap_used_mb: number
  swap_total_mb: number
  cache_mb: number
  proc_count: number
  thread_count: number
  handle_count: number
}

export interface NetInfo {
  iface: string
  link_mbps: number
  rx_bps: number
  tx_bps: number
  rx_total_bytes: number
  tx_total_bytes: number
}

export interface ProcEntry {
  pid: number
  name: string
  cpu_pct: number
  mem_mb: number
  priv_mb: number
  mem_pct: number
  threads: number
  state: string
}

export interface MetricsSnapshot {
  v: number
  ts_ms: number
  local_time: string
  tz_label: string
  hostname: string
  boot_time: string
  uptime_sec: number
  ip: IpInfo
  cpu: CpuInfo
  gpu: GpuInfo
  gpus: GpuDevice[]
  mem: MemInfo
  net: NetInfo
  procs: ProcEntry[]
  collect_ms: number
}

export type TabId = "overview" | "processes" | "cores"
export type SortKey = "cpu" | "mem" | "pid" | "name"
export type CollectorStatus = "live" | "starting" | "fallback"

export const HISTORY = 256
export const MAX_TRACKED_GPUS = 8

export interface HistoryStore {
  cpu: Float32Array
  gpu: Float32Array
  gpuSeries: Float32Array[]
  mem: Float32Array
  vramPct: Float32Array
  netRx: Float32Array
  netTx: Float32Array
  netTotal: Float32Array
  timestamps: Float64Array
  samples: number
}

export function createHistoryStore(): HistoryStore {
  const gpuSeries: Float32Array[] = []
  for (let i = 0; i < MAX_TRACKED_GPUS; i++) {
    gpuSeries.push(new Float32Array(HISTORY))
  }
  return {
    cpu: new Float32Array(HISTORY),
    gpu: new Float32Array(HISTORY),
    gpuSeries,
    mem: new Float32Array(HISTORY),
    vramPct: new Float32Array(HISTORY),
    netRx: new Float32Array(HISTORY),
    netTx: new Float32Array(HISTORY),
    netTotal: new Float32Array(HISTORY),
    timestamps: new Float64Array(HISTORY),
    samples: 0,
  }
}

export function pushFloat32(buf: Float32Array, value: number) {
  for (let i = 1; i < HISTORY; i++) {
    buf[i - 1] = buf[i] ?? 0
  }
  buf[HISTORY - 1] = Number.isFinite(value) ? value : 0
}

export function pushFloat64(buf: Float64Array, value: number) {
  for (let i = 1; i < HISTORY; i++) {
    buf[i - 1] = buf[i] ?? 0
  }
  buf[HISTORY - 1] = Number.isFinite(value) ? value : 0
}

export function seedSnapshotHistory(history: HistoryStore, snap: MetricsSnapshot, tickMs = 1000) {
  const cpu = clamp(snap.cpu.usage_pct, 0, 100)
  const gpu = snap.gpu.available && snap.gpu.usage_pct !== null ? clamp(snap.gpu.usage_pct, 0, 100) : 0
  const mem = clamp(snap.mem.pct, 0, 100)
  const vram =
    snap.gpu.available &&
    snap.gpu.vram_used_mb !== null &&
    snap.gpu.vram_total_mb !== null &&
    snap.gpu.vram_total_mb > 0
      ? clamp((snap.gpu.vram_used_mb / snap.gpu.vram_total_mb) * 100, 0, 100)
      : 0
  const rx = Math.max(0, snap.net.rx_bps)
  const tx = Math.max(0, snap.net.tx_bps)
  history.cpu.fill(cpu)
  history.gpu.fill(gpu)
  for (let i = 0; i < MAX_TRACKED_GPUS; i++) {
    const dev = i < snap.gpus.length ? snap.gpus[i] : undefined
    const v = dev && dev.usage_pct !== null ? clamp(dev.usage_pct, 0, 100) : i === 0 ? gpu : 0
    history.gpuSeries[i]?.fill(v)
  }
  history.mem.fill(mem)
  history.vramPct.fill(vram)
  history.netRx.fill(rx)
  history.netTx.fill(tx)
  history.netTotal.fill(rx + tx)
  for (let i = 0; i < HISTORY; i++) {
    history.timestamps[i] = snap.ts_ms - (HISTORY - 1 - i) * tickMs
  }
  history.samples = Math.max(1, history.samples)
}

export function pushSnapshotHistory(history: HistoryStore, snap: MetricsSnapshot) {
  pushFloat32(history.cpu, clamp(snap.cpu.usage_pct, 0, 100))
  const gpuPct = snap.gpu.available && snap.gpu.usage_pct !== null ? snap.gpu.usage_pct : 0
  pushFloat32(history.gpu, clamp(gpuPct, 0, 100))
  for (let i = 0; i < MAX_TRACKED_GPUS; i++) {
    const dev = i < snap.gpus.length ? snap.gpus[i] : undefined
    const v = dev && dev.usage_pct !== null ? clamp(dev.usage_pct, 0, 100) : i === 0 ? gpuPct : 0
    const buf = history.gpuSeries[i]
    if (buf) pushFloat32(buf, clamp(v, 0, 100))
  }
  pushFloat32(history.mem, clamp(snap.mem.pct, 0, 100))
  const vramPct =
    snap.gpu.available &&
    snap.gpu.vram_used_mb !== null &&
    snap.gpu.vram_total_mb !== null &&
    snap.gpu.vram_total_mb > 0
      ? (snap.gpu.vram_used_mb / snap.gpu.vram_total_mb) * 100
      : 0
  pushFloat32(history.vramPct, clamp(vramPct, 0, 100))
  const rx = Math.max(0, snap.net.rx_bps)
  const tx = Math.max(0, snap.net.tx_bps)
  pushFloat32(history.netRx, rx)
  pushFloat32(history.netTx, tx)
  pushFloat32(history.netTotal, rx + tx)
  pushFloat64(history.timestamps, snap.ts_ms)
  history.samples++
}

export function clamp(value: number, low: number, high: number) {
  if (!Number.isFinite(value)) return low
  return value < low ? low : value > high ? high : value
}

export function getSelectedGpu(snap: MetricsSnapshot, selectedIdx: number): GpuDevice | null {
  if (snap.gpus.length === 0) return null
  const idx = selectedIdx >= 0 && selectedIdx < snap.gpus.length ? selectedIdx : 0
  return snap.gpus[idx] ?? null
}

export function getGpuHistory(
  history: HistoryStore,
  snap: MetricsSnapshot,
  selectedIdx: number,
): Float32Array {
  if (snap.gpus.length >= 2) {
    const idx = selectedIdx >= 0 && selectedIdx < snap.gpus.length ? selectedIdx : 0
    if (idx < history.gpuSeries.length) {
      return history.gpuSeries[idx] ?? history.gpu
    }
  }
  return history.gpu
}
