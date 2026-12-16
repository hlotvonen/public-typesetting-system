# Public Typesetting System — a custom (and customisable) paragraph composer for InDesign

By Heikki Lotvonen.

The Public Typesetting System (PTS) is an InDesign plugin (+ a text engine in JS) that adds a new custom (and customisable) paragraph composer, making possible all kinds of crazy unconventional text alignment methods that would not be possible with basic InDesign paragraph options. Paragraphs can have "modifiers" that change how the text is aligned; i.e. how inter-word spaces are stretched, how they break and how they're (un)aligned. A basic example: a modifier can make every second line of text ragged left, and every other ragged right. Modifiers can be stacked on top of each other, for example, you can additionally have a modifier that always moves short (1-3 charachers long) words to the next line. 

In practise, a modifier is one javascript file that works for both InDesign and the browser. This is a guide for writing the modifiers. 

## Your first modifier

Save this as `last-right.js`:

```js
import { applyLimits, isWordSpace } from "public-typesetting-system/util.js";

// Justified, with each paragraph's last line flush right.
export default {
  id: "last-right",
  name: "Last line right",

  glue(space) {
    applyLimits(space);
    if (isWordSpace(space)) space.overstretch = true;
  },

  align() {
    return 1;
  },

  pins(line, ctx) {
    if (ctx.isLastLine) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },
};
```

- `glue` is called for each space in the paragraph: word spaces, letter spacing and glyph scaling. Here it lets each one shrink and stretch according to the paragraph's Justification settings (InDesign's Paragraph options › Justification). `overstretch` lets word spaces stretch further (a justification "violation") to force justification, until that costs as much as giving it up: about 21 times their stretch. Without it, a line that can't be justified within the settings stays ragged, as with Semi justify.
- `pins` holds the line's start at the left edge and its end at the right edge, so the spaces stretch to fill it: justified. Not on the last line, which gets no pins.
- `align` places a line no pin holds: 0 is flush left, 0.5 centered, 1 flush right. Here that's the last line.

**In InDesign:** put the file in `~/Library/Application Support/PTS/modifiers/`: **Open Modifiers Folder**, in the Public Typesetting System panel's menu, opens it in the Finder. PTS makes that folder the first time InDesign starts with it. Restart InDesign, or choose **Reload Modifiers** from the Public Typesetting System panel's menu, and "Last line right" is in the Add menu of the Public Typesetting System panel (Window › Public Typesetting System) and of Paragraph Style Options › Public Typesetting System. After you change the file, Reload Modifiers again: text using it is set again with the change.

**In the demo:** choose the file with **Your modifier files**, in the Modifier stack panel. It joins the stack, switched off; turn it on. Choosing the file again after a change loads it again.

## The file

- Its default export is the modifier: an object with an `id`, and a `name` for menus (the id if left out), `params` and hooks. Every key but `id` is optional.
- The `id` is how documents and paragraph styles refer to it, so keep it once you use it. It must not be one already taken: the built-in modifiers' ids (below), or another of your files'. Files load in file name order, and the first with an id keeps it.
- It may import the built-in modules as `public-typesetting-system/<file>` and your other files in the same folder as `./<file>`, and nothing else: no packages, no URLs, no subfolders. In the demo, choose the files it imports along with it.
- A file with no default export isn't a modifier; it's for the others to import (shared helpers, a name, a table).
- A file that can't load, whose default export isn't an object with an `id`, whose id is taken, or that has a hook PTS for InDesign doesn't call yet (`paragraphStart`, `fitsLine`) is left out, and the rest load. The demo says why under the file input; InDesign writes it to its log (below).

The built-in ids, which are their names: `align-left`, `align-right`, `align-center`, `justify`, `semi-justify`, `soft-justify`, `rag-shaper`, `rag-pattern`, `balance-ragged-lines`, `tex-justify`, `stretch-sentence-spaces`, `french-spacing`, `spacing-patterns`, `alternate-justified-rag`, `alternate-left-right-rag`, `short-last-line-to-end`, `center-verse`; `kashida`, `headline`, `paragraph-direction`; `center-on-word-space`, `center-on-letter`, `mesostic`; `dropline-indent`, `hanging-indent`, `paragraph-shape`, `run-in-paragraphs` (web only); `bind-short-words`, `bind-patterns`, `avoid-runts`, `rag-no-word-on-air`, `max-chars`, `korean-breaks`, `japanese`, `thai-word-gaps`; `cascading-word-sizes`, `size-justify`, `opentype-patterns` (web only), `narrow-parentheses` (web only); `shift-paragraph-ends`; `composer-settings` (web only).

## Settings

`params` declares the modifier's settings. The Public Typesetting System panel, Paragraph Style Options and the demo make a field for each, and every hook gets their values as its last argument, with the defaults filled in.

```js
params: {
  amount: { type: "number", default: 50, min: 0, max: 100, step: 1, label: "Amount (%)" },
  indent: { type: "number", default: 12, min: 0, max: 72, step: 1, unit: "length", label: "Indent" },
  lastLine: { type: "boolean", default: false, label: "Last line too" },
  mark: { type: "text", default: "¶", label: "Mark" },
  color: { type: "color", default: "#ffe066", label: "Color" }, // demo only: a CSS hex color
  look: { type: "characterStyle", default: "", label: "Character style" }, // demo only: a named character style
  side: {
    type: "select", default: "left", label: "Side",
    options: [{ value: "left", label: "Left" }, { value: "right", label: "Right" }],
  },
},

align(line, ctx, params) {
  return params.side === "right" ? 1 : 0;
},
```

A `"characterStyle"` setting (demo only) is a choice of the demo's named character styles. The hook gets the chosen one as it looks, its run attributes as the engine takes them and its paint: `{ font, fontSize, variations, features, tracking, ..., paint }` (a font by its name in the paragraph style's `fonts`), or null for none. Ruby uses it for its reading's font.

A number with a `unit` is in points: `"length"` for a horizontal distance, `"size"` for a type size. InDesign shows it in a measurement field, in the document's units (Preferences › Units & Increments: Horizontal, or Text Size), and takes any unit typed there, so "20pt" or "7mm" both work; the hook still gets points. The demo adds "(pt)" to its label. `min`, `max` and `step` are in points too.

In InDesign, a number outside `min` and `max` isn't taken, and a setting left at its default isn't stored with the document, so changing a default in your file changes the paragraphs that use it.

## How a line is set

PTS tries lines of different lengths for each line of a paragraph and keeps the best ones (one at a time, or the best set of breaks for the whole paragraph, as the paragraph's composer setting says). The modifiers describe each line, in their order in the stack:

1. **Glue:** how far each space may shrink and stretch. Asked once for each space in the paragraph, not for each line, so a space is the same on every line it's on. Without glue, every space stays at its desired width: ragged.
2. **Rag:** for a ragged line, how much room it may or should leave at its end.
3. **Align:** where the line sits if nothing holds it in place.
4. **Pins:** points of the line held at an x, such as its start at the left edge and its end at the right. The spaces between two pins shrink or stretch to fit.

PTS then works out the positions, and how bad the line is: its **cost** goes up the further its spaces stretch or shrink, and with ragged space left over. Pins that can't be met, with the spaces only able to go so far, are dropped, and the line costs a lot more. That's how semi-justify works: it pins both ends, and a line that can't be justified within the Justification settings stays ragged.

Modifiers don't move glyphs themselves. Because they only describe the line, several of them combine: one sets how spaces stretch, another where lines sit, a third where they may break. And because they describe it in a form PTS can add up (a space's glue, a line's natural width and stretch, pins at an edge or on a space or letter), it works out what most lines cost from the paragraph's totals, without building them: only the lines kept are built.

## Hooks

Each hook is called with what it's about, then `ctx` (below), then `params`. Implement only the ones you need.

| Hook | Called | Returns |
| --- | --- | --- |
| `glue(space, ctx, params)` | For each space in the paragraph, once; and again for the last line, if a `glue` reads `ctx.isLastLine` | Nothing. Sets the space's `shrink` and `stretch` (below) |
| `rag(line, ctx, params)` | For each line tried | `{ zone, target, lastLine }`, any of them: how a ragged line's leftover room costs (below). Each `rag` sees the line as the ones before left it |
| `align(line, ctx, params)` | For a line tried, when `line.align` is first read: by `pins`, or for a line built | 0 to 1: where the line sits when no pin holds it. The first modifier in the stack to return a number wins |
| `pins(line, ctx, params)` | For each line tried | A list of pins. Each modifier's list is kept or dropped as a whole; an earlier modifier's wins over a later one's |
| `breakPenalty(candidate, ctx, params)` | For each line tried, about the break at its end | A number added to the break's cost. 10000 or more forbids it, unless nothing else fits |
| `lineSpan(span, items, ctx, params)` | Before each line is tried | A new `{ x0, x1 }`: where the line may go across the frame. `items` are the paragraph's items still to set |
| `lineStart(ctx, params)` | Before each line is tried | `{ text, space, at }`: text drawn at the line's start, such as a mark, then a fixed space; with `at: "end"`, a fixed space and then the text at the line's end, after its last word. The first one returned wins. Not asked on a list item's first line (the paragraph style's `list`, demo only), which has its marker there |
| `lineEnd(line, ctx, params)` | After a line is worked out | An object: the next line's `ctx.lineState` |
| `direction(ctx, params)` | Once, before anything else in the paragraph | `"ltr"`, `"rtl"` or `"auto"` (its first strong letter's): the paragraph's direction, over its style's. The first one returned wins |
| `languageSettings(ctx, params)` | Once, before the paragraph is measured | Settings for a language, over the paragraph's style: `{ lineBreak, cjk, wordGap }`, any of them (the demo's `ParagraphStyle`: how strictly lines break by UAX #14; Chinese and Japanese spacing, punctuation and line adjustment (push in first); Thai's gaps between words, and whether they're distributed between letters too). For each setting, the first modifier to give it wins; in `cjk` and `wordGap`, field by field |
| `composerSettings(ctx, params)` | Once, before the paragraph is composed | The paragraph composer's settings from TeX, over the paragraph's style: `{ looseness, emergencyStretch, demerits }`, any of them (looseness: lines more or fewer than the best paragraph's; emergencyStretch: points more stretch each line's cost counts when no paragraph is set within tolerance; demerits: `{ line, adjacent, doubleHyphen, finalHyphen }`, TeX's). The first modifier to give each wins. The Composer settings modifier returns its params. Demo only |
| `gaps(ctx, params)` | Once, before the paragraph is measured | Indices in `ctx.text`: an empty gap (a space of kind `"gap"`) before each of those characters, where it starts a glyph, the character before ends another, and neither is a space, for `glue` to widen. So a modifier can add space where none is typed, the text unchanged. `util.js`'s `spotHooks` makes `gaps`, `glue` and `breakPenalty` for a modifier that sets spaces by rules. Demo only: the plug-in doesn't call it yet, and a modifier that has it still works there, without the gaps |
| `firstBaseline(baseline, ctx, params)` | Once, before the paragraph's first line | The first line's baseline. In InDesign only a move down is followed |
| `styleRuns(runs, ctx, params)` | Once, before the paragraph is measured | Runs of the text, `{ start, end, fontSize, leading, features, variations, noBreak, tracking, glyphShift, horizontalScale, language, allCaps, position, baselineShift, smallCaps, noHyphenation, characterDirection, warichu, ruby }` (the character attributes as plan.md's Run has them), with sizes changed, text kept on one line (`noBreak: true`, InDesign's No Break: no break between two of its characters), OpenType features added (`features`: as HarfBuzz writes them, `"smcp"`, `"-liga"`), or variable font axis values set (`variations`: `{ wdth: 80 }`, kept within the font's range; a run with its own `wdth` isn't varied by the paragraph's width axis). Features, variations and the character attributes are demo only: the plug-in reads only sizes and `noBreak`. `util.js`'s `restyle` and `addFeatures` change part of the text |
| `placeLine(line, ctx, params)` | For each line kept, once the paragraph's lines are chosen | Nothing. May write `line.meta` and items' `baselineShift` |
| `paragraphEnd(lines, ctx, params)` | Once, after the paragraph's last line | An object: the next paragraph's `ctx.state` |
| `decorate(line, ctx, params)` | Demo only: for each line kept, once it's where it's drawn (reordered, flipped right to left) | Shapes drawn with the line: a highlight, a box, marks (below) |
| `paragraphStart(ctx, params)`, `fitsLine(line, ctx, params)` | Demo only, for now | |

When several modifiers have the same hook, each is called in stack order: `glue` hooks work on the same space, one after another; `rag` settings each override the one before's; `lineSpan` and `styleRuns` each get the one before's result; `lineEnd` and `paragraphEnd` results are merged.

`glue`, `rag`, `align` and `pins` see only what PTS can work out without building the line: a space, or the line's widths and stretch. `lineEnd`, `placeLine`, `paragraphEnd` and `fitsLine` get the built line, with its items and expansions. A stack with `lineEnd` or `fitsLine` has every line it tries built, which is several times slower; so has a line with `lineStart` text.

### A space, for `glue`

| Field | |
| --- | --- |
| `kind` | `"space"` (a run of word spaces), `"letter"` (letter spacing, between two letters), `"glyph"` (a glyph's own width, by glyph scaling or a width axis), `"kashida"` (Arabic's lengthened join, drawn as the font's tatweel, repeated; it stretches before word spaces), `"headline"` (between two syllables of a Devanagari word that its headline joins, drawn as the headline across the gap: nothing, and no limit, unless `glue` gives it one, as the Headline modifier does; it has `em`), `"word"` (the gap between two words of Thai, Lao, Khmer or Myanmar, written without spaces; nothing at first, it stretches after word spaces; it has `em`, its letter's size), `"cluster"` (with Word gaps (Thai)'s Distributed, the gap between two letters' clusters inside such a word, as `"word"`), `"mixed"` (Japanese–Western spacing, between a kanji or kana and a Latin letter or digit: a quarter em, shrinking to an eighth and stretching to a half, after `"word"`), `"cjk"` (between two kanji or kana: nothing at first, it stretches after `"mixed"`; both have `em`), `"aki"` (beside Japanese punctuation, the half em in a bracket's or comma's glyph beside its ink, or a middle dot's quarter: nothing at first, it only shrinks, by up to that much; it has `em`), `"gap"` (where a `gaps` hook asked for one: nothing, and no limit, unless `glue` widens it, as French punctuation spacing and Spacing patterns do; it has `unit`, a space in the font of the character after it, and `em`; demo only) `"indent"` (after `lineStart` text) or `"flush"` (a run of spaces with a flush space, InDesign's, U+2001: a word space wide, it stretches without limit, before anything else, so it takes all of a justified line's stretch, at no cost (`fill`); Justify, Semi justify and TeX justify justify a last line with one, as `holdsFlushSpace(line, ctx)` in util.js says). Spaces of their own width (en, em, thin, hair and the other Unicode spaces but U+0020) are no expansion: they don't change with the word spacing or justification, as in InDesign; in a run with word spaces, only the word spaces do. `glue` may set a word space's kind to `"sentence"`; to `"fixed"`, a space that isn't a word space, so it doesn't overstretch, as French punctuation spacing does (with its `limits` set to 0, so `applyLimits` leaves it fixed too); or another name of your own, for later modifiers to tell apart (the plug-in keeps only these names, and the kind before for others) |
| `char` | Where the space is in `ctx.text`: a word space's first space, a glyph's own character, letter spacing's or a kashida's letter after it. So `ctx.text.slice(0, space.char)` is the text before it. -1 when it's at PTS's own text (a hyphen) |
| `natural` | Its width before it shrinks or stretches |
| `shrink`, `stretch` | How much narrower or wider it may get, in points. 0 at first. `stretch` may be `Infinity`: such spaces take all the stretch their line needs, before any other, the lowest `priority` first |
| `limits` | `{ shrink, stretch }`: what the Justification settings allow. `applyLimits(space)` copies them. A kashida's stretch is 0 unless the paragraph's settings turn kashida on; `glue` may give it one, as the Kashida modifier does |
| `em` | A kashida's or a gap's letter's size in points, for a limit in ems |
| `ligature` | On a kashida inside a ligature the font makes (Plex's في), where a word's best join is: `{ width }`, how much wider the word is set unligated, with a tatweel typed there. Its stretch is 0 unless `glue` sets `unligate` |
| `fallback` | `true` on such a word's next best join, the one it takes while the ligature is kept |
| `unligate` | Set `true` on a `ligature` kashida to break the ligature: the word is set unligated on every line, `ligature.width` its kashida's natural width, its tatweel growing from 0. The Kashida modifier's Ligatures: Break does, and gives the `fallback` no stretch. Lam-alef is never offered |
| `priority` | Lower priorities change first: word spaces 0, letter spacing 1, glyphs 2 and 3 |
| `more` | Further parts that change after the first, each `{ priority, shrink, stretch }`: a glyph's scaling after its width axis. `applyLimits` sets them too |
| `overstretch` | `true` lets it stretch past `stretch` when nothing else is left, at a high cost, rather than give up the pins: until that costs as much as dropping them (a million, or their `dropCost` or `limit`), about 21 times its stretch. Further, the pins are dropped. Justify sets it on word spaces, and gives its pins a `limit` from its Rag past setting (`ragCost(line, ctx, width)` in util.js: the badness at which the line's word spaces give up where they'd be `width` spaces wide). `"wordless"` lets it do so only where there's no word space between the pins and nothing else that may overstretch, a line of one word, sharing by natural width, or by `unit` if it has none: the justifying modifiers set it on letter spacing for Single Word Justification's Full Justify (`singleWordGlue` in util.js) |
| `fill` | `true`: its stretch without limit costs nothing, as TeX's fil glue, so a line it fills is as good as one set at its natural spacing. A flush space's has it; without it, stretch without limit costs by how far it goes against the natural width |
| `gather` | `true`: on a line that stretches, the last space in the text with `gather` (between pins) takes all of it, what every space there would have taken, and none other stretches. The line costs as if it hadn't, so the breaks don't change. The Kashida modifier's Lengthen sets it on kashidas, to put a line's stretch in its last word |

Its `ctx` has only `text`, `style`, `measure`, `shape` and `hyphenationPoints` (demo only) and `isLastLine`: a space is glued once, whatever line it ends up on, so there's no line number or span. A `glue` that reads `ctx.isLastLine` has the paragraph glued twice, once for its last line.

### A line tried, for `rag`, `align` and `pins`

| Field | |
| --- | --- |
| `span` | `{ x0, x1 }`: where the line goes, in the frame's coordinates |
| `naturalWidth` | The line's width with every space at its natural width, trailing spaces left out |
| `shrink`, `stretch` | How much its spaces may shrink and stretch in all, as `glue` left them. `stretch` is `Infinity` if any space's is |
| `endChar` | Where the next line starts in `ctx.text` |
| `align` | The `align` result, asked for when first read |
| `ragZone`, `ragTarget`, `ragLastLine` | What `rag` hooks returned, as far as they've run |
| `baseline` | Its baseline |
| `paragraph` | The paragraph's index in the story |

`rag` returns any of:

- `zone`: points of room a ragged line may leave unused at the usual cost. Room past it costs more, steeply: `100 · (past / zone)³`, so 100 at one zone's width past it, without limit, so a line far past its zone costs far more than one just past it. Soft justify returns its tolerance zone; a `rag` after another may read `line.ragZone` and widen it, as Rag shaper and Rag pattern, which have no zone setting of their own, do with Soft justify's.
- `target`: points of room a ragged line should leave. The cost is then for the line's distance from it, either way, so a line too full costs as one too short: 100 at the room between the target and the zone, if that's wider, else the usual cost of the distance. 0 is no target. Room past the zone still costs its steep extra. Rag shaper sets it by its form and ramp, Rag pattern from its pattern.
- `lastLine: true`: the last line's room costs as the others' do. Otherwise the last line's room costs nothing, as it's expected to be short.

### A line built, for `lineEnd`, `placeLine`, `paragraphEnd` and `fitsLine`

The fields of a line tried, and:

| Field | |
| --- | --- |
| `items` | The glyphs and spaces on the line, in order: `{ char, width, isSpace, x }`. `char` is the index in `ctx.text`, -1 for a hyphen or `lineStart` text PTS added. `x` is set once the line is worked out (in `lineEnd`, `placeLine` and `paragraphEnd`). `placeLine` may set `baselineShift`: points to draw the item up (positive) or down, as InDesign's Baseline Shift. It moves only where the item is drawn: the line keeps its breaks, positions and height, so a big shift can reach into the next line |
| `expansions` | Its spaces as `glue` left them, each with `after` and `count`: it follows `items[after]` and holds the `count` items after that (a word space's spaces, a glyph) |
| `pins`, `cost`, `penalty`, `fitness` | Once worked out: the pins kept, how bad the line is, its break's penalty, and TeX's fitness class (0 tight, 1 decent, 2 loose, 3 very loose) |
| `meta` | Notes for later hooks, such as `paragraphEnd`. The demo shows them over the line |

### Pins

A **pin**: `{ at, x }`, `at` being one of:

- `"start"`, `"end"`: the line's start or end.
- `"space"`, with `near` (0 to 1): of the line's word spaces, the one whose center, at natural widths, is nearest that share of the line's natural width, the first of two as near; its center is held. A line without a word space has no such pin.
- `"letter"`, with `letter` (one character), `matchCase` and `near`: the same, of the line's letters that are `letter`, lower or upper case alike unless `matchCase`.

`required: true` makes the line not fit at all unless the pin is met, instead of dropping it. A dropped modifier's pins cost the line a million, so that they're given up only when nothing else fits, or when keeping them would overstretch spaces worse than that; `dropCost` sets that cost instead (the highest in the list), 0 for a pin held only if it fits. `limit` sets how bad overstretched spaces may get before the pins are dropped, instead of their `dropCost` (the highest in the list), dropping them still costing their `dropCost`; a line kept past its `dropCost` costs no more than it. So a line may give up sooner without ever costing less than one that doesn't, which would have the paragraph composer break it into several it gives up on. `alone: true` makes a pin kept or dropped on its own, not with the modifier's others. Soft justify's pins have both, so with Center on a word space holding a space where they can't both be met, the end that can still reach its place does.

A **break candidate**, for `breakPenalty`: `{ kind, char, penalty }`, `penalty` being its own (a hyphen's, from the Hyphenation settings, with the Better Spacing–Fewer Hyphens slider). `kind` is `"space"`, `"hyphen"`, `"dash"` (after a hyphen, en or em dash between two words) or `"end"` (the paragraph's end), `"tab"` (after a tab), `"line-end"` (after a forced line break, U+2028: a line can't run past one, so it's its only break there), or, where the text breaks by UAX #14 (the demo, `options.lineBreaks`; the plug-in, ICU's, beside Chinese and Japanese and between Thai words), `"char"` (anywhere else it allows: between Chinese or Japanese characters, between Thai words, after a slash, the last in the demo only); a soft hyphen's break is a `"hyphen"`; also `"inside"` (inside a word: between Hangul syllables, when nothing else fits or every other line's spaces stretch past the tolerance; and, in the demo as in InDesign, anywhere between letters when not even part of the word fits otherwise; Line breaks (Korean) limits them or forbids them). `char` is where the next line would start in `ctx.text`.

With `ctx.startChar`, where the line starts, a penalty of 10000 makes a limit:

```js
// Flush left, ragged right, with no line longer than a number of characters.
export default {
  id: "char-limit",
  name: "Character limit",

  params: {
    maxChars: { type: "number", default: 75, min: 1, max: 1000, step: 1, label: "Max characters" },
  },

  // Forbids a break that makes the line longer than maxChars. Spaces inside
  // the line count, those at its start and end don't; an added hyphen does.
  breakPenalty(candidate, ctx, params) {
    let count = Array.from(ctx.text.slice(ctx.startChar, candidate.char).trim()).length;
    if (candidate.kind === "hyphen") count += 1;
    return count > params.maxChars ? 10000 : 0;
  },
};
```

`Array.from` counts characters, not UTF-16 code units, so an emoji counts once.

### On some of the text: character styles

A modifier can be applied to some of a paragraph's text, by a character style, as well as to paragraphs. In the demo's Character styles panel, Add a modifier lists those with `ranged: true`; it's given to the text selected, its settings changed there, as a paragraph's are. The engine puts it in the paragraph's stack after the paragraph style's modifiers, once for each set of settings, and gives it `params.ranges`: the `{ start, end }` in `ctx.text` it's applied to, in order. A ranged modifier works on those alone; without `params.ranges` (in a paragraph style's stack), on the whole paragraph. `inRanges(params.ranges, char)` in util.js says whether a character is in them, true without ranges.

```js
import { inRanges } from "public-typesetting-system/util.js";

// Spaces in the text it's applied to don't stretch.
export default {
  id: "rigid-spaces",
  name: "Rigid spaces",
  ranged: true,
  glue(space, ctx, params) {
    if (space.kind === "space" && inRanges(params.ranges, space.char)) space.stretch = 0;
  },
};
```

The built-in ranged modifiers are listed in `character.js`, not `index.js`: Highlight (or a box), Marks (kenten, over or under letters, words or syllables, or between syllables, drawn over or under the text), Label (a chord over a lyric, a gloss under a word, or a tag left or right of the text, with room made), Gradient (across the column or along the text), Color by place (each line's first letter or word, its last word, the letter on the column's middle), Hide (a blank to fill in, redacted, or nothing, the text's room kept), Jitter (letters turned, raised and sized at random, seeded), Word rotate (the text turned as one, about its left, middle or right, on the baseline or halfway up), Wave and Tornado (letters up and down a wave, or round a circle, by where they are across the column, as Godot's RichTextLabel effects, still), Humane title and Humane body (Humane Type's: letters set a little off by hand, and lines on hand-drawn paths), FlowType (size, tracking, scale, baseline and skew flowing in waves, after Beetroot's script), Ramp (a size or axis changing across the text), Sperrsatz (German letterspaced emphasis), Monospace (each character in a cell of one width: full or half width, the widest's, or a width given; wider ones squeezed to it, or all scaled to it), Fit to width (scaled or tracked to a width), Keep together (a penalty for a break inside), Exempt from justification, Warichu (the text in lines of its own inside the line, engine.js's `warichu` run attribute), Ruby (a reading set small over or under the text, as one group never broken or a reading per character, reaching over kana beside it, engine.js's `ruby` run attribute). The engine takes a run's modifiers as `run.modifiers`, each `{ id, params }`.

### Drawing with a line: decorate

`decorate(line, ctx, params)` returns shapes drawn with a kept line, once its items are where they're drawn: x on the page as the items' are, y in points up from the line's baseline, so a shape moves with its line. Each is one of

- `{ kind: "rect", x, y, width, height, radius }`: `y` its bottom, `radius` its corners', optional;
- `{ kind: "path", d }`: SVG path data, y up;
- `{ kind: "glyph", font, gid, size, x, y }`: a glyph, `y` its baseline; `ctx.shape(text, { font, fontSize })` gives the glyphs of some text, each with its `font`, `gid`, `size`, `width`, `dx` and `dy`;

with, all optional, `fill` (a CSS color or `"none"`; black by default), `stroke`, `strokeWidth` (points; 1), `opacity` (0 to 1) and `layer` (`"under"` the line's text, `"back"` behind all the text, drawn before any line so it never covers another line's letters, or `"over"` it, the default). Compose keeps them as `line.decorations`, so they're kept with the paragraph between composes, and the renderers draw them. They don't change the line's height or anything set: a shape that needs room asks for it some other way, as Marks does between syllables with `gaps` and `glue`.

`decorate` may also set an item's paint, `item.paint`: render.js's Paint (`fill`, `tint`, `stroke`, `strokeWeight`, `underline`, `skew`, `verticalScale`, `rotate`, degrees counterclockwise about the middle of the glyph's advance; `rotateAbout`, `{ angle, x, y }`, the glyph turned about a point of the line, `x` as items' are, `y` points up from the baseline, after all else, so glyphs given one turn as one; `offsetX` and `offsetY`, points it's drawn moved right and up, the line set as it was), drawn over what the text's own formatting paints it. So Gradient and Color by place color letters by where they are, Hide draws them with `fill: "none"`, Jitter turns them, Word rotate turns them together, and Wave and Tornado move them. An item with no character of the text (a line's hyphen, a list marker) is drawn with the paint set on the letter's item before it (at the line's start, after it), so a hyphen moves and turns with its letter. Merge with what's there, `item.paint = { ...item.paint, fill }`, so modifiers before yours keep theirs. The line's items are its own copies, so this changes no other line.

util.js helps: `stretchesIn(line, ranges)` gives the items in ranges next to each other as drawn, each `{ items, x0, x1, start, end }`, and `extentOf(items, { ink })` how far they reach above and below the baseline, by their ascent and descent, or by their glyphs' ink.

### ctx

| Field | |
| --- | --- |
| `text` | The paragraph's text |
| `nextText` | The next paragraph's text, or `null` for the story's last |
| `lineIndex` | The line's number in the paragraph, from 0 |
| `startChar` | Where the line starts in `ctx.text`, so `ctx.text.slice(ctx.startChar, candidate.char)` is the line's text up to a break. 0 in `styleRuns` and `firstBaseline`; the last line's in `paragraphEnd` |
| `isLastLine` | Whether it's the paragraph's last line. Not known in `lineSpan` and `lineStart` |
| `span` | The line's span (also `line.span`) |
| `frame` | `{ x, y, width, height }`: the frame (or column) the text is in. Lines are narrower by the paragraph's indents: a line's own room is `ctx.span` |
| `style` | The paragraph's `fontSize` and `leading` (a number, or `"auto"`: `autoLeading` of the size, 1.2 unless set); its Justification settings: `wordSpacing`, `letterSpacing` and `glyphScaling`, each `{ min, desired, max }`, in fractions (word spacing 0.8, 1, 1.33 is 80%, 100%, 133%); and its `indents`, below |
| `hyphenationPoints()` | In `gaps`, `glue` and `decorate`: where the hyphenator would break the text, in its runs' languages, whatever the hyphenation settings: the starts of syllables after the first, as Marks uses them. Demo only |
| `shape(text, run)` | The glyphs of some text, in the paragraph's style with `run`'s attributes over it (`{ font, fontSize }`, or a run as `styleRuns` gets it), each with its `char` in that text and its `width`: so `styleRuns` can measure text in its runs, as Fit to width does. Demo only |
| `measure(text)` | The width of some text in the paragraph's font and size, for checking whether something fits. Spaces are at their plain width and letters unspaced and unscaled, so it matches the line only while desired word spacing is 100%, letter spacing 0% and glyph scaling 100% |
| `lineState` | What the line before returned from `lineEnd`; `{}` on a paragraph's first line |
| `state` | What the paragraph before returned from `paragraphEnd`; `{}` at the story's start |

`ctx.style.indents` is `{ left, right, firstLine }`, in points, as in the Paragraph panel: `left` and `right` come off every line, and `firstLine` more off the first line's left (negative for a hanging first line). Hooks that run before there are lines, such as `styleRuns`, have no `ctx.span`, so they work a line's width out from these:

```js
const { left, right, firstLine } = ctx.style.indents;
const widthOf = (lineIndex) => ctx.frame.width - left - right - (lineIndex === 0 ? firstLine : 0);
```

That's the width with nothing in the way; text wrap, and other modifiers' `lineSpan`, can make lines narrower still.

### Right-to-left text

In the demo, a right-to-left paragraph (Arabic, Hebrew) reaches your hooks mirrored, so you write one modifier for both directions. A line starts at its span's `x0` and ends at `x1`, `align` 0 is the start, pins and positions are measured the same way, and `ctx.frame` and its wraps are mirrored too. The engine flips the lines back after `paragraphEnd`. `ctx.style.direction` says which it is, if a modifier needs to know. `ctx.style.indents.left` is the start side here as well: the paragraph's right indent. An x you keep in `state` for the next paragraph is in this paragraph's coordinates, so it means nothing to a next paragraph in the other direction: mirror it, `2 * ctx.frame.x + ctx.frame.width - x`, as Continue X keeps its x as on the page, or keep the direction with it, as Run-in does. On a row shared with a paragraph in the other direction, that paragraph is at your line's end.

Text in both directions in one paragraph (numbers or an English name in Arabic, an Arabic quote in English) reaches your hooks in logical order too, as if all of it ran the paragraph's way. The engine solves such a line in the order it reads on the page: a run in the other direction is turned around where it lies. So justification, alignment and pins come out as you set them, a pin on a word space or letter inside such a run included. Positions you read after the solve (`lineEnd`, `placeLine`, `paragraphEnd`) are where the items are on the page, so a run in the other direction reads right to left in them; those lines get `line.meta.reordered`. InDesign hands right-to-left paragraphs to its own composer, so there your hooks don't see them yet.

`lineState` and `state` are how a modifier remembers something: there's no access to other lines, which aren't final while a line is tried, and no globals (below). Keep them plain data (numbers, strings, lists and objects of those); PTS saves them as JSON.

```js
// Every other paragraph's lines flush right.
export default {
  id: "every-other",
  name: "Every other paragraph right",

  align(line, ctx) {
    return (ctx.state.everyOther ?? 0) % 2 === 1 ? 1 : 0;
  },

  paragraphEnd(lines, ctx) {
    return { everyOther: (ctx.state.everyOther ?? 0) + 1 };
  },
};
```

Name the keys after your modifier: every modifier's results are merged into the one `state` and `lineState`.

## util.js

`import { applyLimits, isWordSpace } from "public-typesetting-system/util.js";`

| Export | |
| --- | --- |
| `applyLimits(space, { shrink, stretch })` | Lets a space shrink and stretch as far as the Justification settings allow. `{ stretch: false }` lets it only shrink |
| `isWordSpace(space)` | Whether it's a space between words (kind `"space"` or `"sentence"`), not letter spacing or a glyph |
| `lastVisible(line)` | The index of the line's last item that isn't a trailing space, or -1 |
| `inkExtent(line)` | `{ left, right }`: the x of the line's first and last visible items' edges, once worked out; `null` for an empty line |
| `naturalCenters(line)` | For a built line: every visible item's and expansion's center at natural width, from the line's start, as `{ item, center }` or `{ expansion, center }` |
| `eachNaturalCenter(line, visit)` | The same, without making a list: calls `visit(item, expansion, center)` for each, with the other index -1 |
| `axisOf(line, params)`, `AXIS_POSITION` | A position across the span from `params.position` (0 to 100%) as `{ fraction, x }`, and the setting for it, as the axis modifiers use |
| `restyle(runs, start, end, attributes)` | For `styleRuns`: the runs with the text from `start` to `end` given `attributes`, such as `{ fontSize: 24 }` |
| `RUN_LEADING`, `leadingFor(params)` | For `styleRuns`: a setting for the leading of resized text, auto or the paragraph's, and the attributes it gives |
| `inRanges(ranges, char)` | For a ranged modifier: whether `ctx.text[char]` is in `params.ranges`; true without them |
| `stretchesIn(line, ranges)`, `extentOf(items, { ink })` | For `decorate`: the items in ranges next to each other on a line, as drawn, and how far items reach above and below the baseline (above) |

## Building on a built-in modifier

A built-in modifier is an object like yours, so you can import it and change part of it:

```js
import semiJustify from "public-typesetting-system/semi-justify.js";

// Semi-justify, with the ragged lines centered.
export default { ...semiJustify, id: "semi-center", name: "Semi justify, centered", align: () => 0.5 };
```

Or use it beside yours in the stack: put Justify first and your modifier after it, and yours only needs what's different.

## Rules

- **Same input, same output.** PTS calls hooks many times, in any order, for lines it may not keep, and again when the text is set again. No randomness, no clocks, no counters or caches kept between calls in the file. What carries over goes through `lineState` and `state`. A paragraph whose text, settings, start and `state` are as before may not be set again: its lines, and what its hooks returned, are kept from last time. In a frame without text wrap, one that only moved up or down is moved, unless a hook read or set `line.baseline`: so don't work out a line's position from anything else, such as `ctx.frame` and `ctx.lineIndex`. Likewise one that only got another index, after a paragraph was added or removed before it, keeps its lines, unless a hook read `ctx.paragraphIndex` or `line.paragraph`.
- **No browser or system.** Hooks run in plain JavaScript: no DOM, no `fetch`, no files, no timers.
- **Change only what the hook is for.** `glue` may change its space's `natural`, `shrink`, `stretch`, `limits`, `more`, `priority`, `overstretch` and `kind`; `placeLine` may write `line.meta` and items' `baselineShift`; `lineSpan` and `styleRuns` return new spans and runs. The other hooks only read what they're given and return something. Lines tried share their items with each other and with later sets of the text, so an item changed in `lineEnd` changes them all.
- **Be quick.** `rag`, `align`, `pins` and `breakPenalty` run for every line tried, a few thousand in a long paragraph, each time the text is set again (in InDesign, as you drag a frame); `glue` for every space. Searching the whole paragraph's text on every call is too slow. A line a pin holds doesn't use `align`, so it's asked for only when read. A `paragraphEnd` result that changes makes InDesign set the paragraphs after it again, so return only what later paragraphs need (`{}` when they need nothing).
- **Errors.** In InDesign, a hook that throws is skipped (and logged once), and one that runs for more than a second is stopped. In the demo, the error shows in place of the text.

## When something's wrong

In InDesign, turn the log on:

```
touch ~/Library/Logs/PTS.log
```

It says which of your files loaded ("Loaded the user's modifier …"), which were left out and why ("A user's modifier file is left out, …"), and any hook that threw, with its error. `rm ~/Library/Logs/PTS.log` turns it off.

The demo shows problems loading a file under the file input, and a hook's error in place of the text (and in the browser's console). Its Overlays draw each line's pins, slack (ragged space left over) and `meta` over the text, which shows what your hooks did; it's the quickest place to try a modifier.

A document using a modifier that isn't on this computer sets its paragraphs with the rest of their stacks, and the log names it.

## In InDesign and in the demo

The same file runs in both. PTS for InDesign gives hooks a little less, for now:

- Items have only `char`, `width`, `isSpace` and `x`. The demo's also have the glyph, font, size, ascent and descent.
- An anchored object (a graphic in the text) is an item too: its character in `ctx.text` is U+FFFC, `"\uFFFC"`, and its width is the object's. It never has letter spacing or glyph scaling. In the demo its item has `kind: "box"`, and its `ascent` is the object's height.
- A tab (`"\t"`, or the right indent tab `"\u0008"`) is an item too, whose width is set to reach its stop (the left indent is a stop too, as in InDesign); in the demo, `kind: "tab"`. A leader's glyphs are added to a chosen line with `char` −1 and, in the demo, `leader: true`.
- An Indent to Here (`"\u0007"`) is an item 0 wide. The lines after its line start where it's set, so `lineSpan` gets their span starting there.
- `ctx.style` has the size, leading, Justification settings and indents; the demo's also has the font, hyphenation, composer settings and Single Word Justification (`singleWord`), so in InDesign a line of one word is set as with Align Left. There's no `ctx.paragraphIndex`.
- `ctx.measure` doesn't kern, and measures in the paragraph's first font.
- `paragraphStart` and `fitsLine` aren't called; a file with them is left out.
- `decorate` isn't called, a `"color"` setting has no field, and there are no character styles' modifiers: `params.ranges` is never given, so a ranged modifier in a paragraph style's stack works on the whole paragraph. `ctx.hyphenationPoints` and `ctx.shape` aren't there.
- `styleRuns` changes the size text is set and drawn at, not its own attributes: the Character panel still shows its size.
- A move of `firstBaseline` up, onto lines already used, is ignored.
- A `baselineShift` on `lineStart` text is left out: that text moves with the line's first character. A hyphen PTS added moves with the character before it.
