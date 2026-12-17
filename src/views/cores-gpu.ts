import { type Frame, type Rect, split, text, truncate, widthOf } from "tui"
import {
  formatBytes,
  formatFreqGHz,
  formatGiB,
  formatRate,
  formatTemp,
  formatUptime,
  padStartWidth,
  rightX,
  shortenCpuModel,
} from "../format.ts"
import {
  AMBER,
  BLUE,
  GREEN,
  type Inks,
  loadColor,
  type PixelCanvas,
  RED,
  TEAL,
  tempColor,
  tempInk,
} from "../pixel.ts"
import { clamp, type MetricsSnapshot } from "../types.ts"

export function renderCoresGpuTab(
  frame: Frame,
  body: Rect,
  canvas: PixelCanvas,
  snap: MetricsSnapshot,
  look: Inks,
) {
  const wide = body.columns >= 72
  const [coresRect, , lowerArea] = split(body, "rows", [-3, 1, -2])
  if (!coresRect || !lowerArea) return

  const [gpuRect, sysRect] = wide
    ? split(lowerArea, "columns", [-1, -1], 1)
    : split(lowerArea, "rows", [-1, -1], 1)

  // --- PIXEL PASS ---
  canvas.panel(coresRect)
  const cores = snap.cpu.cores_pct
  const count = cores.length
  const numCols = coresRect.columns >= 120 ? 3 : coresRect.columns >= 64 ? 2 : 1
  const perCol = Math.max(1, Math.ceil(count / numCols))
  const colRects = split(
    {
      x: coresRect.x + 2,
      y: coresRect.y + 3,
      columns: Math.max(10, coresRect.columns - 4),
      rows: Math.max(1, coresRect.rows - 4),
    },
    "columns",
    Array(numCols).fill(-1),
    3,
  )

  for (let i = 0; i < count; i++) {
    const colIdx = Math.floor(i / perCol)
    const rowIdx = i % perCol
    const cr = colRects[colIdx]
    if (!cr || rowIdx >= cr.rows) continue
    const pct = clamp(cores[i] ?? 0, 0, 100)
    const share = pct / 100
    const y = cr.y + rowIdx
    const barLeft = cr.x + 7
    const barW = cr.columns - 14
    if (barW >= 4) {
      canvas.bar(barLeft, y * 2 + 1, barW, share, loadColor(share))
    }
  }

  // GPU card pixel bars
  if (gpuRect) {
    canvas.panel(gpuRect)
    const barLeft = gpuRect.x + 12
    const barW = gpuRect.columns - 31
    const maxY = gpuRect.y + gpuRect.rows - 1
    if (barW >= 4 && snap.gpu.available) {
      const util = snap.gpu.usage_pct !== null ? clamp(snap.gpu.usage_pct / 100, 0, 1) : 0
      const vram =
        snap.gpu.vram_used_mb !== null &&
        snap.gpu.vram_total_mb !== null &&
        snap.gpu.vram_total_mb > 0
          ? clamp(snap.gpu.vram_used_mb / snap.gpu.vram_total_mb, 0, 1)
          : 0
      const temp = snap.gpu.temp_c !== null ? clamp(snap.gpu.temp_c / 100, 0, 1) : 0
      const fan = snap.gpu.fan_pct !== null ? clamp(snap.gpu.fan_pct / 100, 0, 1) : 0
      if (gpuRect.y + 3 < maxY) canvas.bar(barLeft, (gpuRect.y + 3) * 2 + 1, barW, util, TEAL)
      if (gpuRect.y + 4 < maxY)
        canvas.bar(barLeft, (gpuRect.y + 4) * 2 + 1, barW, vram, vram > 0.85 ? RED : vram > 0.7 ? AMBER : BLUE)
      if (gpuRect.y + 5 < maxY && snap.gpu.temp_c !== null)
        canvas.bar(barLeft, (gpuRect.y + 5) * 2 + 1, barW, temp, tempColor(snap.gpu.temp_c))
      if (gpuRect.y + 6 < maxY && snap.gpu.fan_pct !== null)
        canvas.bar(barLeft, (gpuRect.y + 6) * 2 + 1, barW, fan, GREEN)
    }
  }

  if (sysRect) {
    canvas.panel(sysRect)
  }

  // --- FLUSH ---
  canvas.flush(frame, body)

  // --- TEXT PASS ---
  // Cores panel header
  const model = shortenCpuModel(snap.cpu.model)
  const titleEnd = text(frame, coresRect.x + 2, coresRect.y + 1, "CPU Cores", look.bold, coresRect)
  const topo =
    snap.cpu.p_cores > 0 && snap.cpu.e_cores > 0
      ? ` · ${snap.cpu.physical_cores}c (${snap.cpu.p_cores}P+${snap.cpu.e_cores}E) / ${snap.cpu.logical_cores}t`
      : ` · ${snap.cpu.physical_cores}c / ${snap.cpu.logical_cores}t`
  const topoEnd = text(frame, titleEnd, coresRect.y + 1, topo, look.muted, coresRect)
  const rightSummary = `${snap.cpu.usage_pct.toFixed(1)}% · ${formatFreqGHz(snap.cpu.freq_mhz)} · Temp ${formatTemp(snap.cpu.temp_c)}`
  const sumX = rightX(coresRect.x + coresRect.columns, rightSummary, 2)
  if (sumX > topoEnd + 2) {
    text(frame, sumX, coresRect.y + 1, rightSummary, look.blue, coresRect)
  }

  // Subtitle line with CPU model + CPU temp note
  const subLeft = text(
    frame,
    coresRect.x + 2,
    coresRect.y + 2,
    truncate(model, Math.floor(coresRect.columns * 0.5)),
    look.faint,
    coresRect,
  )
  if (snap.cpu.temp_c === null && snap.cpu.temp_note) {
    const note = truncate(snap.cpu.temp_note, Math.max(0, coresRect.x + coresRect.columns - subLeft - 4))
    if (note.length > 0) {
      text(frame, rightX(coresRect.x + coresRect.columns, note, 2), coresRect.y + 2, note, look.faint, coresRect)
    }
  }

  for (let i = 0; i < count; i++) {
    const colIdx = Math.floor(i / perCol)
    const rowIdx = i % perCol
    const cr = colRects[colIdx]
    if (!cr || rowIdx >= cr.rows) continue
    const pct = clamp(cores[i] ?? 0, 0, 100)
    const y = cr.y + rowIdx
    const tag = `C${i < 10 ? "0" : ""}${i}`
    text(frame, cr.x, y, tag, look.muted, cr)
    const pctStr = padStartWidth(`${pct.toFixed(1)}%`, 6)
    const pctInk = pct > 80 ? look.red : pct > 66 ? look.amber : pct > 2 ? look.plain : look.faint
    text(frame, cr.x + cr.columns - 6, y, pctStr, pctInk, cr)
  }

  // GPU hardware card text
  if (gpuRect) {
    const r = gpuRect
    const maxY = r.y + r.rows - 1
    const gTitleEnd = text(frame, r.x + 2, r.y + 1, "GPU Hardware", look.bold, r)
    const srcTag = snap.gpu.available ? `${snap.gpu.vendor} · ${snap.gpu.source}` : "unavailable"
    text(frame, rightX(r.x + r.columns, srcTag, 2), r.y + 1, srcTag, look.faint, r)
    if (r.y + 2 < maxY) {
      text(frame, r.x + 2, r.y + 2, truncate(snap.gpu.name, r.columns - 4), look.teal, r)
    }
    const right = r.x + r.columns
    const putGpuRow = (offset: number, label: string, val: string, inkVal: number) => {
      const y = r.y + offset
      if (y >= maxY) return
      text(frame, r.x + 2, y, label, look.muted, r)
      text(frame, rightX(right, val, 2), y, val, inkVal, r)
    }
    if (snap.gpu.available) {
      const utilTxt = snap.gpu.usage_pct !== null ? `${snap.gpu.usage_pct.toFixed(1)}%` : "N/A"
      putGpuRow(3, "Core Load", utilTxt, look.teal)
      const vramTxt =
        snap.gpu.vram_used_mb !== null && snap.gpu.vram_total_mb !== null
          ? `${Math.round(snap.gpu.vram_used_mb)} / ${Math.round(snap.gpu.vram_total_mb)} MiB`
          : "N/A"
      putGpuRow(4, "VRAM", vramTxt, look.blue)
      const tempTxt =
        snap.gpu.temp_c !== null
          ? `${formatTemp(snap.gpu.temp_c)}${snap.gpu.power_w !== null ? ` · ${snap.gpu.power_w.toFixed(1)}W` : ""}`
          : "N/A"
      putGpuRow(5, "Thermal", tempTxt, tempInk(snap.gpu.temp_c, look))
      const fanTxt = snap.gpu.fan_pct !== null ? `${Math.round(snap.gpu.fan_pct)}%` : "N/A"
      putGpuRow(6, "Fan", fanTxt, look.green)
    } else if (gTitleEnd > 0 && r.y + 3 < maxY) {
      text(frame, r.x + 2, r.y + 3, "No dedicated GPU telemetry reported.", look.faint, r)
    }
  }

  // System & Network info card text
  if (sysRect) {
    const r = sysRect
    const maxY = r.y + r.rows - 1
    const right = r.x + r.columns
    text(frame, r.x + 2, r.y + 1, "Host & Network", look.bold, r)
    text(frame, rightX(right, snap.tz_label, 2), r.y + 1, snap.tz_label, look.faint, r)

    const putKV = (offset: number, key: string, val: string, valInk: number) => {
      const y = r.y + offset
      if (y >= maxY) return
      text(frame, r.x + 2, y, key, look.muted, r)
      const avail = Math.max(6, r.columns - widthOf(key) - 5)
      const cut = truncate(val, avail)
      text(frame, rightX(right, cut, 2), y, cut, valInk, r)
    }

    if (r.rows <= 8) {
      // Compact 80x24 layout: prioritize all core user-requested host & network metrics
      putKV(2, "Host", snap.hostname, look.bold)
      putKV(3, "IP", `${snap.ip.ipv4}${snap.ip.iface ? ` (${snap.ip.iface})` : ""}`, look.blue)
      putKV(4, "Net", `↓${formatRate(snap.net.rx_bps)} ↑${formatRate(snap.net.tx_bps)}`, look.teal)
      putKV(5, "Time", snap.local_time, look.plain)
      putKV(6, "Up", `${formatUptime(snap.uptime_sec)} (${snap.boot_time.slice(11)})`, look.green)
    } else {
      putKV(2, "Hostname", snap.hostname, look.bold)
      putKV(3, "Intranet IP", `${snap.ip.ipv4}${snap.ip.gateway ? ` (gw ${snap.ip.gateway})` : ""}`, look.blue)
      putKV(
        4,
        "Interface",
        `${snap.net.iface || snap.ip.iface}${snap.net.link_mbps > 0 ? ` · ${snap.net.link_mbps} Mbps` : ""}`,
        look.plain,
      )
      putKV(
        5,
        "Net Rate",
        `↓ ${formatRate(snap.net.rx_bps)}/s  ↑ ${formatRate(snap.net.tx_bps)}/s`,
        look.teal,
      )
      putKV(
        6,
        "Net Total",
        `RX ${formatBytes(snap.net.rx_total_bytes)} · TX ${formatBytes(snap.net.tx_total_bytes)}`,
        look.muted,
      )
      putKV(7, "Local Time", snap.local_time, look.plain)
      putKV(8, "Boot / Up", `${snap.boot_time} (${formatUptime(snap.uptime_sec)})`, look.green)
      putKV(
        9,
        "RAM / Swap",
        `${formatGiB(snap.mem.used_mb)}/${formatGiB(snap.mem.total_mb)} GiB · Swap ${formatGiB(snap.mem.swap_used_mb)} GiB`,
        look.muted,
      )
    }
  }
}
