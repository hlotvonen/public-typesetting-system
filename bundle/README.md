# Public Typesetting System

By Heikki Lotvonen.

A paragraph composer for the web: it breaks text into lines and places them, the way InDesign's composers do, except that every step can be changed by *modifiers*: small JavaScript objects that decide how spaces stretch, where lines may break and how each line is aligned. It's the engine of the PTS plug-in for InDesign, and the same modifier files work in both.

It shapes text with [HarfBuzz](https://github.com/harfbuzz/harfbuzzjs); for mixed left-to-right and right-to-left text it uses [bidi-js](https://github.com/lojjic/bidi-js), and for line breaks in scripts without spaces [@cto.af/linebreak](https://github.com/cto-af/linebreak). PTS doesn't import any of them itself: you import them and pass them in, from wherever you like.

## With npm

```sh
npm install public-typesetting-system harfbuzzjs
npm install bidi-js   # only for mixed directions in a paragraph (Arabic or Hebrew with Latin, say)
npm install @cto.af/linebreak   # only for line breaks by UAX #14 (Chinese, Japanese, Thai…)
```

```js
import * as hb from "harfbuzzjs";
import { compose, createFrame, shaperOf, createHyphenator, render, modifiers } from "public-typesetting-system";

const { loadFont, shape } = shaperOf(hb);
const font = loadFont(new Uint8Array(await (await fetch("EBGaramond.ttf")).arrayBuffer()), "EB Garamond");
const hyphenate = createHyphenator(patterns, exceptions); // optional, see below

const registry = Object.fromEntries(modifiers.map((modifier) => [modifier.id, modifier]));
const story = {
  paragraphs: [{
    text: "Typography is the art and technique of arranging type…",
    style: {
      font, fontSize: 12, leading: 15,
      composer: "paragraph", // or "single-line", the default
      modifiers: [{ id: "justify", enabled: true, params: {} }],
    },
  }],
};
const frame = createFrame(0, 0, 320, 400); // x, y, width, height in points
const result = compose(story, frame, { shape, hyphenate, modifiers: registry });

document.body.innerHTML = render(result, story, frame); // SVG; or drawCanvas(canvas, result, frame, scale)
```

harfbuzzjs loads its WebAssembly file from beside its own module, as `new URL("harfbuzz.wasm", import.meta.url)`, which Vite, webpack, esbuild and Node all handle.

For mixed directions, pass a `bidi` too:

```js
import bidiFactory from "bidi-js";
import { bidiOf } from "public-typesetting-system";

compose(story, frame, { shape, bidi: bidiOf(bidiFactory()), modifiers: registry });
```

Without it, each paragraph is set in one direction, which is all text in one script needs.

For line breaks by the Unicode Line Breaking Algorithm (UAX #14), pass `lineBreaks`, made from [@cto.af/linebreak](https://github.com/cto-af/linebreak) (`npm install @cto.af/linebreak`):

```js
import * as linebreak from "@cto.af/linebreak";
import { lineBreaksOf } from "public-typesetting-system";

compose(story, frame, { shape, lineBreaks: lineBreaksOf(linebreak), modifiers: registry });
```

Chinese and Japanese then break between characters, Thai, Lao, Khmer and Myanmar between words (by the browser's `Intl.Segmenter`), and every script around punctuation as Unicode says ("and/|or"). A paragraph's `lineBreak`, `"strict"` (the default) or `"normal"`, says whether small kana may start a line, as CSS's `line-break`. Without it, lines break after spaces, tabs and dashes between words, which is enough for most text in Latin, Greek, Cyrillic, Arabic and Hebrew.

## As a script

Two files, for a page without a build step, from any npm CDN:

- **`pts.mjs`**: everything in one file (about 305 KB gzipped, mostly HarfBuzz). It also exports `loadFont`, `shape`, `bidi` and `lineBreaks`, ready to use.

  ```html
  <script type="module">
    import { compose, createFrame, loadFont, shape, bidi, lineBreaks, modifiers, render } from "https://cdn.jsdelivr.net/npm/public-typesetting-system@0.1.0/pts.mjs";
  </script>
  ```

- **`pts-core.mjs`**: PTS's code only (about 40 KB gzipped), with `shaperOf`, `bidiOf` and `lineBreaksOf` as in the npm package. Import HarfBuzz, bidi-js and @cto.af/linebreak from where you like:

  ```js
  import * as hb from "https://cdn.jsdelivr.net/npm/harfbuzzjs@1.6.3/dist/index.mjs";
  import { shaperOf } from "https://cdn.jsdelivr.net/npm/public-typesetting-system@0.1.0/pts-core.mjs";
  const { loadFont, shape } = shaperOf(hb);
  ```

Both are ES modules, and they work in module workers too.

## Hyphenation

PTS hyphenates with TeX's patterns (Liang's algorithm). It comes with none: pass `createHyphenator()` the text of a language's `.pat.txt` file, and of its `.hyp.txt` file of exceptions if you like, from [hyph-utf8](https://github.com/hyphenation/tex-hyphen/tree/master/hyph-utf8/tex/generic/hyph-utf8/patterns/txt). Without a `hyphenate`, text isn't hyphenated.

`readPatterns()` reads a pattern file of another format into what `createHyphenator()` takes. It reads hyph-utf8's `.pat.txt` and `.hyp.txt` files, TeX's `.tex` files and LibreOffice's `.dic` files. Pass it the file's text, or its bytes for a `.dic` file in an encoding other than UTF-8. It also gives the file's hyphenmins, where the file has them: the fewest letters before and after a hyphen that the patterns were made for. A file with no patterns and no exceptions throws an error.

```js
const { patterns, exceptions, leftmin, rightmin } = readPatterns(await (await fetch("hyph_fi_FI.dic")).arrayBuffer());
const finnish = createHyphenator(patterns, exceptions, { leftmin: leftmin ?? 2, rightmin: rightmin ?? 2 });
```

`compose()` calls `hyphenate(text, language)` with each run's language. `byLanguage()` makes one `hyphenate` from hyphenators by language tag. A tag without a hyphenator falls back to the same tag without its last subtag: `en-GB` uses the `en-gb` hyphenator if there is one, else the `en` one. Text with no language uses the fallback, the second argument. Text in a language with no hyphenator isn't hyphenated.

```js
const hyphenate = byLanguage({ "en-us": english, "en-gb": british, en: english, fi: finnish }, english);
```

The paragraph style's `hyphenation.language` hyphenates the paragraph in another language than its `language`, without changing how the text is shaped. For example, `{ language: "en", hyphenation: { enabled: true, language: "en-gb" } }` sets English text with British hyphenation. A run with a language of its own keeps that language.

## Modifiers

`modifiers` are the built-in ones. Your own are objects of the same shape, added to the registry. `modifiers/README.md` is the guide to writing them.

A modifier file can import PTS's built-in modules as `public-typesetting-system/<file>`, such as `import { applyLimits } from "public-typesetting-system/util.js"`. With npm, those imports work as they are. To load files a user chooses, as text:

```js
import { loadModifierFiles } from "public-typesetting-system";

const files = await Promise.all([...input.files].map(async (file) => ({ name: file.name, text: await file.text() })));
const { modifiers: loaded, problems } = await loadModifierFiles(files);
for (const { modifier } of loaded) registry[modifier.id] = modifier;
```

Their `public-typesetting-system/<file>` imports get the very modules PTS uses. A file that can't load, or whose id is taken, is left out and listed in `problems`.

## Licence

MIT. `pts.mjs` includes harfbuzzjs, bidi-js and @cto.af/linebreak (with its @cto.af/unicode-trie-runtime), all MIT; their licences are at the top of the file.
