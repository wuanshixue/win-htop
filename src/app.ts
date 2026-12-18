import {
  type Frame,
  type Key,
  matchesShortcut,
  type Rect,
  runApp,
  split,
  type TerminalInput,
  text,
  truncate,
  widthOf,
} from "tui"
import {
  createInitialSnapshot,
  killProcessByPid,
  type NativeMetricsProvider,
  openRepoInBrowser,
  startCollector,
} from "./collector.ts"
import {
  formatDateOnly,
  formatLocalDateTime,
  formatTimeOnly,
  formatUptime,
  rightX,
  shortenCpuModel,
  shortenGpuName,
} from "./format.ts"
import { createPixelCanvas, type Inks, makeInks } from "./pixel.ts"
import {
  createProcessListState,
  filterAndSortProcs,
  hitTestProcessList,
  isPointerOverProcessList,
  syncProcessSelection,
  visibleProcRows,
} from "./procs.ts"
import {
  type CollectorStatus,
  createHistoryStore,
  type MetricsSnapshot,
  type ProcEntry,
  pushSnapshotHistory,
  seedSnapshotHistory,
  type SortKey,
  type TabId,
} from "./types.ts"
import { renderCoresGpuTab } from "./views/cores-gpu.ts"
import { createOverviewState, renderOverview } from "./views/overview.ts"
import { renderProcessesTab } from "./views/processes.ts"
import { createWindowsTerminalOutput } from "./win-tty.ts"

const TICK_MS = 1000
const TAB_ORDER: readonly TabId[] = ["overview", "processes", "cores"]
const SORT_ORDER: readonly SortKey[] = ["cpu", "mem", "pid", "name"]

interface TabHit {
  id: TabId
  x0: number
  x1: number
  y: number
}

interface RepoHit {
  x0: number
  x1: number
  y: number
}

export interface DashboardController {
  view: (frame: Frame) => void
  onKey: (key: Key) => boolean
  ingestSnapshot: (snap: MetricsSnapshot, status?: CollectorStatus) => void
  setStatus: (status: CollectorStatus, detail?: string) => void
  setTab: (tab: TabId) => void
  getTab: () => TabId
  getSnapshot: () => MetricsSnapshot
}

export interface ControllerOptions {
  initialSnapshot?: MetricsSnapshot
  onQuit?: () => void
  onKillPid?: (pid: number, onDone: (ok: boolean, message: string) => void) => void
  openRepoUrl?: () => boolean
}

export function createDashboardController(options: ControllerOptions = {}): DashboardController {
  const canvas = createPixelCanvas()
  const overviewState = createOverviewState()
  const procState = createProcessListState()
  const history = createHistoryStore()

  let snap: MetricsSnapshot = options.initialSnapshot ?? createInitialSnapshot()
  let collectorStatus: CollectorStatus = options.initialSnapshot ? "live" : "starting"
  let statusDetail = ""
  let activeTab: TabId = "overview"
  let selectedGpuIndex = 0
  let paused = false
  let pendingKill: ProcEntry | null = null
  let toastText = ""
  let toastUntil = 0
  let toastOk = true
  let lastTickTime = 0
  let phase = 0
  let inks: Inks | null = null
  let lastSortedProcs: ProcEntry[] = []
  let tabHits: TabHit[] = []
  let repoHit: RepoHit | null = null
  let seededLive = false

  // Seed initial baseline so charts render cleanly from frame 0
  seedSnapshotHistory(history, snap, TICK_MS)
  if (options.initialSnapshot) {
    seededLive = true
  }
  lastSortedProcs = filterAndSortProcs(snap.procs, procState.filter, procState.sortKey, procState.sortAsc)

  function showToast(message: string, ok: boolean, durationMs = 4000) {
    toastText = message
    toastOk = ok
    toastUntil = Date.now() + durationMs
  }

  function triggerOpenRepo() {
    const opener = options.openRepoUrl ?? openRepoInBrowser
    const ok = opener()
    showToast(
      ok ? "Opened github.com/wuanshixue/win-htop" : "Failed to open github.com/wuanshixue/win-htop",
      ok,
      2500,
    )
  }

  function refreshSortedProcs() {
    lastSortedProcs = filterAndSortProcs(
      snap.procs,
      procState.filter,
      procState.sortKey,
      procState.sortAsc,
    )
    const vis = procState.lastRect ? visibleProcRows(procState.lastRect) : 10
    syncProcessSelection(procState, lastSortedProcs, vis)
  }

  function ingestSnapshot(next: MetricsSnapshot, status?: CollectorStatus) {
    if (status) {
      collectorStatus = status
    }
    if (paused) {
      return
    }
    snap = next
    if (snap.gpus.length === 0) {
      selectedGpuIndex = 0
    } else if (selectedGpuIndex >= snap.gpus.length) {
      selectedGpuIndex = 0
    }
    if (!seededLive) {
      seededLive = true
      seedSnapshotHistory(history, next, TICK_MS)
    } else {
      pushSnapshotHistory(history, next)
    }
    lastTickTime = Date.now()
    refreshSortedProcs()
  }

  function setSort(key: SortKey) {
    if (procState.sortKey === key) {
      procState.sortAsc = !procState.sortAsc
    } else {
      procState.sortKey = key
      procState.sortAsc = key === "pid" || key === "name"
    }
    refreshSortedProcs()
  }

  function moveSelection(delta: number) {
    if (lastSortedProcs.length === 0) return
    const nextIdx = Math.max(0, Math.min(lastSortedProcs.length - 1, procState.selectedIndex + delta))
    procState.selectedIndex = nextIdx
    procState.selectedPid = lastSortedProcs[nextIdx]?.pid ?? -1
    const vis = procState.lastRect ? visibleProcRows(procState.lastRect) : 10
    syncProcessSelection(procState, lastSortedProcs, vis)
  }

  function renderHeader(frame: Frame, header: Rect, look: Inks) {
    const cols = frame.rect.columns
    tabHits = []
    repoHit = null

    // Right side of Row 0 first so left side knows exact available width
    const rateTxt = frame.time > 1000 && frame.fps > 0 ? `${Math.min(60, frame.fps)} fps` : ""
    const liveClock = paused
      ? formatTimeOnly(snap.local_time)
      : formatTimeOnly(snap.local_time || formatLocalDateTime(new Date()))
    const statusWord = paused
      ? "Paused"
      : collectorStatus === "live"
        ? "Live"
        : collectorStatus === "starting"
          ? "Starting"
          : "Fallback"
    const statusDot = paused
      ? "⏸"
      : Math.floor(frame.time / 600) % 2 === 0
        ? "●"
        : "○"
    const statusDotInk =
      paused || collectorStatus !== "live" ? look.bareAmber : look.bareGreen

    let rightCursor = cols - 2
    if (rateTxt.length > 0) {
      const rx = rightCursor - widthOf(rateTxt)
      text(frame, rx, header.y, rateTxt, look.bareFaint, header)
      rightCursor = rx - 2
    }
    const clockX = rightCursor - widthOf(liveClock)
    text(frame, clockX, header.y, liveClock, look.bareText, header)
    rightCursor = clockX - 2

    const statusX = rightCursor - widthOf(statusWord)
    text(frame, statusX, header.y, statusWord, look.bare, header)
    const dotX = statusX - 2
    text(frame, dotX, header.y, statusDot, statusDotInk, header)
    const tabsLimit = dotX - 2

    // Left side of Row 0: Brand + clickable GitHub pill + Hostname + Nav Tabs
    let x = text(frame, 2, header.y, "win-htop", look.bareWhite, header)
    const ghLabel = cols >= 95 ? " GitHub ↗ " : " GH ↗ "
    const ghW = widthOf(ghLabel)
    const gx = x + 1
    if (gx + ghW < tabsLimit) {
      const ptr = frame.pointer
      const ghHovered =
        ptr !== null && ptr.y === header.y && ptr.x >= gx && ptr.x < gx + ghW
      text(frame, gx, header.y, ghLabel, ghHovered ? look.tipBlue : look.tipPlain, header)
      repoHit = { x0: gx, x1: gx + ghW, y: header.y }
      x = gx + ghW
    }

    const hostTxt = ` / ${snap.hostname}`
    const maxHost =
      cols >= 110
        ? Math.min(28, Math.floor(cols * 0.25))
        : Math.max(0, Math.min(18, tabsLimit - x - 25))
    if (maxHost >= 6) {
      x = text(frame, x, header.y, truncate(hostTxt, maxHost), look.bare, header)
    }

    // Nav tabs in middle of Row 0
    const fullTabs: readonly { id: TabId; label: string; short: string }[] = [
      { id: "overview", label: "Overview", short: "1:Ov" },
      { id: "processes", label: "Processes", short: "2:Proc" },
      { id: "cores", label: "Cores & GPU", short: "3:Core" },
    ]
    const tabGap = cols >= 95 ? 3 : 2
    const useShort = tabsLimit - (x + tabGap) < 36
    let tx = x + tabGap
    for (let i = 0; i < fullTabs.length; i++) {
      const t = fullTabs[i]
      if (!t) continue
      const label = useShort ? t.short : t.label
      const active = activeTab === t.id
      const shown = active ? ` ${label} ` : label
      const w = widthOf(shown)
      if (tx + w > tabsLimit) break
      text(frame, tx, header.y, shown, active ? look.tip : look.bare, header)
      tabHits.push({ id: t.id, x0: tx, x1: tx + w, y: header.y })
      tx += w + 2
    }

    // Row 1: Subtle info strip — ALWAYS displays Intranet IP, NIC, Boot Time, Uptime, Date & Hardware
    const y1 = header.y + 1
    if (header.rows >= 2) {
      const ipStr = `IP ${snap.ip.ipv4}`
      const nicStr = snap.ip.iface ? ` (${snap.ip.iface})` : ""
      const bootShort = formatTimeOnly(snap.boot_time)
      const upStr = `Boot ${bootShort} · Up ${formatUptime(snap.uptime_sec)}`
      const dateStr = formatDateOnly(snap.local_time)

      let rx1 = cols - 2
      // Right hardware/latency note when room permits
      const hwNote =
        cols >= 120
          ? `${shortenCpuModel(snap.cpu.model)} · ${snap.gpu.available ? shortenGpuName(snap.gpu.name) : "No GPU"}${snap.collect_ms > 0 ? ` · ${snap.collect_ms.toFixed(1)}ms` : ""}`
          : ""
      if (hwNote.length > 0) {
        const hwCut = truncate(hwNote, Math.floor(cols * 0.4))
        const hwX = rx1 - widthOf(hwCut)
        text(frame, hwX, y1, hwCut, look.bareFaint, header)
        rx1 = hwX - 2
      }

      let x1 = text(frame, 2, y1, ipStr, look.bareBlue, header)
      if (nicStr && x1 + widthOf(nicStr) + 24 < rx1) {
        x1 = text(frame, x1, y1, nicStr, look.bareFaint, header)
      }
      if (x1 + 4 < rx1) {
        x1 = text(frame, x1 + 1, y1, "·", look.bareFaint, header)
        x1 = text(frame, x1 + 1, y1, truncate(upStr, Math.max(0, rx1 - x1 - 2)), look.bareGreen, header)
      }
      if (x1 + widthOf(dateStr) + 4 < rx1) {
        x1 = text(frame, x1 + 1, y1, "·", look.bareFaint, header)
        text(frame, x1 + 1, y1, dateStr, look.bareFaint, header)
      }
    }
  }

  function renderFooter(frame: Frame, footer: Rect, look: Inks) {
    const now = Date.now()
    if (pendingKill !== null) {
      const prompt = `Terminate PID ${pendingKill.pid} (${pendingKill.name})? Press [y] to confirm, any other key to cancel`
      text(frame, 2, footer.y, truncate(prompt, footer.columns - 4), look.bareAmber, footer)
      return
    }
    if (procState.filterActive) {
      const prompt = `Filter processes: /${procState.filter}_   (Enter apply · Esc clear)`
      text(frame, 2, footer.y, truncate(prompt, footer.columns - 4), look.bareAmber, footer)
      return
    }
    if (toastText.length > 0 && now < toastUntil) {
      text(
        frame,
        2,
        footer.y,
        truncate(toastText, footer.columns - 4),
        toastOk ? look.bareGreen : look.bareRed,
        footer,
      )
      return
    }
    if (collectorStatus === "fallback") {
      const reason =
        statusDetail.length > 0
          ? statusDetail
          : "win-metricsd.exe not found (keep beside win-htop.exe)"
      const msg = `Fallback mode: ${reason} · GPU/Procs/Net unavailable · q quit`
      text(frame, 2, footer.y, truncate(msg, footer.columns - 4), look.bareAmber, footer)
      return
    }
    const multiGpu = snap.gpus.length >= 2
    const hint =
      footer.columns >= 100
        ? multiGpu
          ? "1-3 tabs · ↑↓ select · s/c/m/p/n sort · / filter · x kill · v gpu · g GitHub · Space pause · q quit"
          : "1-3 tabs · ↑↓ select · s/c/m/p/n sort · / filter · x kill · g GitHub · Space pause · q quit"
        : multiGpu
          ? "1-3 · ↑↓ · s sort · / filter · x kill · v gpu · g GH · q quit"
          : "1-3 tabs · ↑↓ · s sort · / filter · x kill · g GH · Space · q quit"
    text(frame, 2, footer.y, truncate(hint, footer.columns - 4), look.bareFaint, footer)
  }

  function view(frame: Frame) {
    inks ??= makeInks(frame)
    const look = inks
    const { columns, rows } = frame.rect
    if (columns < 20 || rows < 10) {
      text(frame, 1, 1, "Terminal too small (min 20x10)", look.bare)
      return
    }

    if (!paused && lastTickTime > 0) {
      const elapsed = Math.max(0, Date.now() - lastTickTime)
      phase = Math.min(0.98, elapsed / TICK_MS)
    }

    canvas.begin(columns, rows)

    const [header, bodyArea, footer] = split(frame.rect, "rows", [2, -1, 1])
    if (!header || !bodyArea || !footer) return
    const body: Rect = {
      x: 1,
      y: bodyArea.y,
      columns: Math.max(10, columns - 2),
      rows: bodyArea.rows,
    }

    if (activeTab === "overview") {
      renderOverview(
        frame,
        body,
        canvas,
        snap,
        history,
        phase,
        lastSortedProcs,
        procState,
        overviewState,
        look,
        selectedGpuIndex,
      )
    } else if (activeTab === "processes") {
      renderProcessesTab(frame, body, canvas, snap, lastSortedProcs, procState, look)
    } else {
      renderCoresGpuTab(frame, body, canvas, snap, look, selectedGpuIndex)
    }

    renderHeader(frame, header, look)
    renderFooter(frame, footer, look)
  }

  function onKey(key: Key): boolean {
    if (matchesShortcut(key, "ctrl+c")) {
      options.onQuit?.()
      return true
    }

    // Handle mouse interactions
    if (key.name === "mouse" && key.mouse) {
      const m = key.mouse
      if (m.action === "press" && m.button === "left") {
        // Click top-left GitHub repo pill
        if (repoHit !== null && m.y === repoHit.y && m.x >= repoHit.x0 && m.x < repoHit.x1) {
          triggerOpenRepo()
          return true
        }
        // Click header tab pills
        for (let i = 0; i < tabHits.length; i++) {
          const hit = tabHits[i]
          if (hit && m.y === hit.y && m.x >= hit.x0 && m.x < hit.x1) {
            activeTab = hit.id
            pendingKill = null
            return true
          }
        }
        // Click process row
        if (activeTab === "overview" || activeTab === "processes") {
          const idx = hitTestProcessList(procState, m.x, m.y, lastSortedProcs.length)
          if (idx >= 0) {
            procState.selectedIndex = idx
            procState.selectedPid = lastSortedProcs[idx]?.pid ?? -1
            return true
          }
        }
      } else if (m.action === "scroll-up" || m.action === "scroll-down") {
        if (
          (activeTab === "overview" || activeTab === "processes") &&
          isPointerOverProcessList(procState, m.x, m.y)
        ) {
          moveSelection(m.action === "scroll-up" ? -3 : 3)
          return true
        }
      }
      return false
    }

    // Kill confirmation modal
    if (pendingKill !== null) {
      const target = pendingKill
      pendingKill = null
      if (key.name === "char" && (key.text === "y" || key.text === "Y") && key.alone) {
        const killer = options.onKillPid ?? killProcessByPid
        showToast(`Terminating PID ${target.pid} (${target.name})...`, true, 2000)
        killer(target.pid, (ok, msg) => {
          showToast(msg, ok, 4500)
        })
      } else {
        showToast("Terminate canceled", true, 1800)
      }
      return true
    }

    // Inline filter input mode
    if (procState.filterActive) {
      if (key.name === "escape") {
        procState.filter = ""
        procState.filterActive = false
        refreshSortedProcs()
        return true
      }
      if (key.name === "enter") {
        procState.filterActive = false
        refreshSortedProcs()
        return true
      }
      if (key.name === "backspace") {
        procState.filter = procState.filter.slice(0, -1)
        refreshSortedProcs()
        return true
      }
      if (key.name === "char" && !key.ctrl && !key.alt && key.text.length > 0) {
        procState.filter += key.text
        refreshSortedProcs()
        return true
      }
      if (key.name === "paste" && key.text.length > 0) {
        procState.filter += key.text.replace(/[\r\n]/g, "")
        refreshSortedProcs()
        return true
      }
      return true
    }

    // Global shortcuts
    if (matchesShortcut(key, "q") && key.alone) {
      options.onQuit?.()
      return true
    }
    if (key.name === "escape" && procState.filter.length > 0) {
      procState.filter = ""
      refreshSortedProcs()
      return true
    }
    if (key.name === "tab") {
      const cur = TAB_ORDER.indexOf(activeTab)
      const next = (cur + (key.shift ? TAB_ORDER.length - 1 : 1)) % TAB_ORDER.length
      activeTab = TAB_ORDER[next] ?? "overview"
      return true
    }
    if (key.name === "char" && key.alone && !key.ctrl && !key.alt) {
      if (key.text === "1") {
        activeTab = "overview"
        return true
      }
      if (key.text === "2") {
        activeTab = "processes"
        return true
      }
      if (key.text === "3") {
        activeTab = "cores"
        return true
      }
      if (key.text === " ") {
        paused = !paused
        showToast(paused ? "Paused telemetry updates" : "Resumed live updates", true, 1800)
        return true
      }
      if (key.text === "/") {
        procState.filterActive = true
        return true
      }
      if (key.text === "s") {
        const cur = SORT_ORDER.indexOf(procState.sortKey)
        const next = SORT_ORDER[(cur + 1) % SORT_ORDER.length] ?? "cpu"
        procState.sortKey = next
        procState.sortAsc = next === "pid" || next === "name"
        refreshSortedProcs()
        return true
      }
      if (key.text === "S") {
        procState.sortAsc = !procState.sortAsc
        refreshSortedProcs()
        return true
      }
      if (key.text === "g" || key.text === "G") {
        triggerOpenRepo()
        return true
      }
      if ((key.text === "v" || key.text === "V") && snap.gpus.length >= 2) {
        selectedGpuIndex = (selectedGpuIndex + 1) % snap.gpus.length
        const g = snap.gpus[selectedGpuIndex]
        if (g) {
          showToast(`Selected GPU ${g.index} · ${shortenGpuName(g.name)}`, true, 2200)
        }
        return true
      }
      if (key.text === "c") {
        setSort("cpu")
        return true
      }
      if (key.text === "m") {
        setSort("mem")
        return true
      }
      if (key.text === "p") {
        setSort("pid")
        return true
      }
      if (key.text === "n") {
        setSort("name")
        return true
      }
      if (key.text === "j") {
        moveSelection(1)
        return true
      }
      if (key.text === "k") {
        moveSelection(-1)
        return true
      }
      if (key.text === "x") {
        const target = lastSortedProcs[procState.selectedIndex]
        if (target) {
          pendingKill = target
          return true
        }
      }
    }

    if (key.name === "f9") {
      const target = lastSortedProcs[procState.selectedIndex]
      if (target) {
        pendingKill = target
        return true
      }
    }
    if (key.name === "down") {
      moveSelection(1)
      return true
    }
    if (key.name === "up") {
      moveSelection(-1)
      return true
    }
    if (key.name === "pagedown") {
      moveSelection(10)
      return true
    }
    if (key.name === "pageup") {
      moveSelection(-10)
      return true
    }
    if (key.name === "home") {
      moveSelection(-100000)
      return true
    }
    if (key.name === "end") {
      moveSelection(100000)
      return true
    }
    return false
  }

  return {
    view,
    onKey,
    ingestSnapshot,
    setStatus(status: CollectorStatus, detail?: string) {
      collectorStatus = status
      if (detail !== undefined) {
        statusDetail = detail
      }
    },
    setTab(tab: TabId) {
      activeTab = tab
    },
    getTab() {
      return activeTab
    },
    getSnapshot() {
      return snap
    },
  }
}

export interface StartAppHooks {
  input?: TerminalInput
  nativeMetrics?: NativeMetricsProvider
  openRepoUrl?: () => boolean
  onBeforeStart?: () => void
  onAfterStart?: () => void
  onBeforeExit?: () => void
}

export function startWinHtop(hooks: StartAppHooks = {}) {
  hooks.onBeforeStart?.()

  const output = createWindowsTerminalOutput(250)
  let exiting = false
  let appHandle: ReturnType<typeof runApp> | null = null
  let exitTimer: ReturnType<typeof setTimeout> | null = null

  function shutdown(code = 0) {
    if (exiting) return
    exiting = true
    if (exitTimer !== null) {
      clearTimeout(exitTimer)
      exitTimer = null
    }
    collector.stop()
    output.dispose()
    try {
      appHandle?.stop()
    } catch {
      // ignore
    }
    hooks.onBeforeExit?.()
    process.exit(code)
  }

  const controller = createDashboardController({
    onQuit: () => shutdown(0),
    openRepoUrl: hooks.openRepoUrl,
  })

  const collector = startCollector(
    {
      onSnapshot: (snap, status) => {
        controller.ingestSnapshot(snap, status)
      },
      onStatus: (status, detail) => {
        controller.setStatus(status, detail)
      },
    },
    TICK_MS,
    hooks.nativeMetrics,
  )

  const colors = process.env.NO_COLOR ? "none" : "truecolor"
  appHandle = runApp({
    fps: 60,
    mouse: true,
    colors,
    input: hooks.input,
    output,
    view: controller.view,
    keys: controller.onKey,
    onSignal: () => {
      collector.stop()
      output.dispose()
      hooks.onBeforeExit?.()
    },
  })

  hooks.onAfterStart?.()

  // Optional deterministic auto-exit for automated smoke tests
  const autoExitEnv = process.env.WIN_HTOP_EXIT_AFTER_MS
  if (autoExitEnv) {
    const ms = Number.parseInt(autoExitEnv, 10)
    if (Number.isFinite(ms) && ms > 0) {
      exitTimer = setTimeout(() => shutdown(0), ms)
    }
  }
}
