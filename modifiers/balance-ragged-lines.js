// InDesign's Balance Ragged Lines, mostly for headings: a ragged paragraph's
// lines about as long as each other, rather than full lines and a short last
// one. The paragraph needs so many lines at the span's width, filled word by
// word; its words and the spaces between them, less those where those lines
// break, shared among them is how long each line should be. Every line, the
// last too, costs by how far it ends from that. Best with the paragraph
// composer, which can weigh one line against the others.
export default {
  id: "balance-ragged-lines",
  name: "Balance ragged lines",
  params: {},

  rag(line, ctx) {
    const width = line.span.x1 - line.span.x0;
    if (!(width > 0)) return undefined;
    const length = balancedLength(ctx, width);
    return length > 0 && length < width ? { target: width - length, lastLine: true } : undefined;
  },
};

// How long each line should be at this width, 0 if the paragraph fits on
// one. Kept by width and text, as a paragraph's lines ask for it again and
// again.
const lengths = new Map();
function balancedLength(ctx, width) {
  const key = `${width}|${ctx.text}`;
  if (!lengths.has(key)) {
    if (lengths.size > 1000) lengths.clear();
    const words = ctx.text.split(/\s+/u).filter(Boolean);
    const space = ctx.measure(" ");
    let lines = 1;
    let used = 0;
    let total = 0;
    for (const word of words) {
      const w = ctx.measure(word);
      total += w;
      if (used > 0 && used + space + w > width) {
        lines++;
        used = w;
      } else {
        used += (used > 0 ? space : 0) + w;
      }
    }
    lengths.set(key, lines > 1 ? (total + (words.length - lines) * space) / lines : 0);
  }
  return lengths.get(key);
}
