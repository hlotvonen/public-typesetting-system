# Public Typesetting System for InDesign

By Heikki Lotvonen.

The InDesign C++ composer plug-in for the engine described in ../docs/plans/plan.md. It adds two composers to the composer menus (Paragraph panel menu, Paragraph Style Options → Justification, Control panel), as the demo's two:

- **Public Single-line Composer** chooses one line at a time: the longest line the solver can set, or the one before it if that costs less.
- **Public Paragraph Composer** chooses a paragraph's lines together, as TeX does (Knuth and Plass): the breaks with the least total demerits, trying the longest line and up to six shorter ones from each break, within a tolerance of 200. It sets the whole paragraph in one go, from its start, as the Adobe Paragraph Composer does. Lines of different heights (a word in a larger size or leading) are set as the single-line composer sets them: each row is asked for with the height of its first line's first character, and asked for again with the line's own height when the line is taller. Beside a wrap object, a row's later tiles can't hold a line taller than its first.

What InDesign does that its SDK doesn't say, as PTS found it (kerning, drop caps, panels): [indesign-quirks.md](indesign-quirks.md).

The port follows the order in ../docs/plans/plan-develop.md, section 6. So far (steps 12 to 14) PTS sets its own lines:

- Lines break after spaces, after a hyphen, en or em dash between two letters or numbers ("well-known", "1990–2000", break kind `"dash"`, as the demo's), after a tab (kind `"tab"`), at hyphenation points (below), at forced line breaks and at the paragraph's end. Each row's tiles (text wrap) are filled left to right; paragraph indents apply. A paragraph ending partway along a row leaves the rest of the row empty, as in InDesign.
- Glyphs go where the solver (`source/PtsSolver.cpp`, the port of `solver.js`) puts them, with the paragraph's modifiers (below): the demo's own modifier files, run in QuickJS. The Justification settings make each line's expansions, as the demo's: word spaces at the desired word spacing, letter spacing between letters (in the space width of the letter's font) and each glyph at the desired glyph scale. A modifier that justifies may use their minimum and maximum, in that order: word spaces, then letters, then glyph scaling. A glyph scaled is drawn at its scale (the font matrix of its wax run).
- Hyphenation follows the Hyphenation settings: with Hyphenate off, lines break at discretionary hyphens only; with it on, also at the points InDesign's hyphenator for the text's language gives (`RecomposeHelper::GetHyphenator`), in words with at least so many letters, after the first and before the last so many, capitalized words and the last word if allowed. A word with a discretionary hyphen breaks only there. Text with No Break on (Character panel) doesn't break between two of its characters, at a space or a hyphenation point, but at a forced line break; a word too long for its line still breaks inside as a last resort, where InDesign would overset it. The hyphen limit holds in both composers; the paragraph composer adds TeX's demerits for hyphenated lines in a row and before the last line, as the demo. A hyphen break costs 50, the demo's default, in the middle of the Better Spacing–Fewer Hyphens slider, nothing at Better Spacing and 5000 at Fewer Hyphens: the slider's factor (`GetHyphenationPenaltyFactor`, 0 to 4, its position over the middle's squared) to the power log 100 / log 4, as the demo makes of its slider. Past the middle, the paragraph composer's tolerance grows by as much, so a looser line may stand in for a hyphen. The log records each factor it sees with what a hyphen then costs. A word in the document's hyphenation exceptions, its user dictionary (`GetHyphenationExceptions`), breaks at the points they give, or not at all if they give none; other words at the hyphenator's, which is told whether to check the user dictionary too. With `PTS-verbose`, the log names each word the exceptions hyphenated. Both composers keep the Hyphenation Zone, in ragged text only, as InDesign's do (its documentation gives it to the single-line composer only; indesign-quirks.md): a word isn't hyphenated if the line ending before it is short by less than the zone. A line counts as ragged if its spacing took less than half the room it was short by, so a justified one has no zone, whatever the alignment or modifiers say. The hyphen is a glyph after the line's last character, of no width and mapped to it, so the cursor and selection keep their places.
- Glyphs are shaped with the OpenType features the text's attributes turn on, as InDesign's composers work them out (`ICompositionUtils::GetCalculatedOTFeaturesList`): ligatures, discretionary ligatures, contextual alternates, small caps, figure styles, fractions, ordinals, swashes, titling, stylistic sets, superscript and so on. Only substitutions are applied (`IFontInstance::ApplyFeatures`); kerning comes from the text's kerning method (Metrics, Optical), or from its manual kerning, which replaces it after each character it's on, and tracking is added. With `PTS-verbose`, the log gives each set of features once. A ligature's glyph is on its first character and the others get an invisible glyph of no width, so a wax run has as many glyphs as characters; a feature that makes more glyphs than characters (a decomposition) leaves its run unshaped. Not yet: horizontal scale checks; the features of Arabic and Hebrew text, which HarfBuzz shapes, are still ligatures and contextual alternates only.
- Tabs go to the paragraph's tab stops (`ICompositionStyle::GetTabRuler`), measured from the frame's edge: each to the first stop past where it starts that the text after it fits before, the text up to the next tab or the line's end starting there, ending there, centered on it or with its first align-on character (Align to Decimal) there; past the last stop, the default stops every so far apart. A tab with no stop left in the line is a space. Its stop's leader fills it, on a grid from the frame's edge so leaders line up from line to line. A line with tabs starts at its span's start whatever its alignment, so in justified text only the text after the last tab is justified; a modifier's required pin that contradicts a tab's is dropped. A tab ending a line has no width. The right indent tab (Shift-Tab) ends its text at the line's end. An Indent to Here (Cmd-\\) starts the paragraph's lines after its line where it's set, in place of the left indent (the right, right to left), measured from the parcel's edge. Not yet: tabs in right-to-left paragraphs, which are set but not checked, and get no leaders.
- Optical Margin Alignment, in the Story panel (Type › Story), is followed: each line's first and last visible glyphs, an added hyphen too, hang past the margins by InDesign's own amount for them at the panel's size (`IEdgeAlignDict`), so the line's span is that much wider before it's fitted, whatever its modifiers. A paragraph with Ignore Optical Margin (Paragraph panel menu) doesn't hang. Modifiers see the span without the hang in `ctx.span`, and with it in `line.span`. A line a modifier's `lineStart` text starts (a ¶, say) doesn't hang at its start.
- A paragraph with no modifiers on is set as its InDesign alignment says (Align Left, Center, Right, the four Justify ones), with the same modifiers: Justify and Center, and for Align Right and Justify All Lines two that only this fallback has. Towards and Away from Spine are flush to the side of the page the spine is on, or the other, by each line's page (since Nov 24, 2026; plan-parity.md 3.6). With modifiers on, they set the alignment and InDesign's is ignored.
- Right-to-left paragraphs and Arabic and Hebrew text are set by PTS (../docs/plans/plan-scripts.md, section 6): bidi levels from macOS's ICU, Arabic and Hebrew shaped with InDesign's own HarfBuzz (from its WRServices framework, looked up at run time), lines mirrored so modifiers see them start at the span's start, and wax runs in the order they read on the page, as the World-Ready Composer builds them. Latin text is set as before. Since Nov 22, 2026 the Indic scripts, Thai, Lao, Khmer and Myanmar, and Latin with combining marks are shaped with HarfBuzz too, and a line may break between two words of Thai, Lao, Khmer or Burmese, which ICU's dictionaries find (plan-scripts.md, Q.1); and justified, the gaps between those words stretch after word spaces, as far as Word gaps (Thai) lets them (Q.3). Greek, Cyrillic, Armenian and Georgian are set as Latin is (plan-parity.md, 2.6), and Korean too, breaking between syllables, and beside Hanja, only when a word doesn't fit or the spaces would stretch too far (plan-scripts.md, R.1). Since Nov 22, 2026 Chinese and Japanese are set by PTS too, in the Basic Multilingual Plane (R.2): a line may break between two of their characters where ICU's line breaks (UAX #14) allow it, strictly (no line starts with a closing bracket, a full stop, small kana or ー), and kanji, kana and their punctuation aren't kerned, each an em; a paragraph with ruby, warichu or kenten still goes to Adobe. A quarter em goes between a kanji or kana and a Latin letter or digit beside it, shrinking to an eighth and stretching to a half, and justified, the gaps between kanji and kana stretch after word spaces and those, up to a quarter em, then past it, as Thai's do (R.3); with a kinsoku set whose type is Push In First, a line that fits by shrinking is never pushed out. With HarfBuzz there, kanji, kana and their punctuation are shaped with it, with `chws` (consecutive punctuation set solid as the font says), and the half em beside a bracket's, comma's or middle dot's ink (its aki, which the font's `halt` takes out) may shrink in a justified line, the middle dots' first, before Japanese–Western spacing (R.4). At a line's edges (R.5) an opening bracket starting it is set solid, and punctuation ending it keeps its aki if the line fits with its word spaces shrunk, else drops it; with a kinsoku set whose hanging type isn't None, a comma or full stop hangs past the line's end when dropping isn't enough. The Japanese modifier sets all of it over InDesign's settings (R.6): Kinsoku (Strict, Normal or Loose), Japanese–Western spacing, the gaps' max, the line head and line end, hanging, and Push in first or Best for the paragraph. Indic syllables are kept whole, with no letter spacing under a headline (Q.2). With the Headline modifier, Devanagari's, Bengali's and Gurmukhi's headline stretches between the syllables it joins, and is drawn across each join a line stretched, by an adornment on its run (Q.4). Kashida comes from the Justification dialog: any method but Standard turns it on, up to the Kashida Width, and Insert Kashidas off in the Character panel leaves a letter out; or from the Kashida modifier, with its Ligatures and Lengthen. A kashida never goes inside a ligature or where a tatweel would change a contextual form: each word takes its best join a typed tatweel leaves the rest of the word as it was (InDesign's HarfBuzz is too old to say so itself), and Ligatures: Break sets a word whose best join is inside a ligature as if a tatweel were typed there.
- A paragraph PTS can't set yet goes to the Adobe Paragraph Composer: tables and other markers, bullets and numbering (whose marker only Adobe's composers can draw: indesign-quirks.md), and vertical text. One with a script PTS doesn't shape goes to the Adobe World-Ready Paragraph Composer instead, as do right-to-left paragraphs and the scripts above if HarfBuzz can't be found. So does any line PTS fails to compose or rebuild.
- A footnote or endnote reference is set as its number (`ICompositionUtils::GetCalculatedTextString`), in a run of its own in the reference's style, so superscript as InDesign's Footnote Options make it; each line holding one is marked (`IWaxLine::SetHasOwnedItem`), and InDesign lays out the footnotes and keeps the text above them, and sets the endnotes in their own story. In right-to-left lines a reference goes with the word before it (its bidi level, even at a line's end), its number left to right.

## Modifiers

A paragraph's modifiers are its **PTS modifiers** attribute: a paragraph attribute holding the stack as JSON, a list of modifiers in stack order, each `{ "id", "enabled", "params" }` as in the demo. Paragraph styles hold it, so it is inherited through Based On, and paragraphs can override it, like any paragraph attribute. It is saved with the document; a document that has it asks for PTS when opened without it.

The **Public Typesetting System panel** (Window › Public Typesetting System) edits it for the selected text, as the Paragraph panel edits other paragraph attributes:

- A line at the top says whose modifiers the selected paragraphs have: "Uses the modifiers of paragraph style “Body”", "Overrides the modifiers of paragraph style “Body”", "Paragraph style “Body” has no modifiers: InDesign's alignment applies", or that the selection has several paragraph styles.
- It shows a row for each modifier in the selection's stack, in a list that scrolls: a checkbox to turn it on or off; its name; ↑ and ↓ to move it; × to remove it. A click on a row selects it and shows its settings. **Add** puts the modifier chosen beside it at the end, and selects it.
- Below the rows are the settings of the selected modifier, made from its `params` declaration: a number or text field, a menu for a choice, a checkbox for on or off. A length or type size (a param with a `unit`) has InDesign's measurement field instead, in the document's units (Horizontal, or Text Size, in Units & Increments): it takes any unit typed, such as "20pt" or "7mm", when Return, Tab or a click elsewhere commits it, and shows it in the document's units. In a number field, Up and Down arrow keys step the number by the param's `step` (1 without one), 10 steps with Shift, within its range, and apply it at once. A number out of its range, or not a number, isn't taken, and the panel says why. A setting left at its default isn't stored.
- A warning below that line says when the text has modifiers on but isn't set with a Public composer, which they need: "Change the paragraph's composer to Public Paragraph Composer for modifiers to apply", or "some paragraphs'" for paragraphs with different composers. Choose Public Paragraph Composer or Public Single-line Composer in the Paragraph panel's menu, or in Paragraph Style Options › Justification. With no modifiers on, there's no warning: the text is set by its alignment either way.
- Each edit applies at once to the selected paragraphs, as an override of their paragraph style; the Paragraph Styles panel's Clear Overrides takes them back to their style's. With no modifiers, the override is an empty stack: InDesign's alignment, not the style's modifiers.
- A stack is checked before it is applied (known modifiers, params they accept), and each edit can be undone.

**Paragraph Style Options** (and New Paragraph Style) has a **Public Typesetting System** panel too, with the same rows, for the style being edited:

- It starts with the style's stack, or, if the style has none of its own, its Based On style's.
- The same warning, "Change the style's composer…", shows when the style has modifiers but not a Public composer: the one chosen in the dialog's Justification panel, or else its Based On style's.
- Each edit is written to the style at once. Preview shows it, Cancel undoes it and OK keeps it, with the dialog's own changes, as one step to undo. A new style is written only on OK.
- InDesign doesn't ask plug-ins for panels in this dialog, so PTS watches for it to open (an idle task) and adds its panel to it.

With the attribute not set, which is where every document starts, or with no modifiers on, a paragraph is set as its InDesign alignment says (above). (Until step 16, a file, `~/Library/Application Support/PTS/modifiers.json`, chose stacks by paragraph style name; PTS no longer reads it.)

The modifiers are the demo's own files, `../modifiers/*.js`, unchanged, run in QuickJS (`third_party/README.md`). The build copies them into the plug-in, `PTS.InDesignPlugin/Versions/A/Resources/modifiers`, and PTS loads `index.js` from there the first time a paragraph needs a modifier. So a change to a modifier file reaches InDesign with the next build and install, and a restart.

**Your own modifiers** go in `~/Library/Application Support/PTS/modifiers/`, which PTS makes if it isn't there. Each `.js` file there is a module whose default export is a modifier, as the demo's are, and is loaded after the built-in ones, by file name; its modifier shows in the Add menu of the Public Typesetting System panel and of Paragraph Style Options. How to write one: [../modifiers/README.md](../modifiers/README.md), which PTS also copies into that folder as `Writing a modifier.md`, replacing it when it differs.

- A file may import the others in that folder (`import { half } from "./helper.js"`) and the built-in modules as `public-typesetting-system/<file>` (`import { applyLimits } from "public-typesetting-system/util.js"`). Modules load from those two folders only.
- A file with no default export is for the others to import.
- One that can't load, whose default export isn't a modifier with an `id`, whose id is taken (built-in ones first, then by file name), or that has a hook PTS doesn't call yet is left out, and the log says why; the rest load.
- **Reload Modifiers**, in the Public Typesetting System panel's menu, loads the files again, changed and new ones too, composes every open document's text again with them, and updates the Add menus. No restart.
- **Open Modifiers Folder**, in the Public Typesetting System panel's menu, opens that folder in the Finder.
- A document using a modifier this machine doesn't have sets its paragraphs with the rest of their stacks, and the log names it.

The demo loads such files too: **Your modifier files** in its Modifier stack panel, chosen together so they can import each other.

A modifier's `params` go over its defaults, as in the demo's stacks: `[{ "id": "center-on-word-space", "params": { "position": 40 } }]`.

The engine calls every hook the demo's modifiers have: `direction`, `languageSettings` (its `wordGap` only), `styleRuns`, `glue`, `align`, `pins`, `breakPenalty`, `lineEnd`, `lineSpan`, `lineStart`, `firstBaseline`, `placeLine` and `paragraphEnd`, with `ctx.isLastLine`, `ctx.span`, `ctx.text`, `ctx.nextText`, `ctx.lineIndex`, `ctx.startChar`, `ctx.lineState`, `ctx.state`, `ctx.frame`, `ctx.measure` and `ctx.style` (`fontSize` and `leading` at the paragraph's start, `wordSpacing`, `letterSpacing`, `glyphScaling`, and `indents`: Left Indent, Right Indent and First Line Left Indent, which come off the lines' tiles). All 24 of the demo's modifiers run. A modifier with a hook the engine doesn't call (`paragraphStart`, `fitsLine`, which none of the demo's has) is left out, and the log says so.

- `styleRuns` gets the paragraph's runs as InDesign has them, `{ start, end, fontSize, leading, noBreak }` (leading `"auto"` for auto leading; `noBreak` only where the text is No Break), and may change `fontSize`, `leading` and `noBreak`; what it leaves out of `fontSize` and `leading` keeps the text's own, and a run without `noBreak` isn't No Break, as in the demo. The text is then measured and drawn at those sizes (`SetFontMatrix` on its wax runs, as test T2 does), and its lines take that leading, but the text's own attributes don't change: the Character panel still shows the size the text has. `"auto"` is the text's auto leading (Justification settings) times the new size. The log records each paragraph a modifier resized, and the auto leading factor once.

- `ctx.frame` is the parcel's content bounds (the frame, or its column) where the paragraph is composed; paragraphs set again for their state are taken to be in the same one.
- `ctx.measure(text)` adds up the glyph advances of the paragraph's first font, without kerning.
- `firstBaseline` gets and returns a baseline, a wax line's composition y: the bottom of its row. A move down is followed. A move up, onto rows already used, is ignored, so a run-in paragraph would start on a row of its own, with its ¶, indented to where the paragraph before ended; that's why the Run-in paragraphs modifier is for the web only: the plug-in leaves it out (`WEB_ONLY` in `source/PtsScript.cpp`), so it isn't in the panels' Add menus: two wax lines on one row break InDesign's cursor and clicking (test T3, ../docs/plans/plan-develop.md, section 3), and one wax line can't hold two paragraphs' text. `PTS-test-overlap` (below) puts them on the shared row anyway.
- `lineStart`'s text, such as `run-in-paragraphs`'s ¶, is drawn by PTS in the paragraph's first font: its glyphs go in a wax run of their own with the line's first character, which they're mapped to, as a tab's leader glyphs are mapped to the tab (test T7). Selecting that character selects the mark with it. The log records each such run's character and glyph counts.

**Anchored objects** (a graphic or frame pasted into the text) are set by PTS too, with the paragraph's modifiers. Their character (U+FFFC, `ctx.text`) is an item as wide as the object takes on the line, as `IAnchoredObjectData::CalculateWaxLineImpact` says: an inline object its width, an above line or custom positioned one none. It's drawn in a wax run of its own (`kWaxILGRunBoss`), as the SDK's single-line composer does. It isn't shaped, kerned, letter spaced or glyph scaled, and a line doesn't break beside it unless there's a space. Its height above the baseline raises the line's ascent, so a line starting a frame drops below it; with auto leading it raises the leading to that height, so there's no space above it, and with a fixed leading it doesn't, so a tall object reaches into the line above, as in InDesign. With `PTS-verbose`, the log gives each object's kind, width and height. Above line objects take only height, which may not match the Adobe composers' spacing.

Lines are set in the parcel's coordinates (a frame's, or its column's): a line's span runs from its tile's x to x plus its width, and items' x are in the same coordinates, so an x carried from one paragraph to the next (`relative-indent`) means the same place. `lineSpan` narrows a line's span when it is composed; the wax line keeps the narrowed span as its tile's x and width, so rebuilding and replay set the line in it without asking again. `glue` is called for each of a line's spaces, in one call into the script per modifier and line (`GlueEach`, `pts.glueEach`); `rag`, `align` and `pins` see a light line (`PtsLightLine`), and anchor pins (`at: "space"`, `"letter"`) become pins on the word space or item they hold (`PtsEvaluateLine`). `rag`'s zone, target and last line go to the solver's ragged cost (`PtsSolverLine::ragZone`), as solver.js's. `placeLine` may write `line.meta`, which `paragraphEnd` reads; changes it makes to anything else are dropped, so a rebuilt line is the line that was chosen.

The paragraph composer tries most lines without building them (`source/PtsFast.cpp`, ../docs/plans/plan-performance.md 5.6): the paragraph's spaces are glued once, in one `glue` call per modifier for the whole paragraph, and a tried line's light line and cost come from running totals of them (`PtsSolveSums`). Only the lines it chooses are built and solved. Lines are built anyway when a modifier has `lineEnd`, for the paragraph's last line, for a line with `lineStart` text, a tab or text in both directions, and when a pin is by index or an anchor pin can't tell which of two it holds. `align` is asked for while lines are tried only if a modifier has `pins`. The single-line composer builds every line it tries.

A line's index and line state come from the lines before it in its paragraph. The paragraph composer, which sets them all at once, has them. Composing or rebuilding one line on its own counts the tiles holding text in the paragraph's earlier wax lines and, if a modifier has `lineEnd`, sets those lines again in order for the state they leave (`source/PtsReplay.cpp`; plan-develop.md 3.12). Replays are remembered, so rebuilding a paragraph line by line sets each earlier line once. A break's `kind` may also be `"line-end"`, a forced line break, or `"inside"`, inside a word: between Hangul syllables when its word doesn't fit or every line without the break stretches past the tolerance, as in the demo (Line breaks (Korean) limits or forbids them through `breakPenalty`), or anywhere when not even part of a word fits.

`ctx.state` is what the paragraphs before left, through `paragraphEnd`. A paragraph whose modifiers have no `paragraphEnd` passes it on unchanged, so a heading between two stanzas doesn't restart a mesostic; one whose modifiers have it merges their results over it. (In the demo every paragraph has the same stack, where the two come to the same.) PTS remembers the state each such paragraph leaves; a paragraph that needs one not yet remembered sets the earlier paragraphs' lines again from their wax lines, back to the last one remembered or the story's start. When composing a paragraph changes the state it leaves, PTS marks the text up to the end of the next paragraph that reads it for composing again, which carries the change down the story. A modifier is taken to read `ctx.state` only if it has `paragraphEnd`, as all the demo's do.

A hook that throws is skipped, and logged once; one that runs for more than a second is stopped. If the modifier files can't be loaded at all, the log says why and PTS uses its C++ versions of `justify`, `semi-justify` and `align-center` instead. Those also make up the alignment fallback, with two more of its own: flush right, and Justify with the last line too.

A modifier turned off (`"enabled": false`) is left out. The log (below) says when a stack can't be read, and which modifiers it leaves out and why.

## Log

PTS writes what it hands to the Adobe Paragraph Composer, and any failure, to `~/Library/Logs/PTS.log`, but only while that file exists:

```
touch ~/Library/Logs/PTS.log     # turn logging on
rm ~/Library/Logs/PTS.log        # turn it off
```

While `~/Library/Logs/PTS-verbose` also exists, it logs every line it sets too: its modifiers, width, word spacing, cost and state, and for each paragraph how many tried lines were measured from totals and how many built. That slows composing down, so it's off otherwise.

While `~/Library/Logs/PTS-timing` also exists, each second with any composing logs a `Timing` line: how many times each part of composing ran and how long it took, from `Recompose` and `RebuildLineToFit` down to reading text, line breaking and evaluating lines. Parts inside others count in both.

While `~/Library/Logs/PTS-adobe-probe` also exists, every PTS paragraph goes to the Adobe Paragraph Composer (or the World-Ready one, as above) and the log records what it does: where each `Recompose` starts and how far it gets, each rebuilt wax line's tiles and text spans, and, in paragraphs that go to the World-Ready Composer, its runs: each run's class, position, glyphs and widths, how its characters map to its glyphs, and the World-Ready Composer's own data on it, if any. PTS sets nothing meanwhile, so paragraphs with modifiers are set as their InDesign alignment says. It's for finding out how InDesign's own composers do something (test T1 in ../docs/plans/plan-develop.md, section 3; test S1 in ../docs/plans/plan-scripts.md, section 6). Delete the file to get PTS back.

While `~/Library/Logs/PTS-list-probe` also exists, each paragraph with bullets or numbering logs its list settings when it is composed (list type, bullet character, numbering style, separator, start, alignments, left and first-line indents) and each of its lines when it is rebuilt: its tiles, its bullet offset (`IWaxLine::GetBulletNumberOffset`), each run's class, text, x and width, and the adornments on each run, by class, drawing pass and data class, InDesign's marker being `kBNTextAdornmentBoss`. List paragraphs go to the Adobe composers, so it logs their lines: what PTS would have to match. It found why PTS can't set them (indesign-quirks.md) and is kept for probe L2 (../docs/plans/plan-parity.md, 3.4).

While `~/Library/Logs/PTS-footnote-probe` also exists, each paragraph with a footnote or endnote reference logs what its composer is given and does, PTS's or Adobe's. As it's composed: the helper's owned items, each reference's footnote (`kFootnoteReferenceBoss`) and number (`ICompositionUtils::GetCalculatedTextString`), and the first parcel's growable bottom before and after. As each line holding a reference is rebuilt: its tiles, whether it says it has an owned item (`IWaxLine::GetHasOwnedItem`), and its runs, glyphs and adornments. It's for footnotes in PTS (../docs/plans/plan-parity.md, 2.1).

While `~/Library/Logs/PTS-cjk-probe` also exists, each paragraph with Chinese or Japanese that goes to Adobe's composers (since R.2, only one PTS can't set, as one with ruby) logs as it's composed which composer takes it and which of Adobe's Japanese composers are installed, its language, its kinsoku type, hanging type, kinsoku set (its characters, and what it says of a few) and mojikumi set (`IMojikumiStyle`), and what its font's `chws`, `halt` and `palt` do to 「あ」、。・ through `IFontInstance::ApplyFeatures`. Each of its lines, once Adobe has rebuilt it, logs its text, runs and glyphs. It's probe R.0 (../docs/plans/plan-scripts.md, section 11).

While `~/Library/Logs/PTS-break-probe` also exists, each paragraph logs its lines once it's composed, whichever composer set them (with `PTS-adobe-probe`, the Adobe Paragraph Composer): its hyphenation settings and indents, then each line's natural width (as PTS measures its text, trailing spaces left out), its column's width, and its text, with a hyphen if it ends inside a word. Set a paragraph with it, then again with `PTS-adobe-probe` too, to compare where PTS and Adobe break the same text. It also logs the paragraph as data (`Break probe data:`, JSON: text, widths, hyphenation points, column, font size, settings, line ends and each line's width), which `node tests/break-probe.mjs` sets again in the demo to compare all three (plan-parity.md, probe B1).

Two more switches change how PTS draws lines, for tests in InDesign; they take effect on lines composed a second after the file is made or deleted:

| File in `~/Library/Logs` | What PTS does | Test |
| --- | --- | --- |
| `PTS-test-gaps` | Every second word space on a line is 6 pt wider | T4: glyph positions draw and export as set |
| `PTS-test-runs` | The first word of each line is drawn at 150% of its size and, in a variable font, at its first axis's maximum | T2: runs drawn differently from their text |
| `PTS-test-overlap` | A modifier's `firstBaseline` may move a paragraph's first line up onto rows already used, as `run-in-paragraphs` does: two wax lines on one row, where InDesign's cursor and clicking don't work | T3 |
| `PTS-test-shared-row` | Single-line composer only: a paragraph's last line takes the next paragraph's first words in a second tile, so one wax line crosses the paragraph's end. InDesign's paragraph bookkeeping breaks after it | T3, the other way |

## Layout

```
indesign/
  sdk -> ../../plugin_sdk_21.6.0.57   symlink to the InDesign plug-in SDK, outside this repo
  source/                             plug-in sources (prefix Pts)
  tests/                              tests that run without InDesign (run.sh)
  third_party/quickjs/                QuickJS, unmodified (third_party/README.md)
  build/quickjs/                      its library, built by third_party/build-quickjs.sh (ignored by git)
  build/mac/
    PTS.xcodeproj
    PTS.xcconfig                   includes the SDK's build settings through sdk/
    prebuild.sh                       run by the targets: builds QuickJS, copies ../modifiers into the plug-in
    release_cocoa64/                  build output (ignored by git)
```

The SDK's shared build settings assume projects live inside the SDK. `PTS.xcconfig` includes them through the `sdk` symlink and points their relative paths back into the SDK, so nothing in the SDK is changed. To move to a new SDK, repoint the symlink:

```
ln -sfn ../../plugin_sdk_<version> indesign/sdk
```

## Build

Open `build/mac/PTS.xcodeproj` in Xcode and build the `Release_Cocoa64` target, or from a terminal:

```
cd indesign/build/mac
DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer xcodebuild -project PTS.xcodeproj -target Release_Cocoa64 build
```

(`DEVELOPER_DIR` is only needed while `xcode-select` points at the Command Line Tools.)

The release build of InDesign only loads release builds of plug-ins, and ignores `PlugInConfig.txt`.

The targets add `-Wno-enum-float-conversion`: with current Xcode, an SDK header (`TextDrawPriority.h`) fails to compile without it, the SDK's own samples included.

The script phase that copies the compiled resources (`copyResources.sh`) has `$REZ_COLLECTOR_DIR/frFilePath` as its input. In the SDK's template it has none, so Xcode runs it only once: later changes to `Pts.fr` and `Pts_enUS.fr` (boss classes, strings) never reach the plug-in.

## Tests

The solver (`source/PtsSolver.cpp`, the port of `solver.js`), the engine's line loop (`source/PtsEngine.cpp`, from `engine.js`), the stack's reader (`source/PtsModifierUse.cpp`) and the QuickJS host (`source/PtsScript.cpp`, run on the demo's `modifiers`) are plain C++, so their tests run without InDesign. The solver's are `tests/solver.test.mjs`'s cases:

```
indesign/tests/run.sh
```

`tests/bench.sh` times both composers on a paragraph with each modifier, scripted and C++, at the plug-in's optimization. Pass the number of runs, and part of a stack's name to time only those:

```
indesign/tests/bench.sh 20 continue
```

## Install

Quit InDesign, run the install script and relaunch:

```
indesign/install.sh
```

It replaces any PTS in InDesign's Plug-Ins folder with the release build, asking for an administrator password in a macOS dialog (with Privileges, get admin rights first).

## Release

```
indesign/release.sh
```

builds `build/release/PTS-<version>.dmg`: the release build signed with the keychain's Developer ID Application certificate (hardened runtime, secure timestamp), a link to `/Applications/Adobe InDesign 2026/Plug-Ins` to drag it onto, a read-me, and `Licence.txt` (PTS's MIT licence and QuickJS's); the image signed, notarized and stapled. `--no-notarize` stops after signing. It needs, once per Mac:

- The Developer ID Application certificate and its private key in the login keychain, and Apple's Developer ID G2 intermediate (apple.com/certificateauthority) if the certificate shows as untrusted. `security find-identity -v -p codesigning` lists it.
- A notarytool profile: `xcrun notarytool store-credentials untext-notary --apple-id <Apple ID> --team-id <team ID>`, with an app-specific password from account.apple.com.

The version, bundle identifier and copyright are in `build/mac/PTS.xcconfig`, read by `build/mac/Info.plist`. Ordinary builds stay ad-hoc signed.

## IDs

PTS's ID prefix, `0x1EBC00` in `source/PtsID.h`, is the one Adobe assigned, Nov 2026: `0x1EBC00` to `0x1EBCFF`. Every boss, interface, implementation, action and widget ID is made from it. Documents store the composers' class IDs and the modifiers attribute's, so it must never change: a document set with PTS under another prefix no longer finds its composer. Documents set with development builds, under the placeholder `0x1E3000`, are such documents.
