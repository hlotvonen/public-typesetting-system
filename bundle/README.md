# Public Typesetting System

By Heikki Lotvonen.

A paragraph composer for the web: it breaks text into lines and places them, the way InDesign's composers do, except that every step can be changed by *modifiers*: small JavaScript objects that decide how spaces stretch, where lines may break and how each line is aligned. It's the engine of the PTS plug-in for InDesign, and the same modifier files work in both.

It shapes text with [HarfBuzz](https://github.com/harfbuzz/harfbuzzjs) and, for mixed left-to-right and right-to-left text, uses [bidi-js](https://github.com/lojjic/bidi-js). PTS doesn't import either one itself: you import them and pass them in, from wherever you like.

## With npm

```sh
npm install public-typesetting-system harfbuzzjs
npm install bidi-js   # only for mixed directions in a paragraph (Arabic or Hebrew with Latin, say)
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

## As a script

Two files, for a page without a build step, from any npm CDN:

- **`pts.mjs`**: everything in one file (about 290 KB gzipped, mostly HarfBuzz). It also exports `loadFont`, `shape` and `bidi`, ready to use.

  ```html
  <script type="module">
    import { compose, createFrame, loadFont, shape, bidi, modifiers, render } from "https://cdn.jsdelivr.net/npm/public-typesetting-system@0.1.0/pts.mjs";
  </script>
  ```

- **`pts-core.mjs`**: PTS's code only (about 40 KB gzipped), with `shaperOf` and `bidiOf` as in the npm package. Import HarfBuzz and bidi-js from where you like:

  ```js
  import * as hb from "https://cdn.jsdelivr.net/npm/harfbuzzjs@1.6.3/dist/index.mjs";
  import { shaperOf } from "https://cdn.jsdelivr.net/npm/public-typesetting-system@0.1.0/pts-core.mjs";
  const { loadFont, shape } = shaperOf(hb);
  ```

Both are ES modules, and they work in module workers too.

## Hyphenation

PTS hyphenates with TeX's patterns (Liang's algorithm). It comes with none: pass `createHyphenator()` the text of a language's `.pat.txt` file, and of its `.hyp.txt` file of exceptions if you like, from [hyph-utf8](https://github.com/hyphenation/tex-hyphen/tree/master/hyph-utf8/tex/generic/hyph-utf8/patterns/txt). Without a `hyphenate`, text isn't hyphenated.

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

MIT. `pts.mjs` includes harfbuzzjs and bidi-js, both MIT; their licences are at the top of the file.
