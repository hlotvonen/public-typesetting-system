import { lastVisible } from "./util.js";

// Ragged right, where a line's last word may not stand on air: the line below
// has to reach under it, or the word goes down to that line. Each line works
// out which word of the text after it the line below must reach to hold its
// last word up, and passes on where that word ends (lineEnd); the next line's
// breaks before it are penalized (breakPenalty). Passing on a place in the
// text rather than the word's position lets lines above that ask the same of
// the line below share it, which keeps the paragraph composer quick. That
// composer then sets the line above shorter, moving the word down; the
// single-line composer, which can't go back, makes the line below longer
// instead where it can. A paragraph's last line holds up nothing, and it
// can't be made longer: a break after which the rest of the paragraph would
// fit on one line is checked against that line too. The single-line composer
// still leaves a word on air where the line above it, already set, wants the
// line longer and the last line wants it shorter; the paragraph composer
// weighs them together.
//
// Ragged lines are set at natural width from the span's left edge, so where a
// word ends comes from the text's width, measured a word at a time (each
// word's width is measured once per paragraph). A paragraph's first line
// passes on its last word's position instead, checked against the second
// line's own span: modifiers such as Relative indent and Run-in paragraphs move the first
// line's start, and every first line starts at the paragraph's start, so
// there's nothing to share. Later lines take the line below to start where
// they do; a hyphen break inside the word it must reach counts as not
// reaching it.
export default {
  id: "rag-no-word-on-air",
  name: "Rag, no word on air",

  params: {
    support: { type: "number", default: 0, min: 0, max: 100, step: 5, label: "Support needed (%)" },
    penalty: { type: "number", default: 10000, min: 0, max: 10000, step: 50, label: "Penalty (10000: never)" },
  },

  align() {
    return 0;
  },

  lineEnd(line, ctx, params) {
    const last = lastVisible(line);
    if (ctx.isLastLine || last < 0) return { ragNoWordOnAir: null };
    let first = last;
    while (first > 0 && !line.items[first - 1].isSpace) first--;
    const end = line.items[last];
    const word = [line.items[first].x, end.x + (end.drawnWidth ?? end.width)];
    if (ctx.lineIndex === 0) return { ragNoWordOnAir: { word } };

    // Where the line below starts: after this one's last character. After a
    // ligature at a hyphen break that's a character or two early.
    let k = line.items.length - 1;
    while (k >= 0 && line.items[k].char < 0) k--;
    if (k < 0) return { ragNoWordOnAir: null };
    const from = line.items[k].char + 1;
    const x0 = line.span.x0;

    let reach = ctx.text.length + 1; // none: every break falls short
    eachWord(ctx, from, ctx.text.length, (start, wordEnd, left, right) => {
      if (!supported(word, x0, x0 + right, params)) return false;
      reach = wordEnd;
      return true;
    });
    return { ragNoWordOnAir: reach };
  },

  breakPenalty(candidate, ctx, params) {
    const { x0, x1 } = ctx.span;
    const hyphen = candidate.kind === "hyphen" ? ctx.measure("-") : 0;
    // This line's last word, from x0: [left, right], or null if it has none.
    const lastWord = () => {
      let word = null;
      eachWord(ctx, ctx.startChar, candidate.char, (start, end, left, right) => {
        word = [left, right + hyphen];
        return false;
      });
      return word;
    };

    const above = ctx.lineState.ragNoWordOnAir;
    if (typeof above === "number" && candidate.char < above) return params.penalty;
    if (above?.word && !supported(above.word, x0, x0 + (lastWord()?.[1] ?? 0), params)) return params.penalty;
    if (candidate.kind === "end") return 0;

    // The rest of the paragraph, if it fits on one line below this one. After
    // the first line, which may have been moved, that starts at the frame's
    // left indent.
    const below = ctx.lineIndex === 0 ? ctx.frame.x + ctx.style.indents.left : x0;
    let rest = 0;
    if (eachWord(ctx, candidate.char, ctx.text.length, (start, end, left, right) => {
      rest = right;
      return below + right > x1;
    })) return 0;
    const word = lastWord();
    if (!word) return 0;
    return supported([x0 + word[0], x0 + word[1]], below, below + rest, params) ? 0 : params.penalty;
  },
};

// Whether a word from left to right is held up by a line below from x0 to
// below: it covers `support` percent of the word, and some of it.
function supported([left, right], x0, below, params) {
  const covered = Math.min(right, below) - Math.max(left, x0);
  return covered > 0 && covered >= (params.support / 100) * (right - left);
}

// Calls visit(start, end, left, right) for each word of the text from `from`
// to `to`, with its edges from `from` at natural width, until visit returns
// true; returns whether it did. A word ends at a space or after a dash, where
// a line may break.
function eachWord(ctx, from, to, visit) {
  const token = /\s+|\S+?(?:[-‐–—](?=\S)|(?=\s)|$)/y;
  token.lastIndex = from;
  let x = 0;
  for (let m; token.lastIndex < to && (m = token.exec(ctx.text));) {
    const text = m[0].slice(0, to - m.index);
    const width = ctx.measure(text);
    if (!/\s/.test(text[0]) && visit(m.index, m.index + text.length, x, x + width)) return true;
    x += width;
  }
  return false;
}
