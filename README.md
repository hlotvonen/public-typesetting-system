# Public Typesetting System

PTS is a paragraph composer whose line breaking and line placement can be changed with small JavaScript modifiers. It runs as a demo page in the browser, as an npm package and as a composer plug-in for Adobe InDesign.

## Running it

The demo needs no build step. Serve this folder with any static server and open the page:

```
python3 -m http.server
```

For the tests, the benchmark and the npm package, install the development dependencies first:

```
npm ci
npm test            # the tests
npm run test:update # rewrite the end-to-end snapshot after an intended change
npm run bench       # time long paragraphs
npm run build       # the npm package, in dist/
```

The plug-in has its own build and tests, described in [indesign/README.md](indesign/README.md).

## What's where

```
index.html     the demo page
src/           the engine: composing, solving, shaping, scripts, rendering
demo/          what only the demo uses: its worker, overlays, samples, tab stops
modifiers/     the built-in modifiers, and the guide to writing your own
bundle/        the npm package's build and guide
tests/         the tests, run with npm test
bench/         the benchmark
fonts/         the bundled fonts and their licences
hyphenation/   TeX's US English hyphenation patterns and their notice
indesign/      the InDesign plug-in
docs/          the spec and plans (docs/plans/plan.md first), and moving to a new Mac
```

To write a modifier, start with [modifiers/README.md](modifiers/README.md).

## Licence

PTS is by Heikki Lotvonen, under the [MIT licence](LICENSE). The fonts and hyphenation patterns keep their own licences, beside them in their folders.
