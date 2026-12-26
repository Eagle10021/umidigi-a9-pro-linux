// Draws one icon as a plain SVG: no text, filters or clip paths, so every program shows it the same way.
const poly = (n, r, turn, cx = 54, cy = 54) => Array.from({ length: n }, (_, i) => { const a = turn + i / n * 2 * Math.PI; return `${(cx + r * Math.cos(a)).toFixed(1)} ${(cy + r * Math.sin(a)).toFixed(1)}`; })
const round = r => `M${6 + r} 6H${102 - r}A${r} ${r} 0 0 1 102 ${6 + r}V${102 - r}A${r} ${r} 0 0 1 ${102 - r} 102H${6 + r}A${r} ${r} 0 0 1 6 ${102 - r}V${6 + r}A${r} ${r} 0 0 1 ${6 + r} 6Z`
const soft = Array.from({ length: 96 }, (_, i) => { const a = i / 96 * 2 * Math.PI, p = v => Math.sign(v) * Math.abs(v) ** (2 / 4.6); return `${(54 + 48 * p(Math.cos(a))).toFixed(1)} ${(54 + 48 * p(Math.sin(a))).toFixed(1)}` })
const flower = Array.from({ length: 120 }, (_, i) => { const a = i / 120 * 2 * Math.PI, r = 45.5 + 3.4 * Math.cos(8 * a); return `${(54 + r * Math.cos(a)).toFixed(1)} ${(54 + r * Math.sin(a)).toFixed(1)}` })
export const SHAPES = {
  cut: ["Cut corners", "M6 6H86L102 22V102H22L6 86Z"], square: ["Square", round(4)], rounded: ["Rounded", round(24)], squircle: ["Squircle", `M${soft.join("L")}Z`], circle: ["Circle", "M54 6A48 48 0 0 1 54 102A48 48 0 0 1 54 6Z"],
  hexagon: ["Hexagon", `M${poly(6, 51, -Math.PI / 2).join("L")}Z`], octagon: ["Octagon", `M${poly(8, 51.5, Math.PI / 8).join("L")}Z`], flower: ["Flower", `M${flower.join("L")}Z`],
  leaf: ["Leaf", "M48 6H102V60A42 42 0 0 1 60 102H6V48A42 42 0 0 1 48 6Z"], drop: ["Drop", "M54 6A48 48 0 0 1 102 54V96A6 6 0 0 1 96 102H54A48 48 0 0 1 54 6Z"], ticket: ["Ticket", "M6 6H102V42A12 12 0 0 0 102 66V102H6V66A12 12 0 0 0 6 42Z"], none: ["No plate", ""] }
export const PATTERNS = { none: "Plain", rings: "Rings", dots: "Dots", lines: "Stripes", grid: "Grid" }

const pen = new OffscreenCanvas(4, 4).getContext("2d"), ways = {}
const inside = (shape, x, y, edge = 5) => { const p = ways[shape] ??= new Path2D(SHAPES[shape][1]); return [[-edge, 0], [edge, 0], [0, -edge], [0, edge]].every(([a, b]) => pen.isPointInPath(p, x + a, y + b)) }
const trace = (shape, points) => { let on = false, out = ""; for (const [x, y] of points) { if (inside(shape, x, y)) { out += `${on ? "L" : "M"}${x.toFixed(1)} ${y.toFixed(1)}`; on = true } else on = false } return out }
const store = new Map()
function pattern(shape, kind, n) {
  const key = `${shape} ${kind} ${kind === "rings" ? n * 7 % 40 : 0}`; if (store.has(key)) return store.get(key); let out = ""
  if (kind === "rings") { const k = n * 7 % 40; for (let r = 14; r < 120; r += 10) out += trace(shape, Array.from({ length: 121 }, (_, i) => [86 - k + r * Math.cos(i / 60 * Math.PI), 22 + k + r * Math.sin(i / 60 * Math.PI)])) }
  if (kind === "dots") for (let y = 14; y < 102; y += 10) for (let x = 14; x < 102; x += 10) if (inside(shape, x, y)) out += `M${x} ${y}h.01`
  const line = (x0, y0, x1, y1) => trace(shape, Array.from({ length: 61 }, (_, i) => [x0 + (x1 - x0) * i / 60, y0 + (y1 - y0) * i / 60]))
  if (kind === "lines") for (let d = -96; d < 200; d += 11) out += line(d, 102, d + 96, 6)
  if (kind === "grid") for (let d = 14; d < 102; d += 13.3) out += line(d, 4, d, 104) + line(4, d, 104, d)
  store.set(key, out); return out
}
const SEG = ["abcdef", "bc", "abged", "abgcd", "fgbc", "afgcd", "afgedc", "abc", "abcdefg", "abcdfg"], AT = { a: [0, 0, 5, 1.3], g: [0, 3.85, 5, 1.3], d: [0, 7.7, 5, 1.3], f: [0, 0, 1.3, 4.5], b: [3.7, 0, 1.3, 4.5], e: [0, 4.5, 1.3, 4.5], c: [3.7, 4.5, 1.3, 4.5] }
const digits = (n, x, y) => [...String(n % 100).padStart(2, "0")].map((d, i) => [...SEG[d]].map(s => { const [a, b, w, h] = AT[s]; return `M${+(x + 7 * i + a).toFixed(2)} ${+(y + b).toFixed(2)}h${w}v${h}h-${w}z` }).join("")).join("")
const light = c => { const [r, g, b] = [1, 3, 5].map(i => parseInt(c.slice(i, i + 2), 16) / 255); return .3 * r + .59 * g + .11 * b }

/** pack: the pack's look; own: what this one icon does differently; symbol: {d|body, box, colour}; n: its number */
export function icon(pack, own, symbol, n) {
  const s = { ...pack, ...own }, shape = SHAPES[s.shape] ? s.shape : "cut", plate = SHAPES[shape][1], accent = own?.accent || s.accents?.[(n - 1) % s.accents.length] || s.accent; let out = `<svg xmlns="http://www.w3.org/2000/svg" width="108" height="108" viewBox="0 0 108 108">`
  if (plate) {
    if (s.blend) out += `<defs><linearGradient id="p" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="${s.plate}"/><stop offset="1" stop-color="${s.plate2}"/></linearGradient></defs>`
    out += `<path fill="${s.blend ? "url(#p)" : s.plate}"${s.clear ? ` fill-opacity="${(1 - s.clear).toFixed(2)}"` : ""} d="${plate}"/>`
    if (s.pattern && s.pattern !== "none") out += `<path fill="none" stroke="${s.line}" stroke-opacity="${s.pattern === "dots" ? .3 : .13}" stroke-width="${s.pattern === "dots" ? 2.2 : 1}" stroke-linecap="round" d="${pattern(shape, s.pattern, n)}"/>`
    if (s.edge) out += shape === "cut" ? `<path fill="${accent}" d="M6 6H12V92L6 86ZM78 92H95V95.500H78Z"/>` : shape === "square" ? `<path fill="${accent}" d="M6 10A4 4 0 0 1 10 6H12V102H10A4 4 0 0 1 6 98Z"/>` : `<path fill="${accent}" d="M43 88H65V91.500H43Z"/>`
    if (s.number) out += `<path fill="${s.line}" fill-opacity=".6" d="${digits(n, shape === "cut" || shape === "square" ? 24 : 48, shape === "cut" || shape === "square" ? 87 : 76)}"/>`
    if (s.outline) out += `<path fill="none" stroke="${s.line}" stroke-opacity=".32" stroke-width="1.4" d="${plate}"/>`
  }
  if (symbol) {
    const lift = plate && (s.edge || s.number) ? (shape === "cut" ? 4 : 5) : 0, right = plate && s.edge && (shape === "cut" || shape === "square") ? 2 : 0, wide = (symbol.kind === "brand" ? 47 : 60) * s.size * (plate ? 1 : 1.45), [x, y, w, h] = symbol.box, k = wide / Math.max(w, h), colour = s.tint && !own?.symbol ? accent : symbol.kind === "brand" && s.true && !own?.symbol ? (plate && Math.abs(light(symbol.colour) - light(s.plate)) < .16 ? s.symbol : symbol.colour) : s.symbol
    out += `<g fill="${colour}" transform="translate(${(54 + right - (x + w / 2) * k).toFixed(3)} ${(54 - lift - (y + h / 2) * k).toFixed(3)}) scale(${k.toFixed(5)})">${symbol.body || `<path d="${symbol.d}"/>`}</g>`
  }
  return out + "</svg>"
}

const TAGS = new Set("svg g path rect circle ellipse polygon polyline line defs linearGradient stop".split(" ")), WORDS = new Set("d fill fill-opacity fill-rule stroke stroke-width stroke-opacity stroke-linecap stroke-linejoin opacity transform id x1 y1 x2 y2 offset stop-color stop-opacity gradientUnits x y width height rx ry cx cy r points".split(" "))
/** An own SVG as a symbol: plain shapes only, everything else is left out. */
export function own(text) {
  const root = new DOMParser().parseFromString(text, "image/svg+xml").documentElement; if (root.nodeName !== "svg") throw Error("This is not an SVG drawing")
  const box = (root.getAttribute("viewBox") || "").trim().split(/[\s,]+/).map(Number), size = [0, 0, parseFloat(root.getAttribute("width")) || 24, parseFloat(root.getAttribute("height")) || 24]
  for (const e of [...root.querySelectorAll("*")]) { if (!TAGS.has(e.localName)) { e.remove(); continue } const style = e.style; for (const k of ["fill", "stroke", "stroke-width", "opacity", "fill-rule"]) if (style?.getPropertyValue(k)) e.setAttribute(k, style.getPropertyValue(k)); for (const a of [...e.attributes]) if (!WORDS.has(a.name) || /url\((?!#)/.test(a.value)) e.removeAttribute(a.name) }
  const body = [...root.children].map(e => new XMLSerializer().serializeToString(e).replaceAll(' xmlns="http://www.w3.org/2000/svg"', "")).join(""); if (!body) throw Error("There are no shapes in this drawing"); if (body.length > 120000) throw Error("This drawing is too detailed. Simplify it first")
  return { kind: "own", box: box.length === 4 && box.every(Number.isFinite) && box[2] > 0 ? box : size, body }
}
