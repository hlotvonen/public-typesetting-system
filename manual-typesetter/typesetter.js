// Manual typesetter: a standalone experiment. Every line has its own word
// spacing, letter spacing and glyph scale; the paragraph is filled greedily,
// line by line, with each line's own settings, so tightening line N pulls
// words up from line N+1. The person is the line breaker: a manual
// Knuth-Plass. Words break only at hyphenation points clicked in by hand
// (and after hyphens and dashes already in the text). Left aligned.

// v2: letter spacing became a % of the space width (it was ‰ of an em).
const STORE_KEY = "manual-typesetter/v2";
const EPS = 0.01;

const DEFAULT_TEXT = [
  "Call me Ishmael. Some years ago, never mind how long precisely, having little or no money in my purse, and nothing particular to interest me on shore, I thought I would sail about a little and see the watery part of the world.",
  "It is a way I have of driving off the spleen and regulating the circulation. Whenever I find myself growing grim about the mouth; whenever it is a damp, drizzly November in my soul; then, I account it high time to get to sea as soon as I can.",
  "This is my substitute for pistol and ball.",
  "",
  "There now is your insular city of the Manhattoes, belted round by wharves as Indian isles by coral reefs; commerce surrounds it with her surf.",
].join("\n");

const LINE_DEFAULT = Object.freeze({ ws: 100, ls: 0, gs: 100 });

// Hold the key, press ←/→. Shift for the big step. Units and limits as in
// InDesign's Justification dialog: word spacing is a % of the font's space,
// letter spacing a % of the space added between letters, glyph scale a %
// of the glyphs' width.
const PARAMS = {
  a: { key: "ws", cls: "word-spacing", short: "W", label: "Word spacing", step: 0.1, big: 1, min: 0, max: 1000 },
  s: { key: "ls", cls: "letter-spacing", short: "L", label: "Letter spacing", step: 0.1, big: 1, min: -100, max: 500 },
  d: { key: "gs", cls: "glyph-scale", short: "G", label: "Glyph scale", step: 0.1, big: 1, min: 50, max: 200 },
};

// Percentages read as InDesign shows them; letter spacing carries its sign.
function fmtParam(key, v) {
  return (key === "ls" ? fmtSigned(v) : fmt(v)) + "%";
}

const DASHES = new Set(["-", "‐", "–", "—"]);

// ---- State ----

const state = {
  text: DEFAULT_TEXT,
  measure: 400, // the frame's width, fixed
  fontSize: 20,
  leading: 27,
  lineSettings: {}, // line index -> { ws, ls, gs }, only lines that differ from the default
  hyphens: {}, // word index -> { w: word text, at: [char index, ...] }
  softReturns: {}, // word index -> { w: word text }: a forced line break after that word
  auto: defaultAuto(), // the ranges Autocalculate justifies within
};

// InDesign's Justification dialog: min, desired, max, in %.
function defaultAuto() {
  return { ws: [80, 100, 133], ls: [-2, 0, 2], gs: [98, 100, 102], patterns: true };
}

let model = tokenize(state.text);
let lines = [];
let current = 0;
let selectedWord = null;
const held = []; // A/S/D keys being held, most recent last

// ---- Text model ----

function paragraphsOf(text) {
  return text.replace(/\r/g, "").replace(/\s+$/, "").split("\n");
}

function tokenize(text) {
  const words = [];
  const paras = [];
  for (const p of paragraphsOf(text)) {
    const ids = [];
    for (const t of p.split(/\s+/)) {
      if (!t) continue;
      ids.push(words.length);
      words.push({ text: t, chars: Array.from(t) });
    }
    paras.push(ids);
  }
  return { words, paras };
}

// Char indices a word may break before: the manual points, plus after any
// hyphen or dash already in the word (those break without adding a hyphen).
function breakPoints(id) {
  const w = model.words[id];
  const set = new Set(manualPoints(id));
  for (let i = 1; i < w.chars.length; i++) if (DASHES.has(w.chars[i - 1])) set.add(i);
  return [...set].sort((a, b) => a - b);
}

function manualPoints(id) {
  const h = state.hyphens[id];
  return h && h.w === model.words[id].text ? h.at : [];
}

function isFixedPoint(id, k) {
  return DASHES.has(model.words[id].chars[k - 1]);
}

function toggleHyphen(id, k) {
  const w = model.words[id];
  if (k <= 0 || k >= w.chars.length || isFixedPoint(id, k)) return;
  const at = new Set(manualPoints(id));
  at.has(k) ? at.delete(k) : at.add(k);
  if (at.size) state.hyphens[id] = { w: w.text, at: [...at].sort((a, b) => a - b) };
  else delete state.hyphens[id];
  update();
}

// A soft return (InDesign's forced line break) after a word, kept only while
// the word at that place is still the same word. Not after a paragraph's
// last word: the paragraph ends there anyway.
function hasSoftReturn(id) {
  const r = state.softReturns[id];
  return Boolean(r && r.w === model.words[id]?.text);
}

function toggleSoftReturn(id) {
  if (hasSoftReturn(id)) delete state.softReturns[id];
  else state.softReturns[id] = { w: model.words[id].text };
  update();
}

function isParagraphEnd(id) {
  return model.paras.some((p) => p[p.length - 1] === id);
}

// ---- Settings ----

function settingsFor(i) {
  return state.lineSettings[i] || LINE_DEFAULT;
}

function setSetting(i, key, value) {
  const p = Object.values(PARAMS).find((q) => q.key === key);
  const v = Math.round(Math.min(p.max, Math.max(p.min, value)) * 10) / 10;
  const s = { ...settingsFor(i), [key]: v };
  if (s.ws === LINE_DEFAULT.ws && s.ls === LINE_DEFAULT.ls && s.gs === LINE_DEFAULT.gs) delete state.lineSettings[i];
  else state.lineSettings[i] = s;
  update();
}

// ---- Measuring ----

const measurer = document.createElement("span");
measurer.className = "measurer";
document.body.append(measurer);
const widthCache = new Map();

// Natural advance width at 100px; everything else scales from it.
function natural(str) {
  let w = widthCache.get(str);
  if (w === undefined) {
    measurer.textContent = str;
    w = measurer.getBoundingClientRect().width;
    widthCache.set(str, w);
  }
  return w;
}

// A line's settings in pixels. Letter spacing is a % of the font's space
// width, added after every glyph, the space included (as tracking is), and
// isn't scaled; glyph scale stretches the glyphs and the space; word
// spacing scales the space only.
function metrics(s) {
  const k = state.fontSize / 100;
  const g = s.gs / 100;
  const space = natural(" ") * k;
  const ls = (s.ls / 100) * space;
  return { k, g, ls, space: space * g * (s.ws / 100) + ls };
}

// Ink width of a fragment: no tracking after its last glyph.
function fragWidth(str, m) {
  return natural(str) * m.k * m.g + m.ls * (Array.from(str).length - 1);
}

// ---- Composing: greedy, each line with its own settings ----

function compose() {
  const out = [];
  model.paras.forEach((para, pi) => {
    if (!para.length) {
      out.push({ items: [], width: 0, para: pi, settings: settingsFor(out.length) });
      return;
    }
    let wi = 0;
    let off = 0; // char offset into para[wi] after a hyphenated break
    while (wi < para.length) {
      const s = settingsFor(out.length);
      const m = metrics(s);
      const items = [];
      let end = 0;
      while (wi < para.length) {
        const id = para[wi];
        const w = model.words[id];
        const x = items.length ? end + m.ls + m.space : 0;
        const rest = w.chars.slice(off).join("");
        const full = fragWidth(rest, m);
        if (x + full <= state.measure + EPS) {
          items.push({ id, from: off, to: w.chars.length, text: rest, x, width: full, soft: hasSoftReturn(id) });
          end = x + full;
          wi++;
          off = 0;
          if (hasSoftReturn(id)) break;
          continue;
        }
        // Doesn't fit whole: the longest piece up to a break point that does.
        let placed = false;
        for (const b of breakPoints(id).filter((b) => b > off).reverse()) {
          const fixed = DASHES.has(w.chars[b - 1]);
          const text = w.chars.slice(off, b).join("") + (fixed ? "" : "-");
          const fw = fragWidth(text, m);
          if (x + fw <= state.measure + EPS) {
            items.push({ id, from: off, to: b, text, x, width: fw, hyphen: !fixed });
            end = x + fw;
            off = b;
            placed = true;
            break;
          }
        }
        // Nothing fits on an empty line: set the rest anyway, overset.
        if (!placed && !items.length) {
          items.push({ id, from: off, to: w.chars.length, text: rest, x, width: full, overflow: true, soft: hasSoftReturn(id) });
          end = x + full;
          wi++;
          off = 0;
        }
        break;
      }
      // Last: a paragraph's last line, or a line ended by a soft return.
      const last = wi >= para.length || Boolean(items[items.length - 1]?.soft);
      out.push({ items, width: end, para: pi, settings: s, m, last });
    }
  });
  return out;
}

// ---- Badness, as the untext engine counts it (solver.js) ----
//
// TeX's 100·|r|³, uncapped: for each of word spacing, letter spacing and
// glyph scale, r is how far it is from the Auto desired value over how far
// the Auto range lets it go that way (past the range r > 1; with no range
// at all, any change is 10000). Plus the engine's cost of a ragged end, 100
// at a quarter of the frame's width unused, capped at 10000, except on a
// paragraph's last line or a line a soft return ends. A line past the
// frame's edge is 10000.

const RAG_ZONE = 0.25;

function badnessOf(line) {
  if (!line.items.length) return 0;
  let b = 0;
  for (const key of ["ws", "ls", "gs"]) {
    const [min, desired, max] = state.auto[key];
    const d = line.settings[key] - desired;
    if (Math.abs(d) < 1e-9) continue;
    const limit = d > 0 ? max - desired : desired - min;
    b += limit > 1e-9 ? 100 * Math.abs(d / limit) ** 3 : 10000;
  }
  const slack = state.measure - line.width;
  if (slack < -EPS) b += 10000;
  else if (!line.last) b += Math.min(100 * (slack / (RAG_ZONE * state.measure)) ** 3, 10000);
  return b;
}

function fmtBadness(b) {
  return b < 10 ? (Math.round(b * 10) / 10).toString() : Math.round(b).toString();
}

// ---- Rendering the frame ----

const frame = document.getElementById("frame");

function renderFrame() {
  const { measure, leading, fontSize } = state;
  const height = Math.max(1, lines.length) * leading;
  frame.style.width = measure + "px";
  frame.style.height = height + "px";
  frame.style.fontSize = fontSize + "px";

  const parts = [];
  let total = 0;
  lines.forEach((line, i) => {
    const top = i * leading;
    const cur = i === current;
    const s = line.settings;
    parts.push(`<div class="line${cur ? " current" : ""}" data-line="${i}" style="top:${top}px;height:${leading}px;width:${measure}px"></div>`);

    // Text past the frame's edge is shaded red; slack isn't shaded.
    const slack = measure - line.width;
    if (line.items.length && slack < -EPS) {
      parts.push(`<div class="overset-mark" style="left:${measure}px;top:${top}px;width:${-slack}px;height:${leading}px"></div>`);
    }

    for (const it of line.items) {
      const m = line.m;
      const cls = ["word"];
      if (it.id === selectedWord) cls.push("selected");
      if (it.overflow) cls.push("overset");
      parts.push(
        `<span class="${cls.join(" ")}" data-id="${it.id}" data-line="${i}" style="left:${it.x}px;top:${top}px;line-height:${leading}px;` +
        `letter-spacing:${m.ls / m.g}px;transform:scaleX(${m.g})">${escapeHtml(it.text)}</span>`
      );
      if (it.soft) {
        parts.push(`<span class="soft-return-mark" style="left:${it.x + it.width + m.ls + 2}px;top:${top}px;line-height:${leading}px">¬</span>`);
      }
    }
    // Columns beside the frame: slack, then word spacing, letter spacing and
    // glyph scale when the line has its own, each right-aligned so they line up.
    const changed = settingsFor(i) !== LINE_DEFAULT;
    const cells = [
      !line.items.length ? `<span></span>` :
      slack < -EPS ? `<span class="overset">${fmtSigned(slack)}</span>` : `<span>${fmt(slack)}</span>`,
      ...Object.values(PARAMS).map((p) => !changed ? `<span></span>` :
        `<span class="${p.cls}${s[p.key] === LINE_DEFAULT[p.key] ? " default-value" : ""}">${fmtParam(p.key, s[p.key])}</span>`),
    ];
    // Then the line's badness.
    const b = badnessOf(line);
    total += b;
    cells.push(!line.items.length ? `<span></span>` : `<span class="badness${b >= 100 ? " high" : ""}">${fmtBadness(b)}</span>`);
    parts.push(`<div class="line-stats" style="left:${measure}px;top:${top + (leading - 11) / 2}px">${cells.join("")}</div>`);
  });

  // The total badness, under the badness column.
  parts.push(
    `<div class="line-stats total" style="left:${measure}px;top:${height + 10}px">` +
    `<span class="total-label">Total</span><span class="badness">${fmtBadness(total)}</span></div>`
  );

  parts.push(`<div class="frame-edge"></div>`);
  frame.innerHTML = parts.join("");
}

function escapeHtml(s) {
  return s.replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
}

function fmt(n) {
  return (Math.round(n * 10) / 10).toString();
}

function fmtSigned(n) {
  const r = Math.round(n * 10) / 10;
  return (r > 0 ? "+" : r < 0 ? "−" : "") + Math.abs(r);
}

// ---- Rendering the panel ----

const paramsEl = document.getElementById("params");

function buildParams() {
  paramsEl.innerHTML = Object.entries(PARAMS)
    .map(
      ([k, p]) => `<div class="setting ${p.cls}" data-key="${k}">
        <kbd>${k.toUpperCase()}</kbd>
        ${p.label}
        <button type="button" data-dir="-1" aria-label="Decrease ${p.label}">−</button>
        <input type="number" step="${p.step}" min="${p.min}" max="${p.max}" aria-label="${p.label} in percent">
        <button type="button" data-dir="1" aria-label="Increase ${p.label}">+</button>
        %
      </div>`
    )
    .join("");
  paramsEl.addEventListener("click", (e) => {
    const b = e.target.closest("button[data-dir]");
    if (!b) return;
    const k = b.closest(".setting").dataset.key;
    nudge(k, Number(b.dataset.dir), e.shiftKey);
  });
  paramsEl.addEventListener("change", (e) => {
    if (e.target.tagName !== "INPUT") return;
    const p = PARAMS[e.target.closest(".setting").dataset.key];
    const v = Number(e.target.value);
    if (Number.isFinite(v)) setSetting(current, p.key, v);
  });
}

function renderPanel() {
  const line = lines[current];
  const s = settingsFor(current);
  document.getElementById("line-title").textContent = `Line ${current + 1} of ${lines.length}`;
  for (const el of paramsEl.querySelectorAll(".setting")) {
    const k = el.dataset.key;
    const p = PARAMS[k];
    const input = el.querySelector("input");
    if (document.activeElement !== input) input.value = s[p.key];
    el.classList.toggle("held", held[held.length - 1] === k);
  }
  const slack = line && line.items.length ? state.measure - line.width : null;
  document.getElementById("slack").innerHTML =
    slack === null ? "Empty line" :
    slack < -EPS ? `<span class="overset">Overset ${fmt(-slack)} px</span>` :
    `Slack ${fmt(slack)} px`;

  renderWord();
  renderHistory();
}

const wordBig = document.getElementById("word-big");

function renderWord() {
  const box = document.getElementById("word-box");
  if (selectedWord === null || !model.words[selectedWord]) {
    box.hidden = true;
    return;
  }
  box.hidden = false;
  const w = model.words[selectedWord];
  const manual = new Set(manualPoints(selectedWord));
  const used = new Set();
  for (const line of lines) for (const it of line.items) if (it.id === selectedWord && it.to < w.chars.length) used.add(it.to);

  let html = "";
  w.chars.forEach((c, i) => {
    if (i > 0) {
      const cls = ["letter-gap"];
      if (isFixedPoint(selectedWord, i)) cls.push("dash-point");
      else if (manual.has(i)) cls.push("hyphen-point");
      if (used.has(i)) cls.push("in-use");
      html += `<span class="${cls.join(" ")}" data-k="${i}"></span>`;
    }
    html += escapeHtml(c);
  });
  wordBig.innerHTML = html;

  document.getElementById("word-clear").disabled = manual.size === 0;
}

function nearestSlot(clientX) {
  let best = null;
  let bestD = Infinity;
  for (const slot of wordBig.querySelectorAll(".letter-gap")) {
    const d = Math.abs(slot.getBoundingClientRect().left - clientX);
    if (d < bestD) {
      bestD = d;
      best = slot;
    }
  }
  return best;
}

// ---- Updating ----

let saveTimer = 0;

function update({ scroll = false } = {}) {
  record();
  lines = compose();
  current = Math.max(0, Math.min(current, lines.length - 1));
  renderFrame();
  renderPanel();
  if (scroll) frame.querySelector(".line.current")?.scrollIntoView({ block: "nearest" });
  clearTimeout(saveTimer);
  saveTimer = setTimeout(save, 150);
}

function nudge(k, dir, big) {
  const p = PARAMS[k];
  history.group = `${current}:${p.key}`;
  setSetting(current, p.key, settingsFor(current)[p.key] + dir * (big ? p.big : p.step));
}

// ---- Undo and redo ----
//
// update() runs after every change, so it compares the document (text, size,
// leading, line settings, hyphen points) with the last snapshot and records
// the one before when they differ. Selecting lines and words isn't a change.
// Nudges of the same value on the same line in a run (less than a second
// apart) are one step.

const HISTORY_LIMIT = 300;
const GROUP_MS = 1000;
const history = { undo: [], redo: [], current: null, group: null, lastGroup: null, at: 0 };

function docState() {
  const { text, fontSize, leading, lineSettings, hyphens, softReturns } = state;
  return JSON.stringify({ text, fontSize, leading, lineSettings, hyphens, softReturns });
}

function record() {
  const doc = docState();
  const group = history.group;
  history.group = null;
  if (doc === history.current) return;
  const now = performance.now();
  const joins = group && group === history.lastGroup && now - history.at < GROUP_MS;
  if (!joins) {
    history.undo.push(history.current);
    if (history.undo.length > HISTORY_LIMIT) history.undo.shift();
  }
  history.redo.length = 0;
  history.current = doc;
  history.lastGroup = group;
  history.at = now;
}

function undo() {
  if (!history.undo.length) return;
  history.redo.push(history.current);
  applyDoc(history.undo.pop());
}

function redo() {
  if (!history.redo.length) return;
  history.undo.push(history.current);
  applyDoc(history.redo.pop());
}

function applyDoc(doc) {
  const d = JSON.parse(doc);
  if (d.text !== state.text) model = tokenize(d.text);
  Object.assign(state, d);
  history.current = doc;
  history.lastGroup = null;
  if (selectedWord !== null && !model.words[selectedWord]) selectedWord = null;
  syncFields();
  update();
}

function renderHistory() {
  document.getElementById("undo").disabled = !history.undo.length;
  document.getElementById("redo").disabled = !history.redo.length;
}

function selectLine(i) {
  current = Math.max(0, Math.min(i, lines.length - 1));
  update({ scroll: true });
}

// ---- Persistence ----

function snapshot() {
  return {
    version: 1,
    text: state.text,
    measure: state.measure,
    fontSize: state.fontSize,
    leading: state.leading,
    lineSettings: state.lineSettings,
    hyphens: state.hyphens,
    softReturns: state.softReturns,
    auto: state.auto,
  };
}

function save() {
  try {
    localStorage.setItem(STORE_KEY, JSON.stringify(snapshot()));
  } catch {}
}

function restore(data) {
  if (!data || typeof data !== "object") return false;
  const num = (v, d) => (Number.isFinite(v) ? v : d);
  state.text = typeof data.text === "string" ? data.text : DEFAULT_TEXT;
  state.fontSize = num(data.fontSize, state.fontSize);
  state.leading = num(data.leading, state.leading);
  state.lineSettings = {};
  for (const [i, s] of Object.entries(data.lineSettings || {})) {
    if (s && typeof s === "object") {
      state.lineSettings[i] = { ws: num(s.ws, 100), ls: num(s.ls, 0), gs: num(s.gs, 100) };
    }
  }
  state.hyphens = {};
  for (const [i, h] of Object.entries(data.hyphens || {})) {
    if (h && typeof h.w === "string" && Array.isArray(h.at)) state.hyphens[i] = { w: h.w, at: h.at.filter(Number.isInteger) };
  }
  state.softReturns = {};
  for (const [i, r] of Object.entries(data.softReturns || {})) {
    if (r && typeof r.w === "string") state.softReturns[i] = { w: r.w };
  }
  const a = data.auto || {};
  const d = defaultAuto();
  const triple = (v, def) => (Array.isArray(v) && v.length === 3 && v.every(Number.isFinite) ? v : def);
  state.auto = { ws: triple(a.ws, d.ws), ls: triple(a.ls, d.ls), gs: triple(a.gs, d.gs), patterns: a.patterns ?? d.patterns };
  model = tokenize(state.text);
  return true;
}

function load() {
  try {
    const raw = localStorage.getItem(STORE_KEY);
    if (raw) restore(JSON.parse(raw));
  } catch {}
}

function exportJson() {
  const blob = new Blob([JSON.stringify(snapshot(), null, 2)], { type: "application/json" });
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  a.download = "manual-typesetting.json";
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 1000);
}

// ---- Frame fields ----

const fSize = document.getElementById("f-size");
const fLeading = document.getElementById("f-leading");
const fText = document.getElementById("f-text");

function syncFields() {
  fSize.value = state.fontSize;
  fLeading.value = state.leading;
  fText.value = state.text;
}

function bindField(input, key, min, max) {
  input.addEventListener("change", () => {
    const v = Number(input.value);
    if (Number.isFinite(v)) state[key] = Math.min(max, Math.max(min, v));
    input.value = fmt(state[key]);
    update();
  });
}

// ---- Autocalculate: the untext engine sets the lines ----
//
// The engine (../engine.js and its helpers, unchanged) is loaded only when
// the button is pressed, so the rest of the demo runs without it. Its
// paragraph composer breaks the text, justified within the Auto ranges; each
// of its lines then becomes a line's settings here: the engine's letter
// spacing and glyph scale, and the word spacing that fills the frame in this
// page's own measuring, rounded down, so the greedy fill here ends lines
// where the engine did. Its hyphenated breaks become hyphen points.

const ENGINE = new URL("../", import.meta.url);
let engine = null;

async function loadEngine() {
  if (engine) return engine;
  const at = (path) => new URL(path, ENGINE).href;
  const get = async (url) => {
    const response = await fetch(url);
    if (!response.ok) throw new Error(`Could not fetch ${url}`);
    return response;
  };
  const [core, shaper, hyphenator, justify, fontData, patterns, exceptions] = await Promise.all([
    import(at("engine.js")),
    import(at("shaper.js")),
    import(at("hyphenator.js")),
    import(at("modifiers/justify.js")),
    get(new URL("fonts/Vollkorn-Regular.ttf", import.meta.url)).then((r) => r.arrayBuffer()),
    get(at("hyphenation/hyph-en-us.pat.txt")).then((r) => r.text()),
    get(at("hyphenation/hyph-en-us.hyp.txt")).then((r) => r.text()),
  ]);
  engine = {
    compose: core.compose,
    createFrame: core.createFrame,
    shape: shaper.shape,
    font: shaper.loadFont(fontData, "Vollkorn"),
    patterns: hyphenator.createHyphenator(patterns, exceptions),
    modifiers: { justify: justify.default },
  };
  return engine;
}

const floor1 = (v) => Math.floor(v * 10 + 1e-9) / 10;
const round1 = (v) => Math.round(v * 10) / 10;
const clampTo = (key, v) => {
  const p = Object.values(PARAMS).find((q) => q.key === key);
  return Math.min(p.max, Math.max(p.min, v));
};

async function autocalculate() {
  const E = await loadEngine();
  const a = state.auto;
  const frac = ([min, desired, max]) => ({ min: min / 100, desired: desired / 100, max: max / 100 });
  // The text in segments: each paragraph split at its soft returns, which the
  // engine composes as paragraphs of their own, so a line before a soft return
  // is set as a last line. An empty paragraph is an empty segment (one line
  // here, none sent to the engine). Each segment: its words, its text, and
  // where each word starts in it, in UTF-16 units, as the engine counts.
  const segs = [];
  paragraphsOf(state.text).forEach((t, pi) => {
    const ids = model.paras[pi];
    if (!ids.length) {
      segs.push({ ids, text: "", starts: [] });
      return;
    }
    const st = [...t.matchAll(/\S+/g)].map((m) => m.index);
    let from = 0;
    ids.forEach((id, j) => {
      if (j < ids.length - 1 && !hasSoftReturn(id)) return;
      const base = st[from];
      segs.push({
        ids: ids.slice(from, j + 1),
        text: t.slice(base, st[j] + model.words[id].text.length),
        starts: st.slice(from, j + 1).map((s) => s - base),
      });
      from = j + 1;
    });
  });
  const offsetOf = (seg, j, k) => seg.starts[j] + model.words[seg.ids[j]].chars.slice(0, k).join("").length;

  // The hyphen points clicked in, for the engine as break points in the segment's text.
  const manualByText = new Map();
  for (const seg of segs) {
    const set = manualByText.get(seg.text) ?? new Set();
    seg.ids.forEach((id, j) => {
      for (const k of manualPoints(id)) set.add(offsetOf(seg, j, k));
    });
    manualByText.set(seg.text, set);
  }
  const hyphenate = (text) => {
    const set = new Set(manualByText.get(text) ?? []);
    if (a.patterns) for (const k of E.patterns(text)) set.add(k);
    return [...set].sort((x, y) => x - y);
  };

  const style = {
    font: E.font,
    fontSize: state.fontSize,
    leading: state.leading,
    direction: "ltr",
    language: "en",
    fallbackFonts: [],
    wordSpacing: frac(a.ws),
    letterSpacing: frac(a.ls),
    glyphScaling: frac(a.gs),
    composer: "paragraph",
    hyphenation: { enabled: true },
    modifiers: [{ id: "justify", enabled: true, params: { lastLine: false, kashida: 0 } }],
  };
  const sent = segs.filter((seg) => seg.ids.length);
  const story = { paragraphs: sent.map((seg) => ({ text: seg.text, style, objects: [] })) };
  const frame = E.createFrame(0, 0, state.measure, 1e7);
  const result = E.compose(story, frame, { shape: E.shape, hyphenate, modifiers: E.modifiers });

  // Each engine line's first character, by segment.
  for (const seg of segs) seg.lines = [];
  for (const line of result.lines) {
    let char = Infinity;
    for (const it of line.items) if (it.kind === "glyph" && it.char >= 0 && !it.isSpace) char = Math.min(char, it.char);
    if (char !== Infinity) sent[line.paragraph]?.lines.push({ line, char });
  }
  // A character in a segment → the word it's in (its place in the segment)
  // and the code points before it in that word.
  const locate = (seg, char) => {
    let j = seg.starts.length - 1;
    while (j > 0 && seg.starts[j] > char) j--;
    return { j, id: seg.ids[j], off: Array.from(seg.text.slice(seg.starts[j], char)).length };
  };

  const settings = {};
  const hyphens = JSON.parse(JSON.stringify(state.hyphens));
  const expected = []; // each line's start as the engine set it: "word:offset"
  let li = 0;
  let overfull = 0;
  segs.forEach((seg) => {
    const para = seg.ids;
    if (!para.length) {
      li++;
      return;
    }
    const lines = seg.lines;
    lines.forEach((entry, n) => {
      const from = locate(seg, entry.char);
      const next = n + 1 < lines.length ? locate(seg, lines[n + 1].char) : null;
      expected.push(`${from.id}:${from.off}`);
      if (next && next.off > 0 && !isFixedPoint(next.id, next.off)) {
        const w = model.words[next.id];
        const had = hyphens[next.id]?.w === w.text ? hyphens[next.id].at : [];
        hyphens[next.id] = { w: w.text, at: [...new Set([...had, next.off])].sort((x, y) => x - y) };
      }
      // The line's fragments, as this page sets them.
      const frags = [];
      const lastJ = next ? (next.off > 0 ? next.j : next.j - 1) : para.length - 1;
      for (let j = from.j; j <= lastJ; j++) {
        const chars = model.words[para[j]].chars;
        const s = j === from.j ? from.off : 0;
        const e = next && j === next.j ? next.off : chars.length;
        frags.push(chars.slice(s, e).join("") + (e < chars.length && !DASHES.has(chars[e - 1]) ? "-" : ""));
      }
      const s = fillLine(entry.line.meta, frags, !next);
      if (entry.line.meta.overflow) overfull++;
      if (s.ws !== LINE_DEFAULT.ws || s.ls !== LINE_DEFAULT.ls || s.gs !== LINE_DEFAULT.gs) settings[li] = s;
      li++;
    });
  });

  state.lineSettings = settings;
  state.hyphens = hyphens;
  update();

  const mine = lines.filter((l) => l.items.length).map((l) => `${l.items[0].id}:${l.items[0].from}`);
  let differ = Math.abs(mine.length - expected.length);
  for (let i = 0; i < Math.min(mine.length, expected.length); i++) if (mine[i] !== expected[i]) differ++;
  return { lines: expected.length, differ, overfull };
}

// A line's settings from the engine's: its letter spacing and glyph scale,
// and, unless it's a paragraph's last, the word spacing that fills the frame
// here (or, with one word, the letter spacing that does).
function fillLine(meta, frags, last) {
  const a = state.auto;
  let ws = round1((meta.wordSpace ?? a.ws[1] / 100) * 100);
  let ls = round1((meta.letterSpace ?? a.ls[1] / 100) * 100);
  const gs = round1(clampTo("gs", (meta.glyphScale ?? 1) * 100));
  if (!last) {
    const m = metrics({ ws: 100, ls, gs });
    const space = natural(" ") * m.k;
    const ink = frags.reduce((sum, f) => sum + fragWidth(f, m), 0);
    const gaps = frags.length - 1;
    if (gaps > 0) {
      ws = floor1(((state.measure - ink - gaps * 2 * m.ls) / (gaps * space * m.g)) * 100);
    } else {
      const n = Array.from(frags[0]).length;
      if (n > 1) ls = floor1((((state.measure - natural(frags[0]) * m.k * m.g) / (n - 1)) / space) * 100);
    }
  }
  return { ws: clampTo("ws", ws), ls: clampTo("ls", ls), gs };
}

function buildAuto() {
  const ranges = document.getElementById("auto-ranges");
  for (const p of Object.values(PARAMS)) {
    ranges.insertAdjacentHTML(
      "beforeend",
      `<tr class="${p.cls}"><th scope="row">${p.label}</th>` +
      [0, 1, 2].map((i) => `<td><input type="number" step="1" data-key="${p.key}" data-i="${i}" aria-label="${p.label} ${["minimum", "desired", "maximum"][i]}"></td>`).join("") +
      `<td>%</td></tr>`
    );
  }
  ranges.addEventListener("change", (e) => {
    const { key, i } = e.target.dataset;
    const v = Number(e.target.value);
    if (key && Number.isFinite(v)) state.auto[key][Number(i)] = clampTo(key, v);
    syncAuto();
    update(); // badness is measured against these ranges
  });
  const patterns = document.getElementById("auto-patterns");
  patterns.addEventListener("change", () => {
    state.auto.patterns = patterns.checked;
    save();
  });
  const button = document.getElementById("auto-run");
  const msg = document.getElementById("auto-msg");
  // Only problems are shown: lines that break differently here, or an engine error.
  const warn = (text) => {
    msg.hidden = !text;
    msg.textContent = text;
  };
  button.addEventListener("click", async () => {
    button.disabled = true;
    warn("");
    try {
      const { differ, overfull } = await autocalculate();
      const notes = [];
      if (differ) notes.push(`${differ} line${differ === 1 ? "" : "s"} break differently than in the engine`);
      if (overfull) notes.push(`${overfull} line${overfull === 1 ? "" : "s"} don't fit the ranges`);
      warn(notes.join("; "));
    } catch (err) {
      console.error(err);
      warn(`Engine error: ${err.message}`);
    } finally {
      button.disabled = false;
    }
  });
}

function syncAuto() {
  for (const input of document.querySelectorAll("#auto-ranges input")) {
    input.value = state.auto[input.dataset.key][Number(input.dataset.i)];
  }
  document.getElementById("auto-patterns").checked = state.auto.patterns;
}

// ---- Events ----

frame.addEventListener("click", (e) => {
  const w = e.target.closest(".word");
  if (w) {
    selectedWord = Number(w.dataset.id);
    current = Number(w.dataset.line);
    update();
    return;
  }
  const band = e.target.closest(".line");
  if (band) selectLine(Number(band.dataset.line));
});

// Right-click on a space toggles a soft return after the word before it: the
// nearest space between two words on the clicked line, or the space after
// its last word (to keep that break where it is).
const SPACE_REACH = 4; // px a right-click may land inside a word beside the space

frame.addEventListener("contextmenu", (e) => {
  // On a word: the soft return goes before it, after the word before it in
  // its paragraph (none before a paragraph's first word).
  const word = e.target.closest(".word");
  if (word) {
    e.preventDefault();
    const id = Number(word.dataset.id);
    if (!model.paras.some((p) => p[0] === id)) {
      current = Number(word.dataset.line);
      toggleSoftReturn(id - 1);
    }
    return;
  }
  const rect = frame.getBoundingClientRect();
  const i = Math.floor((e.clientY - rect.top) / state.leading);
  const line = lines[i];
  if (!line || !line.items.length) return;
  const x = e.clientX - rect.left;
  const gaps = [];
  line.items.forEach((it, j) => {
    // Only after a whole word: a hyphenated piece ends at no space.
    if (it.to !== model.words[it.id].chars.length || isParagraphEnd(it.id)) return;
    const from = it.x + it.width;
    const next = line.items[j + 1];
    const to = next ? next.x : Math.max(state.measure, from + line.m.space);
    gaps.push({ id: it.id, from, to });
  });
  const distance = (g) => (x < g.from ? g.from - x : x > g.to ? x - g.to : 0);
  const hit = gaps.reduce((best, g) => (!best || distance(g) < distance(best) ? g : best), null);
  if (!hit || distance(hit) > SPACE_REACH) return;
  e.preventDefault();
  current = i;
  toggleSoftReturn(hit.id);
});

wordBig.addEventListener("pointermove", (e) => {
  const slot = nearestSlot(e.clientX);
  for (const s of wordBig.querySelectorAll(".letter-gap.hover")) if (s !== slot) s.classList.remove("hover");
  slot?.classList.add("hover");
});
wordBig.addEventListener("pointerleave", () => {
  for (const s of wordBig.querySelectorAll(".letter-gap.hover")) s.classList.remove("hover");
});
wordBig.addEventListener("click", (e) => {
  const slot = nearestSlot(e.clientX);
  if (!slot || selectedWord === null) return;
  toggleHyphen(selectedWord, Number(slot.dataset.k));
  nearestSlot(e.clientX)?.classList.add("hover");
});

document.getElementById("word-clear").addEventListener("click", () => {
  if (selectedWord === null) return;
  delete state.hyphens[selectedWord];
  update();
});

document.getElementById("reset-line").addEventListener("click", () => {
  delete state.lineSettings[current];
  update();
});

document.getElementById("f-apply").addEventListener("click", () => {
  state.text = fText.value;
  model = tokenize(state.text);
  for (const [i, h] of Object.entries(state.hyphens)) if (model.words[i]?.text !== h.w) delete state.hyphens[i];
  for (const [i, r] of Object.entries(state.softReturns)) if (model.words[i]?.text !== r.w) delete state.softReturns[i];
  if (selectedWord !== null && !model.words[selectedWord]) selectedWord = null;
  update();
});

document.getElementById("export").addEventListener("click", exportJson);
const importFile = document.getElementById("import-file");
document.getElementById("import").addEventListener("click", () => importFile.click());
importFile.addEventListener("change", async () => {
  const file = importFile.files[0];
  importFile.value = "";
  if (!file) return;
  try {
    if (restore(JSON.parse(await file.text()))) {
      selectedWord = null;
      current = 0;
      syncFields();
      update();
    }
  } catch (err) {
    const msg = document.getElementById("auto-msg");
    msg.hidden = false;
    msg.textContent = `Couldn't import ${file.name}: ${err.message}`;
  }
});

// Clears every line's settings, hyphen point and soft return (undoable).
document.getElementById("reset-all").addEventListener("click", () => {
  state.lineSettings = {};
  state.hyphens = {};
  state.softReturns = {};
  selectedWord = null;
  document.getElementById("auto-msg").hidden = true;
  update();
});

document.getElementById("undo").addEventListener("click", undo);
document.getElementById("redo").addEventListener("click", redo);

function typing(e) {
  const t = e.target;
  return t instanceof HTMLElement && (t.isContentEditable || /^(INPUT|TEXTAREA|SELECT)$/.test(t.tagName));
}

window.addEventListener("keydown", (e) => {
  if (typing(e)) {
    if (e.key === "Escape") e.target.blur();
    return;
  }
  const k = e.key.toLowerCase();
  if ((e.metaKey || e.ctrlKey) && !e.altKey && (k === "z" || k === "y")) {
    e.preventDefault();
    if (k === "z" && !e.shiftKey) undo();
    else redo();
    return;
  }
  if (e.metaKey || e.ctrlKey || e.altKey) return;

  if (Object.hasOwn(PARAMS, k)) {
    e.preventDefault();
    if (!held.includes(k)) {
      held.push(k);
      renderPanel();
    }
    return;
  }

  switch (e.key) {
    case "ArrowUp":
    case "ArrowDown":
      e.preventDefault();
      selectLine(current + (e.key === "ArrowUp" ? -1 : 1));
      return;
    case "ArrowLeft":
    case "ArrowRight": {
      e.preventDefault();
      const p = held[held.length - 1];
      if (p) nudge(p, e.key === "ArrowLeft" ? -1 : 1, e.shiftKey);
      return;
    }
    case "Backspace":
    case "Delete": {
      const p = held[held.length - 1];
      if (!p) return;
      e.preventDefault();
      setSetting(current, PARAMS[p].key, LINE_DEFAULT[PARAMS[p].key]);
      return;
    }
    case "Escape":
      selectedWord = null;
      update();
      return;
  }
  if (k === "r") {
    delete state.lineSettings[current];
    update();
  }
  if (k === "h") document.body.classList.toggle("guides-hidden");
});

window.addEventListener("keyup", (e) => {
  const i = held.indexOf(e.key.toLowerCase());
  if (i < 0) return;
  held.splice(i, 1);
  renderPanel();
});

window.addEventListener("blur", () => {
  held.length = 0;
  renderPanel();
});

// ---- Start ----

load();
history.current = docState();
buildParams();
buildAuto();
syncAuto();
bindField(fSize, "fontSize", 6, 96);
bindField(fLeading, "leading", 6, 160);
syncFields();
await document.fonts.load(`100px "MT Vollkorn"`);
widthCache.clear();
update();
