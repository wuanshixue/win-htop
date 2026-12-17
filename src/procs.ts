import { type Frame, type Rect, setCell, text, truncate, widthOf } from "tui"
import { formatMiBShort, padEndWidth, padStartWidth, rightX } from "./format.ts"
import {
  type Inks,
  loadColor,
  type PixelCanvas,
  RAISED,
} from "./pixel.ts"
import type { ProcEntry, SortKey } from "./types.ts"

export interface ProcessListState {
  selectedPid: number
  selectedIndex: number
  scrollOffset: number
  sortKey: SortKey
  sortAsc: boolean
  filter: string
  filterActive: boolean
  lastRect: Rect | null
  lastHeaderRows: number
}

export function createProcessListState(): ProcessListState {
  return {
    selectedPid: -1,
    selectedIndex: 0,
    scrollOffset: 0,
    sortKey: "cpu",
    sortAsc: false,
    filter: "",
    filterActive: false,
    lastRect: null,
    lastHeaderRows: 3,
  }
}

export function filterAndSortProcs(
  procs: readonly ProcEntry[],
  filter: string,
  sortKey: SortKey,
  sortAsc: boolean,
): ProcEntry[] {
  const q = filter.trim().toLowerCase()
  const filtered: ProcEntry[] = []
  for (let i = 0; i < procs.length; i++) {
    const p = procs[i]
    if (!p) continue
    if (q.length > 0) {
      const nameMatch = p.name.toLowerCase().includes(q)
      const pidMatch = String(p.pid).includes(q)
      if (!nameMatch && !pidMatch) continue
    }
    filtered.push(p)
  }
  const dir = sortAsc ? 1 : -1
  filtered.sort((a, b) => {
    if (sortKey === "cpu") {
      if (a.cpu_pct !== b.cpu_pct) return (a.cpu_pct - b.cpu_pct) * dir
      if (a.mem_mb !== b.mem_mb) return b.mem_mb - a.mem_mb
      return a.pid - b.pid
    }
    if (sortKey === "mem") {
      if (a.mem_mb !== b.mem_mb) return (a.mem_mb - b.mem_mb) * dir
      if (a.cpu_pct !== b.cpu_pct) return b.cpu_pct - a.cpu_pct
      return a.pid - b.pid
    }
    if (sortKey === "pid") {
      return (a.pid - b.pid) * dir
    }
    const cmp = a.name.toLowerCase().localeCompare(b.name.toLowerCase())
    return cmp !== 0 ? cmp * dir : a.pid - b.pid
  })
  return filtered
}

export function syncProcessSelection(
  state: ProcessListState,
  rows: readonly ProcEntry[],
  visibleRows: number,
) {
  if (rows.length === 0) {
    state.selectedIndex = 0
    state.scrollOffset = 0
    state.selectedPid = -1
    return
  }
  if (state.selectedPid >= 0) {
    let found = -1
    for (let i = 0; i < rows.length; i++) {
      if (rows[i]?.pid === state.selectedPid) {
        found = i
        break
      }
    }
    if (found >= 0) {
      state.selectedIndex = found
    }
  }
  if (state.selectedIndex >= rows.length) {
    state.selectedIndex = rows.length - 1
  }
  if (state.selectedIndex < 0) {
    state.selectedIndex = 0
  }
  state.selectedPid = rows[state.selectedIndex]?.pid ?? -1
  const cap = Math.max(1, visibleRows)
  if (state.selectedIndex < state.scrollOffset) {
    state.scrollOffset = state.selectedIndex
  } else if (state.selectedIndex >= state.scrollOffset + cap) {
    state.scrollOffset = state.selectedIndex - cap + 1
  }
  const maxScroll = Math.max(0, rows.length - cap)
  if (state.scrollOffset > maxScroll) {
    state.scrollOffset = maxScroll
  }
  if (state.scrollOffset < 0) {
    state.scrollOffset = 0
  }
}

export function sortLabel(sortKey: SortKey, sortAsc: boolean) {
  const name =
    sortKey === "cpu" ? "CPU" : sortKey === "mem" ? "MEM" : sortKey === "pid" ? "PID" : "NAME"
  return `${name} ${sortAsc ? "▲" : "▼"}`
}

interface ProcColumns {
  pidX: number
  nameX: number
  nameW: number
  stateX: number
  cpuX: number
  barX: number
  barW: number
  memX: number
  memW: number
  thrX: number
  showBar: boolean
  showThr: boolean
}

function layoutProcColumns(rect: Rect): ProcColumns {
  const right = rect.x + rect.columns - 2
  const wide = rect.columns >= 82
  const showBar = rect.columns >= 68
  const showThr = wide
  const thrW = showThr ? 5 : 0
  const memW = rect.columns >= 60 ? 13 : 8
  const barW = showBar ? 10 : 0
  const cpuW = 6
  const stateW = 3
  const pidW = 6

  const thrX = showThr ? right - thrW : right
  const memX = (showThr ? thrX - 1 : right) - memW
  const barX = showBar ? memX - 2 - barW : memX
  const cpuX = (showBar ? barX - 1 : memX - 1) - cpuW
  const stateX = cpuX - 1 - stateW
  const pidX = rect.x + 2
  const nameX = pidX + pidW + 1
  const nameW = Math.max(6, stateX - 1 - nameX)

  return {
    pidX,
    nameX,
    nameW,
    stateX,
    cpuX,
    barX,
    barW,
    memX,
    memW,
    thrX,
    showBar,
    showThr,
  }
}

export function visibleProcRows(rect: Rect) {
  return Math.max(0, rect.rows - 4)
}

export function drawProcessPixels(
  canvas: PixelCanvas,
  rect: Rect,
  rows: readonly ProcEntry[],
  state: ProcessListState,
) {
  canvas.panel(rect)
  state.lastRect = rect
  state.lastHeaderRows = 3
  const vis = visibleProcRows(rect)
  syncProcessSelection(state, rows, vis)
  if (vis <= 0 || rows.length === 0) return

  const cols = layoutProcColumns(rect)
  const startY = rect.y + 3
  const end = Math.min(rows.length, state.scrollOffset + vis)
  for (let i = state.scrollOffset; i < end; i++) {
    const proc = rows[i]
    if (!proc) continue
    const y = startY + (i - state.scrollOffset)
    const selected = i === state.selectedIndex
    if (selected) {
      canvas.block(rect.x + 1, y * 2, rect.x + rect.columns - 1, (y + 1) * 2, RAISED)
    } else if (cols.showBar && cols.barW >= 4) {
      const share = Math.max(0, Math.min(1, proc.cpu_pct / 100))
      canvas.bar(cols.barX, y * 2 + 1, cols.barW, share, loadColor(share))
    }
  }
}

export function drawProcessText(
  frame: Frame,
  rect: Rect,
  rows: readonly ProcEntry[],
  totalOsProcs: number,
  state: ProcessListState,
  look: Inks,
  fullMode = false,
) {
  if (rect.rows < 4 || rect.columns < 30) return
  const cols = layoutProcColumns(rect)
  const right = rect.x + rect.columns

  // Panel title row
  const titleEnd = text(frame, rect.x + 2, rect.y + 1, "Processes", look.bold, rect)
  const countStr =
    state.filter.length > 0
      ? ` · ${rows.length}/${totalOsProcs}`
      : totalOsProcs > 0
        ? ` · ${totalOsProcs} total`
        : ""
  const countEnd = text(frame, titleEnd, rect.y + 1, countStr, look.faint, rect)
  const sortStr = ` · sort: ${sortLabel(state.sortKey, state.sortAsc)}`
  const sortEnd = text(frame, countEnd, rect.y + 1, sortStr, look.muted, rect)

  if (state.filter.length > 0 || state.filterActive) {
    const badge = ` /${state.filter}${state.filterActive ? "_" : ""} `
    const bx = rightX(right, badge, 2)
    if (bx > sortEnd + 1) {
      text(frame, bx, rect.y + 1, badge, look.tipAmber, rect)
    }
  } else if (rect.columns >= 76) {
    const hint = fullMode
      ? "↑↓ select · s sort · / filter · x kill"
      : "↑↓ select · s sort · / filter"
    const hx = rightX(right, hint, 2)
    if (hx > sortEnd + 2) {
      text(frame, hx, rect.y + 1, hint, look.faint, rect)
    }
  }

  // Column header row
  const hy = rect.y + 2
  const arrow = state.sortAsc ? "▲" : "▼"
  text(
    frame,
    cols.pidX,
    hy,
    padStartWidth(state.sortKey === "pid" ? `PID${arrow}` : "PID", 6),
    state.sortKey === "pid" ? look.blue : look.faint,
    rect,
  )
  text(
    frame,
    cols.nameX,
    hy,
    truncate(state.sortKey === "name" ? `NAME${arrow}` : "NAME", cols.nameW),
    state.sortKey === "name" ? look.blue : look.faint,
    rect,
  )
  text(frame, cols.stateX, hy, "ST", look.faint, rect)
  text(
    frame,
    cols.cpuX,
    hy,
    padStartWidth(state.sortKey === "cpu" ? `CPU%${arrow}` : "CPU%", 6),
    state.sortKey === "cpu" ? look.blue : look.faint,
    rect,
  )
  text(
    frame,
    cols.memX,
    hy,
    padStartWidth(state.sortKey === "mem" ? `MEM${arrow}` : "MEM", cols.memW),
    state.sortKey === "mem" ? look.teal : look.faint,
    rect,
  )
  if (cols.showThr) {
    text(frame, cols.thrX, hy, padStartWidth("THR", 5), look.faint, rect)
  }

  const vis = visibleProcRows(rect)
  if (rows.length === 0) {
    const emptyMsg =
      state.filter.length > 0
        ? `No processes match "${state.filter}"`
        : "Waiting for process telemetry..."
    text(frame, rect.x + 2, rect.y + 3, truncate(emptyMsg, rect.columns - 4), look.faint, rect)
    return
  }

  const startY = rect.y + 3
  const end = Math.min(rows.length, state.scrollOffset + vis)
  for (let i = state.scrollOffset; i < end; i++) {
    const proc = rows[i]
    if (!proc) continue
    const y = startY + (i - state.scrollOffset)
    const selected = i === state.selectedIndex

    if (selected) {
      for (let x = rect.x + 1; x < rect.x + rect.columns - 1; x++) {
        setCell(frame.cells, x, y, 0x20, look.tipPlain)
      }
      text(frame, rect.x + 1, y, "›", look.tipBlue, rect)
    }

    const plainInk = selected ? look.tipPlain : look.plain
    const boldInk = selected ? look.tip : look.bold
    const mutedInk = selected ? look.tipMuted : look.muted
    const faintInk = selected ? look.tipMuted : look.faint

    text(frame, cols.pidX, y, padStartWidth(String(proc.pid), 6), faintInk, rect)
    text(frame, cols.nameX, y, padEndWidth(proc.name, cols.nameW), selected ? boldInk : plainInk, rect)

    const st = proc.state || "S"
    const stGlyph = st === "R" ? "● R" : st === "T" ? "○ T" : "● S"
    const stInk =
      st === "R"
        ? selected
          ? look.tipGreen
          : look.green
        : st === "T"
          ? selected
            ? look.tipAmber
            : look.amber
          : faintInk
    text(frame, cols.stateX, y, stGlyph, stInk, rect)

    const cpuStr = `${proc.cpu_pct.toFixed(1)}%`
    const cpuInk =
      proc.cpu_pct >= 50
        ? selected
          ? look.tipRed
          : look.red
        : proc.cpu_pct >= 15
          ? selected
            ? look.tipAmber
            : look.amber
          : proc.cpu_pct >= 1
            ? selected
              ? look.tipBlue
              : look.blue
            : mutedInk
    text(frame, cols.cpuX, y, padStartWidth(cpuStr, 6), cpuInk, rect)

    if (selected && cols.showBar && cols.barW >= 4) {
      // Compact inline mini-bar text on selected row so RAISED background stays crisp
      const filled = Math.round(Math.max(0, Math.min(1, proc.cpu_pct / 100)) * cols.barW)
      const barTxt = "━".repeat(filled) + "─".repeat(Math.max(0, cols.barW - filled))
      text(frame, cols.barX, y, barTxt, filled > 0 ? look.tipBlue : look.tipFaint, rect)
    }

    const memStr =
      cols.memW >= 12
        ? `${formatMiBShort(proc.mem_mb).padStart(6)} ${proc.mem_pct.toFixed(1).padStart(4)}%`
        : formatMiBShort(proc.mem_mb)
    text(frame, cols.memX, y, padStartWidth(memStr, cols.memW), mutedInk, rect)

    if (cols.showThr) {
      text(frame, cols.thrX, y, padStartWidth(String(proc.threads), 5), faintInk, rect)
    }
  }

  // Subtle scrollbar indicator on right edge if more rows exist
  if (rows.length > vis && vis >= 2) {
    const thumbH = Math.max(1, Math.round((vis / rows.length) * vis))
    const maxScroll = Math.max(1, rows.length - vis)
    const thumbTop = Math.round((state.scrollOffset / maxScroll) * (vis - thumbH))
    const sx = rect.x + rect.columns - 1
    for (let r = 0; r < vis; r++) {
      const ch = r >= thumbTop && r < thumbTop + thumbH ? "┃" : "│"
      text(frame, sx, startY + r, ch, r >= thumbTop && r < thumbTop + thumbH ? look.muted : look.faint, rect)
    }
  }
}

export function hitTestProcessList(
  state: ProcessListState,
  x: number,
  y: number,
  rowCount: number,
): number {
  const rect = state.lastRect
  if (!rect) return -1
  if (x < rect.x || x >= rect.x + rect.columns) return -1
  const startY = rect.y + state.lastHeaderRows
  const vis = visibleProcRows(rect)
  if (y < startY || y >= startY + vis) return -1
  const idx = state.scrollOffset + (y - startY)
  return idx >= 0 && idx < rowCount ? idx : -1
}

export function isPointerOverProcessList(state: ProcessListState, x: number, y: number): boolean {
  const rect = state.lastRect
  if (!rect) return false
  return x >= rect.x && x < rect.x + rect.columns && y >= rect.y && y < rect.y + rect.rows
}

export function procWidthCheck(s: string) {
  return widthOf(s)
}
