import type { TerminalInput } from "tui"
import { startWinHtop } from "./app.ts"
import type { NativeMetricsProvider } from "./collector.ts"

declare function winConsoleSave(): number
declare function winConsoleIsTty(): number
declare function winConsoleEnableVt(): number
declare function winConsoleSetRaw(enable: number): number
declare function winConsoleStartInput(): number
declare function winConsolePollByte(): number
declare function winConsoleRestore(): void
declare function winConsoleIsStandalone(): number
declare function winConsoleRelaunchPwsh(): number
declare function winConsoleOpenRepo(): number

declare function winMetricsStart(intervalMs: number, maxProcs: number): number
declare function winMetricsStop(): void
declare function winMetricsTakeSnapshot(): number
declare function winMetricsReadU32(): number

function hasNoRelaunchArg(): boolean {
  const argv = process.argv
  if (!Array.isArray(argv)) return false
  for (let i = 2; i < argv.length; i++) {
    if (argv[i] === "--no-relaunch") return true
  }
  return false
}

function maybeRelaunchFromExplorer(): void {
  if (process.env.WIN_HTOP_NO_RELAUNCH === "1") return
  if (process.env.WT_SESSION !== undefined && process.env.WT_SESSION !== "") return
  if (process.env.WIN_HTOP_EXIT_AFTER_MS !== undefined && process.env.WIN_HTOP_EXIT_AFTER_MS !== "") return
  if (hasNoRelaunchArg()) return
  if (winConsoleIsTty() === 0 || winConsoleIsStandalone() !== 1) return

  if (winConsoleRelaunchPwsh() !== 0) {
    process.exit(0)
  }
}

maybeRelaunchFromExplorer()

/**
 * Threaded Win32 TerminalInput backed by ReadFile() in native/win_console.c.
 * Avoids scriptc@0.5.2's blocking read(0) on FILE_TYPE_CHAR consoles where
 * non-character INPUT_RECORDs (FOCUS/WINDOW_BUFFER_SIZE/key-up) stall the loop.
 */
function createNativeTerminalInput(): TerminalInput & { dispose: () => void } {
  const listeners: ((chunk: Uint8Array) => void)[] = []
  const scratch = new Uint8Array(4096)
  let timer: ReturnType<typeof setInterval> | null = null
  let paused = true

  function stopPolling() {
    if (timer !== null) {
      clearInterval(timer)
      timer = null
    }
  }

  function drain() {
    if (paused || listeners.length === 0) return
    let count = 0
    while (count < scratch.length) {
      const b = winConsolePollByte()
      if (b === -1) break
      if (b === -2) {
        if (count === 0) {
          stopPolling()
          return
        }
        break
      }
      scratch[count++] = b & 0xff
    }
    if (count > 0) {
      const chunk = scratch.slice(0, count)
      const snap = listeners.slice()
      for (let i = 0; i < snap.length; i++) {
        snap[i]?.(chunk)
      }
    }
  }

  function startPolling() {
    winConsoleStartInput()
    if (timer === null) {
      timer = setInterval(drain, 16)
    }
  }

  return {
    get isTTY() {
      return winConsoleIsTty() !== 0
    },
    setRawMode(mode: boolean) {
      winConsoleSetRaw(mode ? 1 : 0)
    },
    on(event: "data", listener: (chunk: Uint8Array) => void) {
      if (event !== "data") return
      if (!listeners.includes(listener)) {
        listeners.push(listener)
      }
      if (!paused) {
        startPolling()
      }
    },
    off(event: "data", listener: (chunk: Uint8Array) => void) {
      if (event !== "data") return
      const idx = listeners.indexOf(listener)
      if (idx >= 0) listeners.splice(idx, 1)
      if (listeners.length === 0) stopPolling()
    },
    removeListener(event: "data", listener: (chunk: Uint8Array) => void) {
      if (event !== "data") return
      const idx = listeners.indexOf(listener)
      if (idx >= 0) listeners.splice(idx, 1)
      if (listeners.length === 0) stopPolling()
    },
    resume() {
      paused = false
      startPolling()
    },
    pause() {
      paused = true
      stopPolling()
    },
    dispose() {
      paused = true
      listeners.length = 0
      stopPolling()
    },
  }
}

function createEmbeddedNativeMetrics(): NativeMetricsProvider {
  const decoder = new TextDecoder("utf-8")
  let running = false

  return {
    start(intervalMs: number, maxProcs: number) {
      const ok = winMetricsStart(intervalMs, maxProcs) !== 0
      running = ok
      return ok
    },
    stop() {
      if (!running) return
      running = false
      winMetricsStop()
    },
    pollSnapshotJson() {
      if (!running) return null
      const len = winMetricsTakeSnapshot()
      if (len <= 0) return null
      const buf = new Uint8Array(len)
      const words = (len + 3) >> 2
      let offset = 0
      for (let i = 0; i < words; i++) {
        const w = winMetricsReadU32()
        if (offset < len) buf[offset++] = w & 0xff
        if (offset < len) buf[offset++] = (w >>> 8) & 0xff
        if (offset < len) buf[offset++] = (w >>> 16) & 0xff
        if (offset < len) buf[offset++] = (w >>> 24) & 0xff
      }
      return decoder.decode(buf)
    },
  }
}

const nativeInput = createNativeTerminalInput()
const embeddedMetrics = createEmbeddedNativeMetrics()

startWinHtop({
  input: nativeInput,
  nativeMetrics: embeddedMetrics,
  openRepoUrl: () => winConsoleOpenRepo() !== 0,
  onBeforeStart: () => {
    winConsoleSave()
    winConsoleEnableVt()
  },
  onBeforeExit: () => {
    embeddedMetrics.stop()
    nativeInput.dispose()
    winConsoleRestore()
  },
})
