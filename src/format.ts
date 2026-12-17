import { truncate, widthOf } from "tui"

export function two(value: number) {
  const n = Math.floor(Math.max(0, value))
  return n < 10 ? `0${n}` : `${n}`
}

export function formatLocalDateTime(date: Date) {
  const y = date.getFullYear()
  const mo = two(date.getMonth() + 1)
  const d = two(date.getDate())
  const h = two(date.getHours())
  const mi = two(date.getMinutes())
  const s = two(date.getSeconds())
  return `${y}-${mo}-${d} ${h}:${mi}:${s}`
}

export function formatTzLabel(date: Date) {
  const offsetMin = -date.getTimezoneOffset()
  const sign = offsetMin >= 0 ? "+" : "-"
  const abs = Math.abs(offsetMin)
  return `UTC${sign}${two(Math.floor(abs / 60))}:${two(abs % 60)}`
}

export function formatClockFromMs(tsMs: number) {
  if (!Number.isFinite(tsMs) || tsMs <= 0) {
    return "--:--:--"
  }
  const d = new Date(tsMs)
  return `${two(d.getHours())}:${two(d.getMinutes())}:${two(d.getSeconds())}`
}

export function formatUptime(seconds: number) {
  const s = Math.max(0, Math.floor(Number.isFinite(seconds) ? seconds : 0))
  const days = Math.floor(s / 86400)
  const hours = Math.floor((s % 86400) / 3600)
  const mins = Math.floor((s % 3600) / 60)
  const secs = s % 60
  if (days > 0) {
    return `${days}d ${hours}h ${two(mins)}m`
  }
  if (hours > 0) {
    return `${hours}h ${two(mins)}m`
  }
  return `${mins}m ${two(secs)}s`
}

export function formatRate(bps: number) {
  const v = Math.max(0, Number.isFinite(bps) ? bps : 0)
  if (v < 1024) {
    return `${Math.round(v)}B`
  }
  if (v < 1024 * 1024) {
    const kb = v / 1024
    return `${kb >= 100 ? Math.round(kb) : kb.toFixed(1)}K`
  }
  if (v < 1024 * 1024 * 1024) {
    const mb = v / (1024 * 1024)
    return `${mb >= 100 ? Math.round(mb) : mb.toFixed(1)}M`
  }
  return `${(v / (1024 * 1024 * 1024)).toFixed(2)}G`
}

export function formatRateKpi(bps: number): { value: string; unit: string } {
  const v = Math.max(0, Number.isFinite(bps) ? bps : 0)
  if (v < 1024) {
    return { value: `${Math.round(v)}`, unit: "B/s" }
  }
  if (v < 1024 * 1024) {
    const kb = v / 1024
    return { value: kb >= 100 ? `${Math.round(kb)}` : kb.toFixed(1), unit: "KB/s" }
  }
  if (v < 1024 * 1024 * 1024) {
    const mb = v / (1024 * 1024)
    return { value: mb >= 100 ? `${Math.round(mb)}` : mb.toFixed(1), unit: "MB/s" }
  }
  return { value: (v / (1024 * 1024 * 1024)).toFixed(2), unit: "GB/s" }
}

export function formatBytes(bytes: number) {
  const v = Math.max(0, Number.isFinite(bytes) ? bytes : 0)
  if (v < 1024) return `${Math.round(v)} B`
  if (v < 1024 * 1024) return `${(v / 1024).toFixed(1)} KiB`
  if (v < 1024 * 1024 * 1024) return `${(v / (1024 * 1024)).toFixed(1)} MiB`
  if (v < 1024 * 1024 * 1024 * 1024) return `${(v / (1024 * 1024 * 1024)).toFixed(2)} GiB`
  return `${(v / (1024 * 1024 * 1024 * 1024)).toFixed(2)} TiB`
}

export function formatMiBShort(mb: number) {
  const v = Math.max(0, Number.isFinite(mb) ? mb : 0)
  if (v >= 1024) {
    return `${(v / 1024).toFixed(1)}G`
  }
  return `${Math.round(v)}M`
}

export function formatGiB(mb: number) {
  const v = Math.max(0, Number.isFinite(mb) ? mb : 0)
  return `${(v / 1024).toFixed(1)}`
}

export function formatFreqGHz(mhz: number) {
  if (!Number.isFinite(mhz) || mhz <= 0) return ""
  return `${(mhz / 1000).toFixed(2)}G`
}

export function formatTemp(tempC: number | null) {
  if (tempC === null || !Number.isFinite(tempC)) return "N/A"
  return `${Math.round(tempC)}°C`
}

export function formatTimeOnly(localTime: string) {
  const space = localTime.indexOf(" ")
  return space >= 0 ? localTime.slice(space + 1) : localTime
}

export function formatDateOnly(localTime: string) {
  const space = localTime.indexOf(" ")
  return space >= 0 ? localTime.slice(0, space) : localTime
}

export function padEndWidth(value: string, targetCols: number) {
  const cut = truncate(value, targetCols)
  const w = widthOf(cut)
  return w < targetCols ? cut + " ".repeat(targetCols - w) : cut
}

export function padStartWidth(value: string, targetCols: number) {
  const cut = truncate(value, targetCols)
  const w = widthOf(cut)
  return w < targetCols ? " ".repeat(targetCols - w) + cut : cut
}

export function rightX(rightEdge: number, textValue: string, margin = 2) {
  return rightEdge - widthOf(textValue) - margin
}

export function shortenCpuModel(model: string) {
  return model
    .replace(/\(R\)/g, "")
    .replace(/\(TM\)/g, "")
    .replace(/CPU\s+@.*$/i, "")
    .replace(/\s+/g, " ")
    .trim()
}

export function shortenGpuName(name: string) {
  return name.replace(/^NVIDIA\s+GeForce\s+/i, "").replace(/^AMD\s+Radeon\s+/i, "Radeon ").trim()
}
