const $ = (s, e = document) => e.querySelector(s), GB = 1e9, DAY = 864e5
const el = (tag, what = {}, ...kids) => { const e = document.createElement(tag); for (const [k, v] of Object.entries(what)) if (v !== undefined && v !== null) k in e && k !== "list" ? e[k] = v : e.setAttribute(k, v); e.append(...kids.filter(k => k !== null && k !== undefined && k !== false)); return e }
const svg = (tag, what = {}, ...kids) => { const e = document.createElementNS("http://www.w3.org/2000/svg", tag); for (const [k, v] of Object.entries(what)) e.setAttribute(k, v); e.append(...kids); return e }
const size = b => b >= 1e12 ? `${(b / 1e12).toFixed(1)} TB` : b >= 1e10 ? `${Math.round(b / GB)} GB` : b >= GB ? `${(b / GB).toFixed(1)} GB` : `${Math.max(b ? 1 : 0, Math.round(b / 1e6))} MB`
const when = t => new Date(t * 1000).toLocaleString("en-CA", { day: "numeric", month: "long", hour: "2-digit", minute: "2-digit", hour12: false, ...(new Date(t * 1000).getFullYear() !== new Date().getFullYear() ? { year: "numeric" } : {}) })
const many = (n, one, more = one + "s") => `${n.toLocaleString("en-CA")} ${n === 1 ? one : more}`, and = l => l.length < 2 ? l.join("") : `${l.slice(0, -1).join(", ")} and ${l.at(-1)}`
const lasting = s => s >= 172800 ? many(Math.floor(s / 86400), "day") : s >= 7200 ? many(Math.floor(s / 3600), "hour") : many(Math.max(1, Math.round(s / 60)), "minute")
let all, open = new Set(), timer, drawn, hints = {}
let chosen = localStorage.device || ""

const note = t => { const n = $("#note"); n.textContent = t; n.classList.add("on"); clearTimeout(note.t); note.t = setTimeout(() => n.classList.remove("on"), 4200) }
async function post(path, body = {}) {
  let r, d = {}
  try { r = await fetch("api/" + path, { method: "POST", headers: { "X-Depot": "1" }, body: JSON.stringify(body) }); d = await r.json() } catch { d = { error: "Depot does not answer. Is Tailscale on?" } }
  if (!r?.ok) { note(d.error || "That did not work"); refresh(); return null }
  refresh(); return d
}
function ask(title, text, buttons, fields = []) {
  const d = $("#ask"); $("h2", d).textContent = title; $("p", d).textContent = text; $("p", d).hidden = !text; $(".fields", d).replaceChildren(...fields); $("menu", d).replaceChildren(...buttons.map(([v, t, c]) => el("button", { value: v, className: c || "plate" }, t)))
  d.returnValue = ""; d.showModal(); return new Promise(done => d.addEventListener("close", () => done(d.returnValue), { once: true }))
}

async function add() {
  const f = (label, name, hint) => el("label", {}, label, el("input", { name, placeholder: hint, required: true, autocapitalize: "off", autocomplete: "off", spellcheck: false }))
  const fields = [f("Name", "name", "For example Phone"), f("User name on it", "user", "debian"), f("Address", "address", "Its Tailscale name, or 192.168.…")]
  if (await ask("Add a device", "Any Linux computer or phone that has an SSH server.", [["yes", "Next", "main"]], fields) !== "yes") return
  const d = await post("add", Object.fromEntries(fields.map(l => [$("input", l).name, $("input", l).value]))); if (!d) return
  chosen = localStorage.device = d.id
  const go = await ask("Run this on the device", "It installs a small program that can only read, and a key that may start nothing else. The command works for one hour.", [["later", "Later"], ["yes", "Check connection", "main"]], [el("code", {}, d.command)])
  if (go === "yes" && await post("look/" + d.id)) note("Connected"); refresh()
}

/* The triangle: what is certainly left is filled, the chip's rough step of ten percent is hatched */
function triangle(low, high) {
  const at = p => 20 + 200 * (1 - p / 100), T = "M12 20H248L130 224.4Z"
  return svg("svg", { viewBox: "0 0 260 250", role: "img", "aria-label": `Between ${low} and ${high} percent left` },
    svg("defs", {}, svg("clipPath", { id: "t" }, svg("path", { d: "M33 32H227L130 200Z" })), svg("pattern", { id: "h", width: 9, height: 9, patternUnits: "userSpaceOnUse", patternTransform: "rotate(45)" }, svg("rect", { width: 4, height: 9, fill: "#fff300" }))),
    svg("path", { d: T, fill: "none", stroke: "#fff300", "stroke-width": 3 }),
    svg("g", { "clip-path": "url(#t)" }, svg("rect", { x: 0, width: 260, y: 32 + 168 * (1 - low / 100), height: 200, fill: "#fff300" }), high > low ? svg("rect", { x: 0, width: 260, y: 32 + 168 * (1 - high / 100), height: 168 * (high - low) / 100 - 3, fill: "url(#h)" }) : ""))
}
function life(d) {
  const o = d.outlook, s = d.stats, box = el("section", { className: "life" }); if (!o) return box
  if (!o.used) { box.append(el("h2", {}, "Storage life"), el("p", { className: "quiet" }, "This device's storage does not say how worn it is.")); return box }
  const low = 100 - o.used[1], high = 100 - o.used[0], more = n => n >= 20 ? "more than 20" : n >= 3 ? Math.round(n) : n
  const pace = o.years ? (o.years[0] >= 20 ? "At the recent pace that is enough for more than 20 years." : `At the recent pace that is enough for about ${more(o.years[0])} to ${more(o.years[1])} years.`) : `How long that lasts shows after three days of measuring${o.span ? `, ${lasting(Math.max(0, 3 - o.span) * 86400)} to go` : ""}.`
  box.append(triangle(low, high), el("strong", {}, low === high ? `${low} %` : `${low}–${high} %`), el("h2", {}, "Storage life left"), el("p", { className: "quiet" + (o.state && o.state !== "normal" ? " bad" : "") }, (o.state ? { normal: "The chip calls its own condition normal. ", warning: "The chip warns that it is wearing out. ", urgent: "The chip says it is nearly worn out. Make a copy now. " }[o.state] : "") + pace))
  if (o.years) box.append(el("p", { className: "quiet" }, "A rough estimate: it counts with 1,000 to 3,000 rewrites, usual for this kind of memory.")); return box
}
function chart(d) {
  const o = d.outlook, box = el("section", { className: "chart-box" }); if (!o || o.written == null) return box
  box.append(el("h2", {}, "Written per day")); const first = Object.keys(o.days).sort()[0]
  if (o.span < 1) { box.append(el("p", { className: "quiet" }, `The first day is still being measured. ${size(o.written)} so far since ${d.stats.chip.fs_written != null ? "Linux was installed" : "it was new"}.`)); return box }
  const days = [], today = new Date(); today.setHours(12, 0, 0, 0); const n = Math.min(30, Math.max(7, Math.round((today - new Date(first + "T12:00")) / DAY) + 1)); for (let i = n - 1; i >= 0; i--) { const t = new Date(today - i * DAY), k = t.toLocaleDateString("sv"); days.push([t, o.days[k] || 0]) }
  const W = 400, H = 150, L = 46, max = Math.max(1e8, ...days.map(x => x[1])), step = [.1, .2, .5, 1, 2, 5, 10, 20, 50, 100, 200, 500].map(x => x * GB).find(x => max / x <= 3) || 1e12, top = Math.ceil(max / step) * step, y = v => 10 + (H - 34) * (1 - v / top), w = (W - L) / days.length, bw = Math.min(24, w - 2), base = y(0)
  const tip = el("div", { className: "tip", hidden: true }), g = svg("svg", { viewBox: `0 0 ${W} ${H}`, role: "group", "aria-label": "Gigabytes written on each day" })
  for (let v = 0; v <= top + 1; v += step) g.append(svg("line", { x1: L, x2: W, y1: y(v), y2: y(v), stroke: "#2c2c31", "stroke-width": 1 }), svg("text", { x: L - 8, y: y(v) + 4, "text-anchor": "end" }, v ? size(v) : "0"))
  days.forEach(([t, v], i) => {
    const x = L + i * w + (w - bw) / 2, h = v ? Math.max(2, base - y(v)) : 0, r = Math.min(4, h, bw / 2), name = t.toLocaleDateString("en-CA", { day: "numeric", month: "long" })
    const k = svg("g", { tabindex: 0, role: "img", "aria-label": `${name}: ${size(v)}` }, svg("rect", { class: "hit", x: L + i * w, y: 0, width: w, height: base })); if (h) k.append(svg("path", { class: "b", fill: "#8d8d88", d: `M${x} ${base}V${base - h + r}q0 ${-r} ${r} ${-r}H${x + bw - r}q${r} 0 ${r} ${r}V${base}Z` }))
    const show = () => { tip.replaceChildren(el("b", {}, size(v)), ` ${name}`); tip.hidden = false; tip.style.left = `${Math.min(84, Math.max(16, (x + bw / 2) / W * 100))}%`; tip.style.top = `${(base - h - 7) / H * 100}%` }
    k.addEventListener("pointerenter", show); k.addEventListener("focus", show); k.addEventListener("pointerleave", () => tip.hidden = true); k.addEventListener("blur", () => tip.hidden = true); g.append(k)
    if (i === 0 || i === days.length - 1) g.append(svg("text", { x: i ? W : L, y: H - 4, "text-anchor": i ? "end" : "start" }, i ? "today" : name))
  })
  box.append(el("div", { className: "chart" }, g, tip), el("p", { className: "quiet" }, `${size(o.written)} in all${o.pace ? `, about ${size(o.pace)} a day lately` : ""}.`)); return box
}
const toggle = (on, title, text, act, off) => el("button", { className: "switch", role: "switch", "aria-checked": String(on), disabled: !!off, onclick: act }, el("b", {}, title), el("i"), el("span", {}, text))

function backups(d) {
  const j = d.job, name = id => all.drives.find(x => x.id === id)?.name || id, box = el("section", { className: "copies" }, el("h2", {}, "Backups"))
  if (j?.running) { const p = j.total ? Math.min(99, 100 * j.done / j.total) : 0, ran = all.now - j.began, left = ran > 60 && p > 3 ? `, ${lasting(ran * (100 - p) / p)} left` : "", bar = el("i"); if (p) bar.style.width = p + "%"
    box.append(el("div", { className: "job" }, el("div", {}, el("b", {}, j.step), el("div", { className: "quiet" }, j.total ? `${size(j.done)} of about ${size(j.total)}${left}` : "This can take a few minutes")), j.kind === "copy" ? el("button", { className: "plate", onclick: () => post("stop/" + d.id) }, "Stop") : "", el("div", { className: "track" + (p ? "" : " wait") }, bar))) }
  else if (d.problem) box.append(el("p", { className: "bad" }, d.problem + "."))
  if (!d.copies.length && !j?.running) box.append(el("p", { className: "quiet" }, `There is no copy of ${d.name} yet.`))
  box.append(el("div", {}, ...d.copies.map(c => {
    const key = d.id + c.id, row = el("details", { className: "copy", open: open.has(key) }, el("summary", {}, el("b", {}, when(c.made)), el("span", { className: "size" }, size(c.size)), el("span", {}, `${many(c.files, "file")}, checked. On ${and(c.on.map(name))}`), c.keep ? el("span", {}, "kept") : ""))
    row.addEventListener("toggle", () => row.open ? open.add(key) : open.delete(key))
    row.append(el("p", { className: "quiet", style: "padding:0 4px 14px" }, `${c.system}. Took ${lasting(c.seconds)}. ${c.shared ? `${c.shared} of ${c.areas} start-up areas had not changed, so this copy added ${size(c.stored)}.` : `Holds ${c.areas} start-up areas.`}`),
      el("div", { className: "acts" }, el("a", { className: "plate", href: `get/${d.id}/${c.id}/files.tar.zst` }, "Download files"),
        d.card ? (c.card ? el("a", { className: "plate", href: `get/${d.id}/${c.id}/card.img` }, `Download card image, ${size(c.card)}`) : el("button", { className: "plate", onclick: () => post(`card/${d.id}/${c.id}`) }, "Make SD card image")) : "",
        el("button", { className: "plate", onclick: () => post(`keep/${d.id}/${c.id}`, { on: !c.keep }) }, c.keep ? "Stop keeping" : "Keep for good"),
        el("button", { className: "plate", onclick: async () => await ask("Delete this copy?", `The copy of ${d.name} from ${when(c.made)} is deleted from ${and(c.on.map(name))}. This cannot be undone.`, [["no", "Cancel"], ["yes", "Delete copy", "main"]]) === "yes" && post(`delete/${d.id}/${c.id}`) }, "Delete")))
    return row
  }))); return box
}
function places(d) {
  const main = all.drives[0], room = v => v.here ? `${size(v.free)} free, keeps the newest ${v.keep}` : "not connected"
  return el("section", { className: "places" }, el("h2", {}, "Automatic copies"), el("div", {},
    toggle(d.auto, "Every month", d.auto ? "On the night of the 1st, while it is on and has enough battery" : "Only when you press Back up now", () => post("auto/" + d.id, { on: !d.auto })),
    toggle(true, main.name, room(main) + ". Always used", null, true),
    ...all.drives.slice(1).map(v => { const on = (d.also || []).includes(v.id); return toggle(on, v.name, room(v), () => post("drive/" + d.id, { drive: v.id, on: !on })) })))
}
function facts(d) {
  const s = d.stats; if (!s) return ""
  const m = s.memory, b = s.battery, h = Object.entries(s.heat).filter(([k]) => !/batt/i.test(k)).map(([, v]) => v), rows = []; const meter = (a, z) => { const i = el("i"); i.style.width = 100 * a / z + "%"; return el("span", { className: "track" }, i) }
  if (b) rows.push(["Battery", `${b.level} %, ${b.status.toLowerCase()}${b.temp ? `, ${Math.round(b.temp)} °C` : ""}`]); if (b?.cycles) rows.push(["Charge cycles", b.cycles])
  for (const x of s.space) if (x.total > 2e9) rows.push([s.space.length > 1 ? `Space in ${x.folder}` : "Space", el("span", {}, `${size(x.used)} of ${size(x.total)}`, meter(x.used, x.total))])
  rows.push(["Memory", `${size(m.MemTotal - m.MemAvailable)} of ${size(m.MemTotal)}`]); if (h.length) rows.push(["Processor", `${Math.round(Math.max(...h))} °C, ${s.cores} cores`])
  rows.push(["Storage chip", `${s.chip.name}, ${s.chip.kind}`], ["Running for", lasting(s.uptime)], ["System", s.system], ["Kernel", s.kernel]); if (s.apps) rows.push(["Apps", s.apps])
  return el("section", { className: "facts" }, el("h2", {}, d.name + " now"), el("dl", {}, ...rows.flatMap(([a, x]) => [el("dt", {}, a), el("dd", {}, x)])), el("p", { className: "quiet" }, `As of ${when(s.time)}. `, el("button", { className: "quiet", style: "text-decoration:underline;text-underline-offset:3px", onclick: async () => await post("look/" + d.id) && note("Up to date") }, "Look again")))
}
function code(d) {
  const mine = all.code.filter(c => !c.device || c.device === d.id); if (!mine.length) return ""
  return el("section", { className: "code" }, el("h2", {}, "The code behind it"), el("p", { className: "quiet" }, "A new version is kept whenever something changed."), el("div", {}, ...mine.map(c => { const key = "code" + c.id, row = el("details", { className: "copy", open: open.has(key) }, el("summary", {}, el("b", {}, c.title), el("span", { className: "size" }, size(c.versions[0].size)), el("span", {}, `${many(c.versions.length, "version")}, newest ${when(c.versions[0].made)}`)), el("div", { className: "acts" }, ...c.versions.map(v => el("a", { className: "plate", href: `get/code/${c.id}/${v.id}` }, when(v.made))))); row.addEventListener("toggle", () => row.open ? open.add(key) : open.delete(key)); return row })))
}

function draw() {
  const list = all.devices, d = list.find(x => x.id === chosen) || list[0], mark = JSON.stringify([d, all.code, all.drives.map(x => [x.here, Math.round((x.free || 0) / 1e10)]), list.map(x => x.name)]); if (mark === drawn) return; drawn = mark
  $("nav").replaceChildren(...list.map(x => el("button", { "aria-current": String(x === d), onclick: () => { chosen = localStorage.device = x.id; drawn = ""; draw() } }, x.name)), el("button", { onclick: add }, "Add device"))
  const go = $("#go"), main = $("main"), at = scrollY; go.hidden = !d?.ready; if (!d) { $("#state").textContent = ""; return main.replaceChildren(el("section", {}, el("h2", {}, "No devices yet"), el("p", { className: "quiet" }, "Add one, and its first copy can start right away."))) }
  go.disabled = !!d.job?.running; go.onclick = () => post("copy/" + d.id); $("#state").textContent = !d.ready ? "" : d.here ? (d.by === "cable" ? "Connected by cable" : "Connected over Wi-Fi") : d.here === undefined || d.here === null ? "" : "Not connected"
  if (!d.ready) return main.replaceChildren(el("section", {}, el("h2", {}, `${d.name} is not set up yet`), el("p", { className: "quiet" }, "Run the set-up command on it, then check the connection."), el("div", { className: "acts", style: "padding:0" }, el("button", { className: "plate", onclick: async () => await post("look/" + d.id) && note("Connected") }, "Check connection"), el("button", { className: "plate", onclick: () => post("forget/" + d.id) }, "Remove"))))
  main.replaceChildren(el("div", {}, life(d), chart(d), facts(d)), el("div", {}, backups(d), places(d), code(d))); scrollTo(0, at)
}
async function refresh() {
  clearTimeout(timer)
  try { const r = await fetch("api/state"); if (!r.ok) throw 0; all = await r.json(); draw() } catch (e) { e && console.error(e); $("#state").textContent = "Depot does not answer" }
  timer = setTimeout(refresh, document.hidden ? 60000 : all?.devices.some(d => d.job?.running) ? 1500 : 15000)
}
document.addEventListener("visibilitychange", () => document.hidden || refresh()); refresh()
