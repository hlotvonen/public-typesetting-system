// Tab stops as the demo's Tabs field has them: comma-separated, each a
// position in points from the frame's edge, then L, R or C for left, right
// or center (left if none), or another character to align on, then a leader
// in double quotes if any: '36, 120 R, 200 C, 260 ., 300 R "."'. Returns
// { stops, bad }: the stops, in order, and the entries that aren't one.
export function parseTabStops(text) {
  const stops = [];
  const bad = [];
  for (const raw of String(text ?? "").match(/(?:[^,"]|"[^"]*")+/g) ?? []) {
    const entry = raw.trim();
    if (!entry) continue;
    const match = entry.match(/^(\d+(?:\.\d*)?|\.\d+)(?:\s*([^\s"\d]))?(?:\s*"([^"]*)")?$/);
    if (!match) {
      bad.push(entry);
      continue;
    }
    const [, position, mark, leader] = match;
    const align = !mark || /^l$/i.test(mark) ? "left" : /^r$/i.test(mark) ? "right" : /^c$/i.test(mark) ? "center" : "char";
    stops.push({
      position: Number(position), align, ...(align === "char" ? { char: mark } : {}), ...(leader ? { leader } : {}),
    });
  }
  return { stops: stops.sort((a, b) => a.position - b.position), bad };
}
