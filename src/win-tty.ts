import type { TerminalOutput } from "tui"

export interface ManagedTerminalOutput extends TerminalOutput {
  dispose: () => void
}

/**
 * Wraps process.stdout to work around scriptc@0.5.2 omitting SIGWINCH/resize
 * notifications on Windows: forwards native resize events (Node.js 24) AND
 * polls live GetConsoleScreenBufferInfo dimensions every 250ms, deduplicated.
 */
export function createWindowsTerminalOutput(pollMs = 250): ManagedTerminalOutput {
  const listeners: (() => void)[] = []
  let lastCols = process.stdout.columns || 80
  let lastRows = process.stdout.rows || 24
  let pollTimer: ReturnType<typeof setInterval> | null = null
  let nativeAttached = false

  function emitIfChanged() {
    const cols = process.stdout.columns || 80
    const rows = process.stdout.rows || 24
    if (cols === lastCols && rows === lastRows) {
      return
    }
    lastCols = cols
    lastRows = rows
    const snapshot = listeners.slice()
    for (let i = 0; i < snapshot.length; i++) {
      snapshot[i]?.()
    }
  }

  const onNativeResize = () => {
    emitIfChanged()
  }

  function startWatching() {
    if (!nativeAttached && process.stdout.isTTY) {
      process.stdout.on("resize", onNativeResize)
      nativeAttached = true
    }
    if (pollTimer === null && process.stdout.isTTY) {
      lastCols = process.stdout.columns || 80
      lastRows = process.stdout.rows || 24
      pollTimer = setInterval(emitIfChanged, pollMs)
    }
  }

  function stopWatching() {
    if (pollTimer !== null) {
      clearInterval(pollTimer)
      pollTimer = null
    }
    if (nativeAttached) {
      process.stdout.off("resize", onNativeResize)
      nativeAttached = false
    }
  }

  return {
    get isTTY() {
      return process.stdout.isTTY
    },
    get columns() {
      return process.stdout.columns
    },
    get rows() {
      return process.stdout.rows
    },
    write(bytes: Uint8Array | string) {
      return process.stdout.write(bytes)
    },
    on(event: "resize", listener: () => void) {
      if (event !== "resize") return
      if (!listeners.includes(listener)) {
        listeners.push(listener)
      }
      startWatching()
    },
    off(event: "resize", listener: () => void) {
      if (event !== "resize") return
      const idx = listeners.indexOf(listener)
      if (idx >= 0) {
        listeners.splice(idx, 1)
      }
      if (listeners.length === 0) {
        stopWatching()
      }
    },
    removeListener(event: "resize", listener: () => void) {
      if (event !== "resize") return
      const idx = listeners.indexOf(listener)
      if (idx >= 0) {
        listeners.splice(idx, 1)
      }
      if (listeners.length === 0) {
        stopWatching()
      }
    },
    dispose() {
      listeners.length = 0
      stopWatching()
    },
  }
}
