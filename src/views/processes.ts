import { type Frame, type Rect, split, text, truncate } from "tui"
import { formatGiB, formatRate, formatTemp, rightX } from "../format.ts"
import { BLUE, GREEN, type Inks, loadColor, type PixelCanvas, TEAL, tempInk } from "../pixel.ts"
import { drawProcessPixels, drawProcessText, type ProcessListState } from "../procs.ts"
import { clamp, type MetricsSnapshot, type ProcEntry } from "../types.ts"

export function renderProcessesTab(
  frame: Frame,
  body: Rect,
  canvas: PixelCanvas,
  snap: MetricsSnapshot,
  procs: readonly ProcEntry[],
  procState: ProcessListState,
  look: Inks,
) {
  const [strip, , tableRect] = split(body, "rows", [3, 1, -1])
  if (!strip || !tableRect) return

  // --- PIXEL PASS ---
  canvas.panel(strip)
  const meterCols = split(
    { x: strip.x + 2, y: strip.y, columns: Math.max(10, strip.columns - 4), rows: strip.rows },
    "columns",
    strip.columns >= 90 ? [-1, -1, -1, -1] : [-1, -1],
    2,
  )
  const drawStripBar = (r: Rect | undefined, share: number, color: number) => {
    if (!r || r.columns < 6) return
    canvas.bar(r.x, (r.y + 2) * 2, r.columns, clamp(share, 0, 1), color)
  }

  const cpuShare = snap.cpu.usage_pct / 100
  const gpuShare = snap.gpu.available && snap.gpu.usage_pct !== null ? snap.gpu.usage_pct / 100 : 0
  const memShare = snap.mem.pct / 100
  const netTotal = Math.max(0, snap.net.rx_bps) + Math.max(0, snap.net.tx_bps)
  const netShare = netTotal > 0 ? clamp(Math.log10(1 + netTotal / 512) / 5.2, 0.06, 1) : 0

  drawStripBar(meterCols[0], cpuShare, BLUE)
  drawStripBar(meterCols[1], memShare, loadColor(memShare))
  drawStripBar(meterCols[2], gpuShare, TEAL)
  drawStripBar(meterCols[3], netShare, GREEN)

  drawProcessPixels(canvas, tableRect, procs, procState)

  // --- FLUSH ---
  canvas.flush(frame, body)

  // --- TEXT PASS ---
  if (meterCols[0]) {
    const r = meterCols[0]
    text(frame, r.x, r.y + 1, "CPU", look.muted, r)
    const val = truncate(`${snap.cpu.usage_pct.toFixed(1)}% ${formatTemp(snap.cpu.temp_c)}`, Math.max(1, r.columns - 4))
    text(frame, rightX(r.x + r.columns, val, 0), r.y + 1, val, look.blue, r)
  }
  if (meterCols[1]) {
    const r = meterCols[1]
    text(frame, r.x, r.y + 1, "RAM", look.muted, r)
    const val = truncate(
      `${formatGiB(snap.mem.used_mb)}/${formatGiB(snap.mem.total_mb)}G (${Math.round(snap.mem.pct)}%)`,
      Math.max(1, r.columns - 4),
    )
    text(frame, rightX(r.x + r.columns, val, 0), r.y + 1, val, look.plain, r)
  }
  if (meterCols[2]) {
    const r = meterCols[2]
    text(frame, r.x, r.y + 1, "GPU", look.muted, r)
    const raw =
      snap.gpu.available && snap.gpu.usage_pct !== null
        ? `${snap.gpu.usage_pct.toFixed(0)}% ${formatTemp(snap.gpu.temp_c)}`
        : "N/A"
    const val = truncate(raw, Math.max(1, r.columns - 4))
    text(frame, rightX(r.x + r.columns, val, 0), r.y + 1, val, tempInk(snap.gpu.temp_c, look), r)
  }
  if (meterCols[3]) {
    const r = meterCols[3]
    text(frame, r.x, r.y + 1, "NET", look.muted, r)
    const val = truncate(
      `↓${formatRate(snap.net.rx_bps)} ↑${formatRate(snap.net.tx_bps)}`,
      Math.max(1, r.columns - 4),
    )
    text(frame, rightX(r.x + r.columns, val, 0), r.y + 1, val, look.green, r)
  }

  drawProcessText(frame, tableRect, procs, snap.mem.proc_count, procState, look, true)
}
