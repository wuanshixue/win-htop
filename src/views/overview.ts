import {
  createTransition,
  type Frame,
  type Rect,
  setCell,
  split,
  text,
  type Transition,
  truncate,
  widthOf,
} from "tui"
import {
  formatClockFromMs,
  formatFreqGHz,
  formatGiB,
  formatRate,
  formatRateKpi,
  formatTemp,
  padStartWidth,
  rightX,
  shortenGpuName,
} from "../format.ts"
import {
  AMBER,
  BLUE,
  CROSSHAIR,
  FAINT,
  GREEN,
  GRID,
  type Inks,
  loadColor,
  mix,
  type PixelCanvas,
  RAISED,
  RED,
  TEAL,
  tempColor,
  tempInk,
  warmth,
  WHITE,
} from "../pixel.ts"
import {
  drawProcessPixels,
  drawProcessText,
  type ProcessListState,
} from "../procs.ts"
import {
  clamp,
  getGpuHistory,
  getSelectedGpu,
  type GpuDevice,
  HISTORY,
  type HistoryStore,
  type MetricsSnapshot,
  type ProcEntry,
} from "../types.ts"

const FLOW_COUNT = 48

export interface OverviewState {
  cpuShown: Transition
  gpuShown: Transition
  memShown: Transition
  netShown: Transition
  ramBar: Transition
  vramBar: Transition
  commitBar: Transition
  gpuTempBar: Transition
  cpuTempBar: Transition
  netBar: Transition
  netPeak: number
  flowAt: Float32Array
  flowSpeed: Float32Array
  flowLane: Uint8Array
  flowKind: Uint8Array
  seed: number
  plot: {
    left: number
    top: number
    width: number
    height: number
    at: number
    tipX: number
    tipY: number
    upper: number
    lower: number
    edge: number
  }
  heat: {
    left: number
    top: number
    cols: number
    rows: number
    stepX: number
    stepY: number
    hovered: number
  }
}

export function createOverviewState(): OverviewState {
  const flowAt = new Float32Array(FLOW_COUNT)
  const flowSpeed = new Float32Array(FLOW_COUNT)
  const flowLane = new Uint8Array(FLOW_COUNT)
  const flowKind = new Uint8Array(FLOW_COUNT)
  let seed = 17
  const rand = () => {
    seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0
    return seed / 4294967296
  }
  for (let i = 0; i < FLOW_COUNT; i++) {
    flowAt[i] = rand()
    flowLane[i] = i % 4
    flowKind[i] = i % 3 === 0 ? 1 : 0
    flowSpeed[i] = 0.22 + rand() * 0.45
  }
  return {
    cpuShown: createTransition(0, { duration: 400 }),
    gpuShown: createTransition(0, { duration: 400 }),
    memShown: createTransition(0, { duration: 400 }),
    netShown: createTransition(0, { duration: 400 }),
    ramBar: createTransition(0, { duration: 600 }),
    vramBar: createTransition(0, { duration: 600 }),
    commitBar: createTransition(0, { duration: 600 }),
    gpuTempBar: createTransition(0, { duration: 600 }),
    cpuTempBar: createTransition(0, { duration: 600 }),
    netBar: createTransition(0, { duration: 500 }),
    netPeak: 1024 * 1024,
    flowAt,
    flowSpeed,
    flowLane,
    flowKind,
    seed,
    plot: { left: 0, top: 0, width: 0, height: 0, at: -1, tipX: 0, tipY: 0, upper: 0, lower: 0, edge: 0 },
    heat: { left: 0, top: 0, cols: 0, rows: 0, stepX: 4, stepY: 4, hovered: -1 },
  }
}

function nextRand(state: OverviewState) {
  state.seed = (Math.imul(state.seed, 1664525) + 1013904223) >>> 0
  return state.seed / 4294967296
}

function sampleHistory(buf: Float32Array, back: number, phase: number) {
  const at = Math.max(0, HISTORY - 2 + phase - back)
  const idx = Math.floor(at)
  const from = buf[idx] ?? 0
  return from + ((buf[idx + 1] ?? from) - from) * (at - idx)
}

function sampleTimestamp(buf: Float64Array, back: number) {
  const idx = Math.max(0, Math.min(HISTORY - 1, Math.round(HISTORY - 1 - back)))
  return buf[idx] ?? 0
}

function drawKpiCardPixels(
  canvas: PixelCanvas,
  rect: Rect,
  digitText: string,
  historyBuf: Float32Array,
  phase: number,
  color: number,
  fixedMax: number,
) {
  canvas.panel(rect)
  const digitTop = Math.min((rect.y + 3) * 2, (rect.y + rect.rows) * 2 - 5)
  const usedW = canvas.digits(rect.x + 2, digitTop, digitText, WHITE)
  const left = Math.max(rect.x + 15, rect.x + 2 + usedW + 3)
  const width = rect.x + rect.columns - 1 - left
  const top = (rect.y + 2) * 2
  const height = (rect.y + rect.rows) * 2 - top
  if (width < 6 || height < 4) return

  let low = 0
  let high = fixedMax
  if (fixedMax <= 0) {
    low = Infinity
    high = -Infinity
    for (let x = 0; x < width; x++) {
      const v = sampleHistory(historyBuf, width - 1 - x, phase)
      if (v < low) low = v
      if (v > high) high = v
    }
    low = Math.max(0, low * 0.9)
    high = Math.max(low + 1024, high * 1.1)
  }
  const range = Math.max(0.0001, high - low)
  for (let x = 0; x < width; x++) {
    const v = sampleHistory(historyBuf, width - 1 - x, phase)
    const frac = clamp((v - low) / range, 0, 1)
    canvas.heights[x] = top + height - 2 - frac * (height - 4)
  }
  canvas.curve(left, top, width, height, color, 0.45, Math.min(10, width >> 2))
}

function drawFlowPixels(
  canvas: PixelCanvas,
  frame: Frame,
  rect: Rect,
  snap: MetricsSnapshot,
  state: OverviewState,
) {
  canvas.panel(rect)
  const left = rect.x + 1
  const width = rect.columns - 2
  const top = (rect.y + 1) * 2 + 1
  if (width < 6) return

  const rx = Math.max(0, snap.net.rx_bps)
  const tx = Math.max(0, snap.net.tx_bps)
  const total = rx + tx
  // Logarithmic activity scaling: alive gentle motion when idle, dense streams on heavy I/O
  const intensity = clamp(Math.log10(1 + total / 512) / 5.2, 0.12, 1.0)
  const activeCount = Math.max(4, Math.min(FLOW_COUNT, Math.round(intensity * FLOW_COUNT)))
  const txRatio = total > 0 ? clamp(tx / total, 0.15, 0.85) : 0.35

  for (let i = 0; i < activeCount; i++) {
    const speedScale = 0.35 + intensity * 1.15
    let at = (state.flowAt[i] ?? 0) + ((state.flowSpeed[i] ?? 0.3) * speedScale * frame.delta) / 1000
    if (at >= 1) {
      at -= 1
      state.flowLane[i] = Math.floor(nextRand(state) * 4)
      const isTx = nextRand(state) < txRatio
      state.flowKind[i] = isTx ? 1 : 0
      state.flowSpeed[i] = isTx ? 0.25 + nextRand(state) * 0.4 : 0.35 + nextRand(state) * 0.5
    }
    state.flowAt[i] = at
    const isTx = (state.flowKind[i] ?? 0) === 1
    const color = isTx ? TEAL : BLUE
    const y = top + (state.flowLane[i] ?? 0)
    const head = isTx ? left + width - 1 - Math.floor(at * width) : left + Math.floor(at * width)
    const dir = isTx ? 1 : -1
    const tail = 2 + Math.floor((state.flowSpeed[i] ?? 0.3) * (4 + intensity * 5))
    for (let back = 0; back <= tail; back++) {
      const px = head + dir * back
      if (px >= left && px < left + width) {
        canvas.dot(px, y, color, back === 0 ? 1 : 0.55 * (1 - back / (tail + 1)) ** 2)
      }
    }
  }
}

function drawFlowText(frame: Frame, rect: Rect, snap: MetricsSnapshot, look: Inks) {
  const titleEnd = text(frame, rect.x + 2, rect.y, "Network I/O", look.bold, rect)
  const right = rect.x + rect.columns
  const rxStr = `↓ ${formatRate(snap.net.rx_bps)}/s`
  const txStr = `↑ ${formatRate(snap.net.tx_bps)}/s`
  const txX = rightX(right, txStr, 2)
  const rxX = txX - widthOf(rxStr) - 2

  if (rect.columns > 68 && titleEnd + 22 < rxX) {
    let x = text(frame, titleEnd + 2, rect.y, "● Down", look.blue, rect)
    x = text(frame, x + 2, rect.y, "● Up", look.teal, rect)
    if (snap.net.iface && x + 6 < rxX) {
      const link = snap.net.link_mbps > 0 ? ` · ${snap.net.link_mbps}M` : ""
      const nicTxt = truncate(`${snap.net.iface}${link}`, Math.max(0, rxX - x - 4))
      if (nicTxt.length > 0) {
        text(frame, x + 2, rect.y, nicTxt, look.faint, rect)
      }
    }
  }
  if (rxX > titleEnd + 1) {
    text(frame, rxX, rect.y, rxStr, look.blue, rect)
    text(frame, txX, rect.y, txStr, look.teal, rect)
  }
}

function drawChartPixels(
  canvas: PixelCanvas,
  frame: Frame,
  rect: Rect,
  history: HistoryStore,
  gpuHist: Float32Array,
  phase: number,
  state: OverviewState,
) {
  canvas.panel(rect)
  const plot = state.plot
  plot.left = rect.x + 6
  plot.width = rect.columns - 8
  plot.top = (rect.y + 3) * 2
  plot.height = (rect.rows - 5) * 2
  plot.at = -1
  if (plot.width < 8 || plot.height < 4) {
    plot.width = 0
    return
  }

  const level = (pct: number) =>
    plot.top + plot.height - 1 - (clamp(pct, 0, 100) / 100) * (plot.height - 1)
  const { left, top, width, height } = plot

  for (let x = 0; x < width; x++) {
    canvas.heights[x] = level(sampleHistory(history.cpu, width - 1 - x, phase))
  }
  canvas.curve(left, top, width, height, BLUE, 0.38)

  for (let x = 0; x < width; x++) {
    canvas.heights[x] = level(sampleHistory(gpuHist, width - 1 - x, phase))
  }
  canvas.curve(left, top, width, height, TEAL, 0.34)

  const clip = { left, top, right: left + width, bottom: top + height }
  plot.edge = level(sampleHistory(history.cpu, 0, phase))
  canvas.glow(left + width - 1, plot.edge, 4 + 2 * Math.sin(frame.time / 300), BLUE, 0.8, clip)

  const pointer = frame.pointer
  let at = pointer.x - left
  if (pointer.x < 0) {
    // Gentle drifting crosshair before pointer interacts (identical to dashboard-ref.ts)
    at = Math.round(width * (0.55 + 0.3 * Math.sin(frame.time / 2800)))
  } else if (at < 0 || at >= width || pointer.y * 2 < top || pointer.y * 2 >= top + height) {
    at = -1
  }
  if (at < 0) return

  plot.at = at
  const back = width - 1 - at
  plot.upper = level(sampleHistory(history.cpu, back, phase))
  plot.lower = level(sampleHistory(gpuHist, back, phase))
  canvas.glow(left + at, plot.upper, 4, WHITE, 0.45, clip)
  canvas.glow(left + at, plot.lower, 4, WHITE, 0.45, clip)

  const tipW = 26
  const tipH = 5
  if (width >= tipW + 6 && rect.rows >= tipH + 5) {
    plot.tipX = at + tipW + 4 < width ? left + at + 3 : Math.max(left, left + at - tipW - 2)
    plot.tipY = Math.max(rect.y + 3, Math.min(rect.y + rect.rows - tipH - 2, (plot.upper >> 1) - 2))
    canvas.block(plot.tipX, plot.tipY * 2, plot.tipX + tipW, (plot.tipY + tipH) * 2, RAISED)
  } else {
    plot.tipX = -1
  }
}

function drawChartText(
  frame: Frame,
  canvas: PixelCanvas,
  rect: Rect,
  history: HistoryStore,
  gpuHist: Float32Array,
  gpuLabel: string,
  phase: number,
  state: OverviewState,
  look: Inks,
) {
  const titleEnd = text(frame, rect.x + 2, rect.y + 1, "CPU & GPU utilization", look.bold, rect)
  text(frame, titleEnd + 2, rect.y + 1, "0–100%", look.faint, rect)

  const legendW = 10 + widthOf(gpuLabel) + 2
  const legendX = rect.x + rect.columns - legendW - 2
  if (legendX > titleEnd + 10) {
    text(frame, legendX, rect.y + 1, "●", look.blue)
    text(frame, legendX + 2, rect.y + 1, "CPU", look.muted)
    text(frame, legendX + 8, rect.y + 1, "●", look.teal)
    text(frame, legendX + 10, rect.y + 1, gpuLabel, look.muted)
  }

  const { left, top, width, height } = state.plot
  if (width === 0) return

  for (let line = 0; line < 4; line++) {
    const y = (top + Math.round(((height * line) / 4) * 0.5) * 2) / 2
    const label = `${(4 - line) * 25}%`
    text(frame, left - label.length - 1, y, label, look.faint, rect)
  }

  const axis = { x: left, y: rect.y + rect.rows - 2, columns: width, rows: 1 }
  const step = Math.max(14, Math.floor(width / 4))
  for (let back = 4; back < width - 8; back += step) {
    const ts = sampleTimestamp(history.timestamps, back)
    if (ts > 0) {
      const label = formatClockFromMs(ts)
      text(frame, left + width - 1 - back - 4, axis.y, label, look.faint, axis)
    }
  }

  canvas.mark(frame, left + width - 1, state.plot.edge >> 1, 0x25cf, WHITE)
  if (state.plot.at < 0) return

  for (let row = top / 2; row < (top + height) / 2; row++) {
    canvas.mark(frame, left + state.plot.at, row, 0x2502, CROSSHAIR)
  }
  canvas.mark(frame, left + state.plot.at, state.plot.upper >> 1, 0x25cf, WHITE)
  canvas.mark(frame, left + state.plot.at, state.plot.lower >> 1, 0x25cf, WHITE)

  if (state.plot.tipX < 0) return
  const tipW = 26
  const tipH = 5
  const x = state.plot.tipX
  const y = state.plot.tipY
  for (let row = y; row < y + tipH; row++) {
    for (let col = x; col < x + tipW; col++) {
      setCell(frame.cells, col, row, 0x20, look.tip)
    }
  }
  const back = width - 1 - state.plot.at
  const ts = sampleTimestamp(history.timestamps, back)
  const cpuVal = sampleHistory(history.cpu, back, phase)
  const gpuVal = sampleHistory(gpuHist, back, phase)
  const ramVal = sampleHistory(history.mem, back, phase)
  const rxVal = sampleHistory(history.netRx, back, phase)
  const txVal = sampleHistory(history.netTx, back, phase)

  text(frame, x + 2, y, formatClockFromMs(ts), look.tipMuted)
  text(frame, x + 2, y + 1, "●", look.tipBlue)
  text(frame, x + 4, y + 1, "CPU", look.tipMuted)
  text(frame, x + tipW - 8, y + 1, `${cpuVal.toFixed(1)}%`.padStart(6), look.tip)

  text(frame, x + 2, y + 2, "●", look.tipTeal)
  text(frame, x + 4, y + 2, gpuLabel, look.tipMuted)
  text(frame, x + tipW - 8, y + 2, `${gpuVal.toFixed(1)}%`.padStart(6), look.tip)

  text(frame, x + 2, y + 3, "●", look.tipAmber)
  text(frame, x + 4, y + 3, "RAM", look.tipMuted)
  text(frame, x + tipW - 8, y + 3, `${ramVal.toFixed(1)}%`.padStart(6), look.tip)

  const netLine = `↓${formatRate(rxVal)} ↑${formatRate(txVal)}`
  text(frame, x + 2, y + 4, truncate(netLine, tipW - 4), look.tipGreen)
}

function drawCoreHeatPixels(
  canvas: PixelCanvas,
  frame: Frame,
  rect: Rect,
  snap: MetricsSnapshot,
  state: OverviewState,
) {
  canvas.panel(rect)
  const heat = state.heat
  heat.hovered = -1
  const cores = snap.cpu.cores_pct
  const count = Math.max(1, cores.length)

  const maxCols = Math.max(1, Math.floor((rect.columns - 8) / 4))
  const maxRows = Math.max(1, Math.floor((rect.rows - 4) / 2))
  let cols = count <= 8 ? count : count <= 16 ? 8 : count <= 32 ? 8 : 12
  cols = Math.min(cols, maxCols)
  const rows = Math.min(maxRows, Math.ceil(count / cols))

  heat.cols = cols
  heat.rows = rows
  heat.stepX = rect.columns - 8 >= cols * 5 ? 5 : 4
  heat.stepY = 4
  heat.left = rect.x + 6
  heat.top = (rect.y + 3) * 2

  const pointer = frame.pointer
  const tileW = heat.stepX >= 5 ? 4 : 3
  for (let r = 0; r < rows; r++) {
    for (let c = 0; c < cols; c++) {
      const idx = r * cols + c
      const x = heat.left + c * heat.stepX
      const y = heat.top + r * heat.stepY
      if (idx >= count) {
        canvas.block(x, y, x + tileW, y + 3, GRID)
        continue
      }
      const pct = clamp(cores[idx] ?? 0, 0, 100)
      let color = warmth(pct / 100)
      if (
        pointer.x >= x &&
        pointer.x < x + tileW &&
        pointer.y * 2 >= y - 1 &&
        pointer.y * 2 < y + 3
      ) {
        heat.hovered = idx
        color = mix(color, WHITE, 0.45)
      }
      canvas.block(x, y, x + tileW, y + 3, color)
    }
  }

  // Less -> More swatches in title row when not hovering a core
  if (heat.hovered < 0 && rect.columns >= 44) {
    const swLeft = rect.x + rect.columns - 21
    for (let step = 0; step < 5; step++) {
      canvas.block(
        swLeft + step * 3,
        (rect.y + 1) * 2,
        swLeft + step * 3 + 2,
        (rect.y + 2) * 2,
        warmth(step / 4),
      )
    }
  }
}

function drawCoreHeatText(
  frame: Frame,
  rect: Rect,
  snap: MetricsSnapshot,
  state: OverviewState,
  look: Inks,
) {
  const titleEnd = text(frame, rect.x + 2, rect.y + 1, "CPU cores", look.bold, rect)
  const coreMeta =
    snap.cpu.p_cores > 0 && snap.cpu.e_cores > 0
      ? `${snap.cpu.p_cores}P+${snap.cpu.e_cores}E`
      : `${snap.cpu.logical_cores}T`
  text(frame, titleEnd + 2, rect.y + 1, coreMeta, look.faint, rect)

  const right = rect.x + rect.columns
  const heat = state.heat
  if (heat.hovered >= 0) {
    const pct = snap.cpu.cores_pct[heat.hovered] ?? 0
    const note = `Core #${heat.hovered} · ${pct.toFixed(1)}%`
    text(frame, rightX(right, note, 2), rect.y + 1, note, look.muted, rect)
  } else if (rect.columns >= 44) {
    text(frame, right - 26, rect.y + 1, "less", look.faint, rect)
    text(frame, right - 6, rect.y + 1, "more", look.faint, rect)
  }

  for (let r = 0; r < heat.rows; r++) {
    const firstCore = r * heat.cols
    const label = `C${firstCore < 10 ? "0" : ""}${firstCore}`
    text(frame, rect.x + 2, rect.y + 3 + r * 2, label, look.faint, rect)
  }

  const below = rect.y + 3 + heat.rows * 2
  if (below < rect.y + rect.rows - 1) {
    const tempStr =
      snap.cpu.temp_c !== null
        ? `CPU ${Math.round(snap.cpu.temp_c)}°C`
        : snap.cpu.temp_note || "CPU temp N/A"
    text(frame, rect.x + 2, below, truncate(tempStr, rect.columns - 4), tempInk(snap.cpu.temp_c, look), rect)
  }
}

function drawResourcesPixels(
  canvas: PixelCanvas,
  frame: Frame,
  rect: Rect,
  snap: MetricsSnapshot,
  state: OverviewState,
) {
  canvas.panel(rect)
  const barLeft = rect.x + 10
  const barW = rect.columns - 28
  if (barW < 4) return

  const ramFrac = clamp(snap.mem.pct / 100, 0, 1)
  state.ramBar.to(ramFrac)
  const ramV = state.ramBar.update(frame)

  const vramFrac =
    snap.gpu.available &&
    snap.gpu.vram_used_mb !== null &&
    snap.gpu.vram_total_mb !== null &&
    snap.gpu.vram_total_mb > 0
      ? clamp(snap.gpu.vram_used_mb / snap.gpu.vram_total_mb, 0, 1)
      : 0
  state.vramBar.to(vramFrac)
  const vramV = state.vramBar.update(frame)

  const commitFrac =
    snap.mem.commit_limit_mb > 0
      ? clamp(snap.mem.commit_used_mb / snap.mem.commit_limit_mb, 0, 1)
      : 0
  state.commitBar.to(commitFrac)
  const commitV = state.commitBar.update(frame)

  const gpuTempFrac = snap.gpu.temp_c !== null ? clamp(snap.gpu.temp_c / 100, 0, 1) : 0
  state.gpuTempBar.to(gpuTempFrac)
  const gpuTempV = state.gpuTempBar.update(frame)

  const cpuTempFrac = snap.cpu.temp_c !== null ? clamp(snap.cpu.temp_c / 100, 0, 1) : 0
  state.cpuTempBar.to(cpuTempFrac)
  const cpuTempV = state.cpuTempBar.update(frame)

  const netTot = snap.net.rx_bps + snap.net.tx_bps
  state.netPeak = Math.max(256 * 1024, state.netPeak * 0.995, netTot)
  state.netBar.to(clamp(netTot / state.netPeak, 0, 1))
  const netV = state.netBar.update(frame)

  const maxRow = rect.y + rect.rows - 1
  const drawRowBar = (idx: number, share: number, color: number) => {
    const row = rect.y + 2 + idx
    if (row >= maxRow) return
    canvas.bar(barLeft, row * 2 + 1, barW, share, color)
  }

  drawRowBar(0, ramV, loadColor(ramV))
  if (snap.gpus.length >= 2) {
    const g0 = snap.gpus[0]
    const g1 = snap.gpus[1]
    const u0 = g0 && g0.usage_pct !== null ? clamp(g0.usage_pct / 100, 0, 1) : 0
    const u1 = g1 && g1.usage_pct !== null ? clamp(g1.usage_pct / 100, 0, 1) : 0
    drawRowBar(1, u0, TEAL)
    drawRowBar(2, u1, u1 > 0.85 ? RED : u1 > 0.7 ? AMBER : BLUE)
    drawRowBar(3, commitV, loadColor(commitV))
    if (snap.cpu.temp_c !== null) {
      drawRowBar(4, cpuTempV, tempColor(snap.cpu.temp_c))
    }
    drawRowBar(5, netV, GREEN)
  } else {
    drawRowBar(1, vramV, vramV > 0.85 ? RED : vramV > 0.7 ? AMBER : TEAL)
    drawRowBar(2, commitV, loadColor(commitV))
    if (snap.gpu.temp_c !== null) {
      drawRowBar(3, gpuTempV, tempColor(snap.gpu.temp_c))
    }
    if (snap.cpu.temp_c !== null) {
      drawRowBar(4, cpuTempV, tempColor(snap.cpu.temp_c))
    }
    drawRowBar(5, netV, GREEN)
  }
}

function formatGpuSidebarExtra(g: GpuDevice): string {
  const vram =
    g.vram_used_mb !== null && g.vram_total_mb !== null
      ? `${formatGiB(g.vram_used_mb)}/${formatGiB(g.vram_total_mb)}G`
      : g.kind === "integrated"
        ? "iGPU"
        : "dGPU"
  if (g.temp_c !== null) {
    return `${vram} ${Math.round(g.temp_c)}°`
  }
  return vram
}

function drawResourcesText(
  frame: Frame,
  rect: Rect,
  snap: MetricsSnapshot,
  look: Inks,
) {
  text(frame, rect.x + 2, rect.y + 1, "Resources & thermals", look.bold, rect)
  const note = "used · temp"
  if (rect.columns >= 36) {
    text(frame, rightX(rect.x + rect.columns, note, 2), rect.y + 1, note, look.faint, rect)
  }

  const right = rect.x + rect.columns
  const maxRow = rect.y + rect.rows - 1

  const putRow = (idx: number, label: string, val: string, valInk: number, extra: string, extraInk: number) => {
    const row = rect.y + 2 + idx
    if (row >= maxRow) return
    text(frame, rect.x + 2, row, label, look.plain, rect)
    const exX = rightX(right, extra, 2)
    text(frame, exX, row, extra, extraInk, rect)
    const vX = exX - widthOf(val) - 1
    if (vX > rect.x + 10) {
      text(frame, vX, row, val, valInk, rect)
    }
  }

  putRow(
    0,
    "RAM",
    `${Math.round(snap.mem.pct)}%`,
    look.muted,
    `${formatGiB(snap.mem.used_mb)}/${formatGiB(snap.mem.total_mb)}G`,
    look.faint,
  )

  if (snap.gpus.length >= 2) {
    const g0 = snap.gpus[0]
    const g1 = snap.gpus[1]
    if (g0) {
      const u0 = g0.usage_pct !== null ? `${Math.round(g0.usage_pct)}%` : "N/A"
      putRow(1, `GPU ${g0.index}`, u0, look.teal, truncate(formatGpuSidebarExtra(g0), 15), look.faint)
    }
    if (g1) {
      const u1 = g1.usage_pct !== null ? `${Math.round(g1.usage_pct)}%` : "N/A"
      putRow(2, `GPU ${g1.index}`, u1, look.blue, truncate(formatGpuSidebarExtra(g1), 15), look.faint)
    }
    const commitPct =
      snap.mem.commit_limit_mb > 0
        ? Math.round((snap.mem.commit_used_mb / snap.mem.commit_limit_mb) * 100)
        : 0
    putRow(
      3,
      "Commit",
      `${commitPct}%`,
      look.muted,
      `${formatGiB(snap.mem.commit_used_mb)}/${formatGiB(snap.mem.commit_limit_mb)}G`,
      look.faint,
    )
  } else {
    if (snap.gpu.available && snap.gpu.vram_used_mb !== null && snap.gpu.vram_total_mb !== null) {
      const vramPct =
        snap.gpu.vram_total_mb > 0 ? Math.round((snap.gpu.vram_used_mb / snap.gpu.vram_total_mb) * 100) : 0
      putRow(
        1,
        "VRAM",
        `${vramPct}%`,
        look.teal,
        `${formatGiB(snap.gpu.vram_used_mb)}/${formatGiB(snap.gpu.vram_total_mb)}G`,
        look.faint,
      )
    } else {
      putRow(1, "VRAM", "N/A", look.faint, "no GPU", look.faint)
    }

    const commitPct =
      snap.mem.commit_limit_mb > 0
        ? Math.round((snap.mem.commit_used_mb / snap.mem.commit_limit_mb) * 100)
        : 0
    putRow(
      2,
      "Commit",
      `${commitPct}%`,
      look.muted,
      `${formatGiB(snap.mem.commit_used_mb)}/${formatGiB(snap.mem.commit_limit_mb)}G`,
      look.faint,
    )

    if (snap.gpu.temp_c !== null) {
      const pwr = snap.gpu.power_w !== null ? `${Math.round(snap.gpu.power_w)}W` : ""
      const fan = snap.gpu.fan_pct !== null ? `${Math.round(snap.gpu.fan_pct)}%` : ""
      const extra = pwr && fan ? `${pwr} ${fan}` : pwr || fan || shortenGpuName(snap.gpu.name)
      putRow(3, "GPU °C", formatTemp(snap.gpu.temp_c), tempInk(snap.gpu.temp_c, look), truncate(extra, 11), look.faint)
    } else {
      putRow(3, "GPU °C", "N/A", look.faint, "sensor off", look.faint)
    }
  }

  const cpuRow = rect.y + 6
  if (cpuRow < maxRow) {
    if (snap.cpu.temp_c !== null) {
      putRow(4, "CPU °C", formatTemp(snap.cpu.temp_c), tempInk(snap.cpu.temp_c, look), snap.cpu.temp_source, look.faint)
    } else {
      text(frame, rect.x + 2, cpuRow, "CPU °C", look.plain, rect)
      const hint = snap.cpu.temp_note
        ? truncate(`N/A · ${snap.cpu.temp_note}`, rect.columns - 12)
        : "N/A (run HWiNFO/LHM)"
      text(frame, rect.x + 10, cpuRow, hint, look.faint, rect)
    }
  }

  putRow(
    5,
    "Net I/O",
    `↓${formatRate(snap.net.rx_bps)}`,
    look.blue,
    `↑${formatRate(snap.net.tx_bps)}`,
    look.teal,
  )
}

export function renderOverview(
  frame: Frame,
  body: Rect,
  canvas: PixelCanvas,
  snap: MetricsSnapshot,
  history: HistoryStore,
  phase: number,
  procs: readonly ProcEntry[],
  procState: ProcessListState,
  state: OverviewState,
  look: Inks,
  selectedGpuIndex = 0,
) {
  const { columns, rows } = body
  const side = columns >= 135 ? 54 : 0
  const streamH = rows >= 31 ? 3 : 0
  const kpiH = rows >= 18 ? 7 : 5

  // Compact summary bar when sidebar is hidden so GPU/VRAM/Temps/Net remain visible on 80x24
  const compactBarH = side === 0 && rows >= 15 ? 2 : 0
  const fixedAbove = kpiH + 1 + (streamH ? streamH + 1 : 0) + (compactBarH ? compactBarH + 1 : 0)
  const remaining = Math.max(0, rows - fixedAbove)
  // On very compact heights (<25 body rows), give remaining space cleanly to Processes with zero dead band
  const showChart = remaining >= 14 || (remaining >= 7 && remaining < 10)
  const listH = !showChart
    ? remaining
    : remaining >= 24
      ? 10
      : remaining >= 18
        ? 8
        : remaining >= 14
          ? 6
          : 0

  const [top, , flow, , compactBar, , middle, , bottom] = split(body, "rows", [
    kpiH,
    1,
    streamH,
    streamH ? 1 : 0,
    compactBarH,
    compactBarH ? 1 : 0,
    showChart ? -1 : 0,
    showChart && listH ? 1 : 0,
    listH,
  ])
  if (!top) return

  const cardCount = columns >= 104 ? 4 : columns >= 56 ? 2 : 1
  const cards = split(top, "columns", Array(cardCount).fill(-1), 1)
  const beside = side ? [-1, side] : [-1]
  const [chart, right] =
    middle && showChart && middle.rows >= 6 ? split(middle, "columns", beside, 1) : [null, null]
  const [procRect, lower] = bottom && listH > 0 ? split(bottom, "columns", beside, 1) : [null, null]

  // Beside chart: Core heatmap when resources panel fits below; resources panel when it doesn't
  const heatRect = right && lower && listH > 0 && right.rows >= 9 ? right : null
  const resRect = heatRect ? lower : right

  // Smooth KPI transition updates
  const multiGpu = snap.gpus.length >= 2
  const activeGpu = multiGpu ? getSelectedGpu(snap, selectedGpuIndex) : null
  const gpuHist = getGpuHistory(history, snap, selectedGpuIndex)
  const gpuLabel = activeGpu ? `GPU ${activeGpu.index}` : "GPU"

  state.cpuShown.to(snap.cpu.usage_pct)
  const cpuVal = state.cpuShown.update(frame)
  const gpuTarget = activeGpu
    ? activeGpu.usage_pct !== null
      ? activeGpu.usage_pct
      : 0
    : snap.gpu.available && snap.gpu.usage_pct !== null
      ? snap.gpu.usage_pct
      : 0
  state.gpuShown.to(gpuTarget)
  const gpuVal = state.gpuShown.update(frame)
  state.memShown.to(snap.mem.pct)
  const memVal = state.memShown.update(frame)
  const netRate = snap.net.rx_bps + snap.net.tx_bps
  state.netShown.to(netRate)
  const netVal = state.netShown.update(frame)
  const netKpi = formatRateKpi(netVal)

  // --- PIXEL PASS ---
  if (cards[0]) {
    drawKpiCardPixels(canvas, cards[0], `${cpuVal.toFixed(1)}%`, history.cpu, phase, BLUE, 100)
  }
  if (cards[1]) {
    const hasGpuPct = activeGpu
      ? activeGpu.usage_pct !== null
      : snap.gpu.available && snap.gpu.usage_pct !== null
    const gpuDigits = hasGpuPct ? `${gpuVal.toFixed(1)}%` : "N/A"
    drawKpiCardPixels(canvas, cards[1], gpuDigits, gpuHist, phase, TEAL, 100)
  }
  if (cards[2]) {
    drawKpiCardPixels(canvas, cards[2], `${memVal.toFixed(1)}%`, history.mem, phase, loadColor(memVal / 100), 100)
  }
  if (cards[3]) {
    drawKpiCardPixels(canvas, cards[3], netKpi.value, history.netTotal, phase, GREEN, 0)
  }

  if (flow && streamH > 0) {
    drawFlowPixels(canvas, frame, flow, snap, state)
  }
  if (compactBar && compactBarH > 0) {
    canvas.panel(compactBar)
  }
  if (chart && chart.rows >= 6) {
    drawChartPixels(canvas, frame, chart, history, gpuHist, phase, state)
  }
  if (heatRect) {
    drawCoreHeatPixels(canvas, frame, heatRect, snap, state)
  }
  if (resRect && resRect.rows >= 5) {
    drawResourcesPixels(canvas, frame, resRect, snap, state)
  }
  if (procRect && listH > 0) {
    drawProcessPixels(canvas, procRect, procs, procState)
  }

  // --- FLUSH + SUB-CELL CURVE EDGES ---
  canvas.flush(frame, body)
  canvas.edges(frame)

  // --- TEXT OVERLAY PASS ---
  // Card 0: CPU
  if (cards[0]) {
    const r = cards[0]
    const nEnd = text(frame, r.x + 2, r.y + 1, "CPU", look.muted, r)
    const freq = formatFreqGHz(snap.cpu.freq_mhz)
    if (freq) text(frame, nEnd + 1, r.y + 1, freq, look.faint, r)
    const badge = snap.cpu.temp_c !== null ? formatTemp(snap.cpu.temp_c) : "Temp N/A"
    text(frame, rightX(r.x + r.columns, badge, 2), r.y + 1, badge, tempInk(snap.cpu.temp_c, look), r)
    if (r.rows >= 7) {
      const sub = `${snap.cpu.physical_cores}c/${snap.cpu.logical_cores}t`
      text(frame, r.x + 2, r.y + 6, sub, look.faint, r)
    }
  }
  // Card 1: GPU
  if (cards[1]) {
    const r = cards[1]
    if (activeGpu) {
      const kindTag = activeGpu.kind === "integrated" ? "iGPU" : "dGPU"
      const nEnd = text(frame, r.x + 2, r.y + 1, `GPU ${activeGpu.index}`, look.muted, r)
      const kEnd = text(frame, nEnd + 1, r.y + 1, kindTag, look.faint, r)
      const gTemp = formatTemp(activeGpu.temp_c)
      const tX = rightX(r.x + r.columns, gTemp, 2)
      if (activeGpu.vram_used_mb !== null && activeGpu.vram_total_mb !== null) {
        const vramTxt = `${formatGiB(activeGpu.vram_used_mb)}/${formatGiB(activeGpu.vram_total_mb)}G`
        if (kEnd + 1 + widthOf(vramTxt) < tX) {
          text(frame, kEnd + 1, r.y + 1, vramTxt, look.faint, r)
        }
      }
      text(frame, tX, r.y + 1, gTemp, tempInk(activeGpu.temp_c, look), r)
      if (r.rows >= 7) {
        const parts: string[] = []
        for (let i = 0; i < snap.gpus.length; i++) {
          const g = snap.gpus[i]
          if (!g) continue
          const u = g.usage_pct !== null ? `${Math.round(g.usage_pct)}%` : "N/A"
          parts.push(`G${g.index} ${u}`)
        }
        text(frame, r.x + 2, r.y + 6, truncate(parts.join(" · "), Math.max(8, r.columns - 4)), look.faint, r)
      }
    } else {
      const nEnd = text(frame, r.x + 2, r.y + 1, "GPU", look.muted, r)
      if (snap.gpu.available && snap.gpu.vram_used_mb !== null && snap.gpu.vram_total_mb !== null) {
        const vramTxt = `${formatGiB(snap.gpu.vram_used_mb)}/${formatGiB(snap.gpu.vram_total_mb)}G`
        text(frame, nEnd + 1, r.y + 1, vramTxt, look.faint, r)
      }
      const gTemp = formatTemp(snap.gpu.temp_c)
      text(frame, rightX(r.x + r.columns, gTemp, 2), r.y + 1, gTemp, tempInk(snap.gpu.temp_c, look), r)
      if (r.rows >= 7) {
        const sub = snap.gpu.available ? shortenGpuName(snap.gpu.name) : "No GPU"
        text(frame, r.x + 2, r.y + 6, truncate(sub, Math.min(20, r.columns - 4)), look.faint, r)
      }
    }
  }
  // Card 2: MEM
  if (cards[2]) {
    const r = cards[2]
    text(frame, r.x + 2, r.y + 1, "Memory", look.muted, r)
    const memBadge = `${formatGiB(snap.mem.used_mb)}/${formatGiB(snap.mem.total_mb)}G`
    text(frame, rightX(r.x + r.columns, memBadge, 2), r.y + 1, memBadge, look.muted, r)
    if (r.rows >= 7) {
      const sub = `Commit ${formatGiB(snap.mem.commit_used_mb)}G`
      text(frame, r.x + 2, r.y + 6, sub, look.faint, r)
    }
  }
  // Card 3: NET
  if (cards[3]) {
    const r = cards[3]
    const label = r.columns < 30 ? "Net" : "Network"
    const nEnd = text(frame, r.x + 2, r.y + 1, label, look.muted, r)
    const rxTx = `↓${formatRate(snap.net.rx_bps)} ↑${formatRate(snap.net.tx_bps)}`
    const rxTxX = rightX(r.x + r.columns, rxTx, 2)
    if (nEnd + 1 + widthOf(netKpi.unit) < rxTxX) {
      text(frame, nEnd + 1, r.y + 1, netKpi.unit, look.faint, r)
    }
    if (rxTxX > nEnd) {
      text(frame, rxTxX, r.y + 1, rxTx, look.green, r)
    }
    if (r.rows >= 7 && snap.net.iface) {
      text(frame, r.x + 2, r.y + 6, truncate(snap.net.iface, Math.min(18, r.columns - 4)), look.faint, r)
    }
  }

  if (flow && streamH > 0) {
    drawFlowText(frame, flow, snap, look)
  }

  // Compact inline summary for narrow screens (80..134 cols) so ALL 12 metrics are always visible
  if (compactBar && compactBarH > 0) {
    const r = compactBar
    const ramTxt = `RAM ${snap.mem.pct.toFixed(0)}% (${formatGiB(snap.mem.used_mb)}/${formatGiB(snap.mem.total_mb)}G)`
    const vramSource = activeGpu ?? snap.gpu
    const vramTxt =
      (activeGpu || snap.gpu.available) &&
      vramSource.vram_used_mb !== null &&
      vramSource.vram_total_mb !== null
        ? `VRAM ${formatGiB(vramSource.vram_used_mb)}/${formatGiB(vramSource.vram_total_mb)}G`
        : "VRAM N/A"
    const cpuT = `CPU ${formatTemp(snap.cpu.temp_c)}`
    const gpuT = activeGpu
      ? `G${activeGpu.index} ${formatTemp(activeGpu.temp_c)}`
      : `GPU ${formatTemp(snap.gpu.temp_c)}`
    const netTxt = `NET ↓${formatRate(snap.net.rx_bps)}/s ↑${formatRate(snap.net.tx_bps)}/s`

    let x = text(frame, r.x + 2, r.y, ramTxt, look.plain, r)
    x = text(frame, x + 2, r.y, "·", look.faint, r)
    x = text(frame, x + 2, r.y, vramTxt, look.teal, r)
    x = text(frame, x + 2, r.y, "·", look.faint, r)
    x = text(frame, x + 2, r.y, netTxt, look.blue, r)

    let x2 = text(frame, r.x + 2, r.y + 1, gpuT, tempInk(vramSource.temp_c, look), r)
    x2 = text(frame, x2 + 2, r.y + 1, "·", look.faint, r)
    x2 = text(frame, x2 + 2, r.y + 1, cpuT, tempInk(snap.cpu.temp_c, look), r)
    if (multiGpu) {
      const gSummary: string[] = []
      for (let i = 0; i < snap.gpus.length; i++) {
        const g = snap.gpus[i]
        if (!g) continue
        const u = g.usage_pct !== null ? `${Math.round(g.usage_pct)}%` : "N/A"
        gSummary.push(`G${g.index} ${u}`)
      }
      x2 = text(frame, x2 + 2, r.y + 1, "·", look.faint, r)
      text(
        frame,
        x2 + 2,
        r.y + 1,
        truncate(gSummary.join(" · "), Math.max(0, r.x + r.columns - x2 - 4)),
        look.teal,
        r,
      )
    } else if (snap.cpu.temp_c === null && snap.cpu.temp_note) {
      x2 = text(frame, x2 + 2, r.y + 1, "·", look.faint, r)
      text(
        frame,
        x2 + 2,
        r.y + 1,
        truncate(snap.cpu.temp_note, Math.max(0, r.x + r.columns - x2 - 4)),
        look.faint,
        r,
      )
    }
  }

  if (chart && chart.rows >= 6) {
    drawChartText(frame, canvas, chart, history, gpuHist, gpuLabel, phase, state, look)
  }
  if (heatRect) {
    drawCoreHeatText(frame, heatRect, snap, state, look)
  }
  if (resRect && resRect.rows >= 5) {
    drawResourcesText(frame, resRect, snap, look)
  }
  if (procRect && listH > 0) {
    drawProcessText(frame, procRect, procs, snap.mem.proc_count, procState, look, false)
  }
}

export function padOverviewValue(v: string, w: number) {
  return padStartWidth(v, w)
}
