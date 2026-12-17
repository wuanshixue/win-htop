import { type Frame, type Rect, setCell } from "tui"

// Exact Vercel/Linear observability palette from vercel-labs/tui examples/dashboard.ts
export const UPPER = 0x2580
export const SMOOTH = 0x1000000
const BAYER = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5]

export const PANEL = 0x0a0a0a
export const RAISED = 0x1f1f1f
export const GRID = 0x1a1a1a
export const WHITE = 0xffffff
export const TEXT = 0xededed
export const MUTED = 0xa1a1a1
export const FAINT = 0x6e6e6e
export const BLUE = 0x52a8ff
export const TEAL = 0x0ac7b4
export const GREEN = 0x62c073
export const AMBER = 0xffb224
export const RED = 0xff6166
export const CROSSHAIR = 0x6f6f8c

export function mix(from: number, to: number, share: number) {
  const s = share <= 0 ? 0 : share >= 1 ? 1 : share
  const red = (from >> 16) & 255
  const green = (from >> 8) & 255
  const blue = from & 255
  return (
    (Math.round(red + (((to >> 16) & 255) - red) * s) << 16) |
    (Math.round(green + (((to >> 8) & 255) - green) * s) << 8) |
    Math.round(blue + ((to & 255) - blue) * s)
  )
}

export function hex(color: number): `#${string}` {
  return `#${color.toString(16).padStart(6, "0")}` as `#${string}`
}

export function ink(frame: Frame, fg: number, bg: number, bold = false) {
  return frame.styles.style({ fg: hex(fg), bg: hex(bg), bold })
}

export function makeInks(frame: Frame) {
  return {
    plain: ink(frame, TEXT, PANEL),
    bold: ink(frame, WHITE, PANEL, true),
    muted: ink(frame, MUTED, PANEL),
    faint: ink(frame, FAINT, PANEL),
    blue: ink(frame, BLUE, PANEL),
    teal: ink(frame, TEAL, PANEL),
    green: ink(frame, GREEN, PANEL),
    amber: ink(frame, AMBER, PANEL),
    red: ink(frame, RED, PANEL),
    tip: ink(frame, WHITE, RAISED, true),
    tipPlain: ink(frame, TEXT, RAISED),
    tipMuted: ink(frame, MUTED, RAISED),
    tipFaint: ink(frame, FAINT, RAISED),
    tipBlue: ink(frame, BLUE, RAISED),
    tipTeal: ink(frame, TEAL, RAISED),
    tipGreen: ink(frame, GREEN, RAISED),
    tipAmber: ink(frame, AMBER, RAISED),
    tipRed: ink(frame, RED, RAISED),
    bareWhite: frame.styles.style({ fg: hex(WHITE), bold: true }),
    bareText: frame.styles.style({ fg: hex(TEXT) }),
    bare: frame.styles.style({ fg: hex(MUTED) }),
    bareFaint: frame.styles.style({ fg: hex(FAINT) }),
    bareGreen: frame.styles.style({ fg: hex(GREEN) }),
    bareAmber: frame.styles.style({ fg: hex(AMBER) }),
    bareRed: frame.styles.style({ fg: hex(RED) }),
    bareBlue: frame.styles.style({ fg: hex(BLUE) }),
    bareTeal: frame.styles.style({ fg: hex(TEAL) }),
  }
}

export type Inks = ReturnType<typeof makeInks>

export function loadColor(fraction: number) {
  return fraction > 0.8 ? RED : fraction > 0.66 ? AMBER : BLUE
}

export function tempColor(tempC: number | null) {
  if (tempC === null || !Number.isFinite(tempC)) return FAINT
  if (tempC >= 85) return RED
  if (tempC >= 72) return AMBER
  if (tempC >= 55) return BLUE
  return GREEN
}

export function tempInk(tempC: number | null, look: Inks) {
  if (tempC === null || !Number.isFinite(tempC)) return look.faint
  if (tempC >= 85) return look.red
  if (tempC >= 72) return look.amber
  if (tempC >= 55) return look.blue
  return look.green
}

export function warmth(value: number) {
  const v = value <= 0 ? 0 : value >= 1 ? 1 : value
  return v < 0.7
    ? mix(0x10202e, BLUE, v / 0.7)
    : mix(BLUE, 0xe6f2ff, ((v - 0.7) / 0.3) * 0.7)
}

// 3x5 pixel glyphs: 0-9 exact from dashboard.ts, plus %, K, M, G, B, T, -, N, /, A
const DIGIT_GLYPHS: readonly (readonly number[])[] = [
  [7, 5, 5, 5, 7], // 0
  [2, 6, 2, 2, 7], // 1
  [7, 1, 7, 4, 7], // 2
  [7, 1, 7, 1, 7], // 3
  [5, 5, 7, 1, 1], // 4
  [7, 4, 7, 1, 7], // 5
  [7, 4, 7, 5, 7], // 6
  [7, 1, 1, 2, 2], // 7
  [7, 5, 7, 5, 7], // 8
  [7, 5, 7, 1, 7], // 9
]

function extraGlyph(code: number): readonly number[] | null {
  if (code === 0x25) return [5, 1, 2, 4, 5] // %
  if (code === 0x4b || code === 0x6b) return [5, 5, 6, 5, 5] // K
  if (code === 0x4d || code === 0x6d) return [5, 7, 7, 5, 5] // M
  if (code === 0x47 || code === 0x67) return [7, 4, 5, 5, 7] // G
  if (code === 0x42 || code === 0x62) return [6, 5, 6, 5, 6] // B
  if (code === 0x54 || code === 0x74) return [7, 2, 2, 2, 2] // T
  if (code === 0x2d) return [0, 0, 7, 0, 0] // -
  if (code === 0x4e || code === 0x6e) return [6, 5, 5, 5, 5] // N
  if (code === 0x2f) return [1, 1, 2, 4, 4] // /
  if (code === 0x41 || code === 0x61) return [2, 5, 7, 5, 5] // A
  return null
}

export interface PixelCanvas {
  across: number
  down: number
  pixels: Uint32Array
  heights: Float32Array
  begin: (columns: number, rows: number) => void
  dot: (x: number, y: number, color: number, alpha: number) => void
  block: (left: number, top: number, right: number, bottom: number, color: number) => void
  panel: (rect: Rect) => void
  curve: (
    left: number,
    top: number,
    width: number,
    height: number,
    color: number,
    fill: number,
    fade?: number,
  ) => void
  edges: (frame: Frame) => void
  mark: (frame: Frame, x: number, row: number, glyph: number, color: number) => void
  glow: (
    x: number,
    y: number,
    radius: number,
    color: number,
    strength: number,
    clip: { left: number; top: number; right: number; bottom: number },
  ) => void
  bar: (left: number, y: number, width: number, share: number, color: number) => void
  digits: (left: number, top: number, value: string, color: number) => number
  flush: (frame: Frame, rect: Rect) => void
}

export function createPixelCanvas(): PixelCanvas {
  let pixels = new Uint32Array(0)
  let across = 0
  let down = 0
  const heights = new Float32Array(2048)

  const edgeX = new Int32Array(8192)
  const edgeY = new Float32Array(8192)
  const edgeColor = new Uint32Array(8192)
  const edgeAbove = new Uint32Array(8192)
  let edgeCount = 0

  function begin(columns: number, rows: number) {
    if (across !== columns || down !== rows * 2) {
      across = columns
      down = rows * 2
      pixels = new Uint32Array(across * down)
      canvas.across = across
      canvas.down = down
      canvas.pixels = pixels
    }
    pixels.fill(0)
    edgeCount = 0
  }

  function dot(x: number, y: number, color: number, alpha: number) {
    if (x < 0 || y < 0 || x >= across || y >= down || alpha <= 0) {
      return
    }
    const at = y * across + x
    pixels[at] = alpha >= 1 ? color : SMOOTH | mix((pixels[at] ?? 0) & WHITE, color, alpha)
  }

  function block(left: number, top: number, right: number, bottom: number, color: number) {
    const y0 = Math.max(0, top)
    const y1 = Math.min(down, bottom)
    const x0 = Math.max(0, left)
    const x1 = Math.min(across, right)
    for (let y = y0; y < y1; y++) {
      const rowStart = y * across
      for (let x = x0; x < x1; x++) {
        pixels[rowStart + x] = color
      }
    }
  }

  /** A panel's ground (#0a0a0a), with its 4 corner pixels cut to #000000. */
  function panel(rect: Rect) {
    if (rect.columns <= 0 || rect.rows <= 0) return
    const right = rect.x + rect.columns
    const bottom = (rect.y + rect.rows) * 2
    block(rect.x, rect.y * 2, right, bottom, PANEL)
    block(rect.x, rect.y * 2, rect.x + 1, rect.y * 2 + 1, 0)
    block(right - 1, rect.y * 2, right, rect.y * 2 + 1, 0)
    block(rect.x, bottom - 1, rect.x + 1, bottom, 0)
    block(right - 1, bottom - 1, right, bottom, 0)
  }

  function curve(
    left: number,
    top: number,
    width: number,
    height: number,
    color: number,
    fill: number,
    fade = 0,
  ) {
    if (width <= 0 || height <= 0) return
    const bottom = top + height
    const bright = mix(color, WHITE, 0.35)
    for (let x = 0; x < width; x++) {
      const line = Math.max(top, Math.min(bottom - 0.25, heights[x] ?? bottom))
      const share = fade > 0 && x < fade ? x / fade : 1
      const aboveRow = Math.max(0, Math.min(down - 1, Math.floor(line)))
      const above = (pixels[aboveRow * across + left + x] ?? 0) & WHITE
      for (let y = Math.floor(line); y < bottom; y++) {
        const under = y + 0.5 - line
        if (under > 0) {
          const depth = under / Math.max(1, bottom - line)
          const alpha = fill * (1 - depth) ** 1.7 + 0.7 * Math.exp(-under / 1.3)
          dot(left + x, y, color, Math.min(0.96, alpha) * share)
        }
      }
      if (edgeCount < edgeX.length) {
        edgeX[edgeCount] = left + x
        edgeY[edgeCount] = line
        edgeColor[edgeCount] = mix(above, bright, share)
        edgeAbove[edgeCount] = above
        edgeCount++
      }
    }
  }

  function edges(frame: Frame) {
    for (let index = 0; index < edgeCount; index++) {
      const x = edgeX[index] ?? 0
      const y = (edgeY[index] ?? 0) / 2
      const cell = Math.floor(y)
      const filled = Math.round((1 - (y - cell)) * 8)
      const row = filled > 0 ? cell : cell + 1
      const style = frame.styles.rgb(edgeColor[index] ?? 0, edgeAbove[index] ?? 0)
      setCell(frame.cells, x, row, UPPER + (filled > 0 ? filled : 8), style)
    }
  }

  function mark(frame: Frame, x: number, row: number, glyph: number, color: number) {
    if (x < 0 || row < 0 || x >= across || row * 2 >= down) return
    const under = (pixels[row * 2 * across + x] ?? 0) & WHITE
    setCell(frame.cells, x, row, glyph, frame.styles.rgb(color, under))
  }

  function glow(
    x: number,
    y: number,
    radius: number,
    color: number,
    strength: number,
    clip: { left: number; top: number; right: number; bottom: number },
  ) {
    const top = Math.max(clip.top, Math.floor(y - radius))
    const bottom = Math.min(clip.bottom - 1, Math.ceil(y + radius))
    const left = Math.max(clip.left, Math.floor(x - radius))
    const right = Math.min(clip.right - 1, Math.ceil(x + radius))
    for (let py = top; py <= bottom; py++) {
      for (let px = left; px <= right; px++) {
        const share = 1 - Math.hypot(px - x, py + 0.5 - y) / radius
        if (share > 0) {
          dot(px, py, color, strength * share * share)
        }
      }
    }
  }

  function bar(left: number, y: number, width: number, share: number, color: number) {
    if (width <= 0) return
    block(left, y, left + width, y + 1, RAISED)
    const filled = Math.max(0, Math.min(1, share)) * width
    if (filled <= 0) return
    for (let x = 0; x < filled; x++) {
      const tone = mix(mix(color, PANEL, 0.6), color, (x + 1) / filled)
      dot(left + x, y, tone, Math.min(0.999, filled - x))
    }
  }

  function digits(left: number, top: number, value: string, color: number) {
    let x = left
    for (let index = 0; index < value.length; index++) {
      const code = value.charCodeAt(index)
      if (code === 0x20) {
        x += 2
        continue
      }
      if (code === 0x2c || code === 0x2e) {
        block(x, top + 4, x + 1, top + (code === 0x2c ? 6 : 5), color)
        x += 2
        continue
      }
      const glyph =
        code >= 0x30 && code <= 0x39 ? (DIGIT_GLYPHS[code - 0x30] ?? null) : extraGlyph(code)
      if (glyph) {
        for (let row = 0; row < 5; row++) {
          const bits = glyph[row] ?? 0
          for (let column = 0; column < 3; column++) {
            if (bits & (4 >> column)) {
              block(x + column, top + row, x + column + 1, top + row + 1, color)
            }
          }
        }
      }
      x += 4
    }
    return Math.max(0, x - left - 1)
  }

  function flush(frame: Frame, rect: Rect) {
    const r0 = Math.max(0, rect.y)
    const r1 = Math.min(frame.rect.rows, rect.y + rect.rows)
    const c0 = Math.max(0, rect.x)
    const c1 = Math.min(frame.rect.columns, rect.x + rect.columns)
    for (let row = r0; row < r1; row++) {
      for (let column = c0; column < c1; column++) {
        const at = row * 2 * across + column
        const upper = pixels[at] ?? 0
        const lower = pixels[at + across] ?? 0
        const cell = ((row & 1) << 3) | (column & 3)
        const style = frame.styles.rgb(
          upper & WHITE,
          lower & WHITE,
          upper & SMOOTH ? ((BAYER[cell] ?? 0) + 0.5) / 16 : 0.5,
          lower & SMOOTH ? ((BAYER[cell + 4] ?? 0) + 0.5) / 16 : 0.5,
        )
        setCell(frame.cells, column, row, UPPER, style)
      }
    }
  }

  const canvas: PixelCanvas = {
    across,
    down,
    pixels,
    heights,
    begin,
    dot,
    block,
    panel,
    curve,
    edges,
    mark,
    glow,
    bar,
    digits,
    flush,
  }
  return canvas
}
