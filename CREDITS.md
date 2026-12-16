# Credits and acknowledgements

PTS is by Heikki Lotvonen. This file lists the code, fonts, data and ideas that PTS uses or builds on, and the people who helped. Use it to find who made each part, where PTS uses the part and which licence applies. Each licence file is next to the files that it covers.

A modifier is a JavaScript file that changes how PTS breaks, spaces or aligns lines. Section 5 gives the source of each modifier that comes from other people's work or ideas.

## 1. Code

PTS uses the code in this section. The file `pts.mjs` contains copies of harfbuzzjs, bidi-js and @cto.af/linebreak, so their licences also apply to `pts.mjs`.

- **[harfbuzzjs](https://github.com/harfbuzz/harfbuzzjs)** (MIT, © the harfbuzzjs project authors) is the WebAssembly build of [HarfBuzz](https://harfbuzz.github.io/). PTS uses harfbuzzjs to shape all text. The harfbuzzjs subsetter made the smaller font files for Chinese, Japanese and Korean (section 2).
- **[bidi-js](https://github.com/lojjic/bidi-js)** by Jason Johnston (MIT) implements the Unicode Bidirectional Algorithm. PTS uses bidi-js for paragraphs that mix left-to-right and right-to-left text.
- **[@cto.af/linebreak](https://github.com/cto-af/linebreak)** by Joe Hildebrand (MIT) implements the Unicode Line Breaking Algorithm (UAX #14). PTS uses @cto.af/linebreak to find line breaks in scripts without word spaces, such as Chinese and Thai.
- **[QuickJS](https://bellard.org/quickjs/)** by Fabrice Bellard and Charlie Gordon (MIT) runs the modifier files inside the InDesign plug-in. [indesign/third_party/README.md](indesign/third_party/README.md) gives the QuickJS version and the files that the plug-in includes.
- **[esbuild](https://esbuild.github.io/)** by Evan Wallace (MIT) builds the npm package. The package does not contain esbuild.
- **The Adobe InDesign Plug-in SDK** is necessary to build the plug-in. Adobe's licence applies to the SDK.

## 2. Fonts

The demo uses the fonts in this section. All of them are under the [SIL Open Font License 1.1](https://openfontlicense.org/). The licence of each font is next to the font file in [fonts/](fonts/).

- **EB Garamond**, © 2017 The EB Garamond Project Authors (Georg Duffner and Octavio Pardo, [github.com/octaviopardo/EBGaramond12](https://github.com/octaviopardo/EBGaramond12)).
- **Noto Serif**, **Noto Naskh Arabic**, and **Noto Serif** Bengali, Devanagari, Gurmukhi, Khmer, Lao, Myanmar and Thai, © The Noto Project Authors ([github.com/notofonts](https://github.com/notofonts)).
- **Noto Serif JP, SC and KR**, © Google Inc. These fonts come from Source Han Serif by Adobe. The demo uses subsets of these fonts. The scripts `fonts/subset-*.mjs` list the characters that each subset keeps.

## 3. Hyphenation patterns

In the browser, PTS hyphenates US English with the patterns by Gerard D.C. Kuiken (© 1990, 2004, 2005). The patterns are unmodified copies from the [hyph-utf8](https://github.com/hyphenation/tex-hyphen) package. [hyphenation/NOTICE.txt](hyphenation/NOTICE.txt) contains their licence. The InDesign plug-in uses InDesign's own hyphenation instead.

The demo also hyphenates 78 other languages and spellings with their hyph-utf8 patterns. The demo fetches each language's patterns from jsDelivr when text in that language first needs them. The fetched files come from the hyph-utf8 release `CTAN-2024.12.31`, and this repository has no copies of them. Each language's authors and licence are in the header of its `.tex` file in hyph-utf8. [demo/hyphenation-languages.js](demo/hyphenation-languages.js) lists the languages.

## 4. Algorithms and standards

PTS implements the published methods and standards in this section.

- **Knuth and Plass.** The paragraph composer is the part of PTS that chooses all the line breaks of a paragraph together. The paragraph composer uses the total-fit method from Donald E. Knuth and Michael F. Plass, "Breaking Paragraphs into Lines" (1981).
- **Liang.** The hyphenator uses the algorithm from Frank M. Liang, *Word Hy-phen-a-tion by Com-put-er* (1983), as TeX does.
- **TeX.** Several modifiers copy features of TeX by Donald E. Knuth. TeX justify copies interword glue and the space factor. Hanging indent copies `\hangindent`, and Paragraph shape copies `\parshape`. Bind short words copies the tie (`~`). Composer settings copies `\looseness` and `\emergencystretch`.
- **The hz-program.** Hermann Zapf developed the hz-program with URW (Peter Karow) to improve justified text. The hz-program justified lines by small changes to glyph widths, and set punctuation slightly into the margin. PTS does the same with glyph scaling, the width axis of variable fonts and optical margin alignment. Adobe acquired the hz-program, and the InDesign paragraph composer builds on its ideas.
- **Adobe InDesign.** PTS has the same paragraph settings as InDesign, such as word spacing, letter spacing, glyph scaling and hyphenation. As a result, the InDesign plug-in can read these settings from InDesign, and the browser demo gives the same settings the same meaning. PTS also has InDesign's two composers: the single-line composer and the paragraph composer. For ragged text, the cost of a line in the PTS paragraph composer comes from a fit to InDesign's line breaks. The fit used 97 paragraphs (`tests/break-probe.mjs`). Some modifiers copy other InDesign features, for example Balance ragged lines.
- **microtype.** The optical margin amounts in PTS are close to the protrusion tables of microtype, a LaTeX package by Robert Schlicht.
- **Unicode.** PTS follows UAX #9 for bidirectional text, UAX #14 for line breaks and UAX #29 for grapheme clusters.
- **Japanese text layout.** The Japanese modifier and the engine follow the W3C *Requirements for Japanese Text Layout* (JLReq) and CSS Text. These rules control three things:
  - which characters cannot start or end a line (kinsoku), for example a small kana such as ゃ at the start of a line;
  - the space between Japanese and Latin characters, a quarter em by default;
  - the space around punctuation at the start and the end of a line.
  For punctuation at the end of a line, the Japanese modifier also offers the rules of JIS X 4051.
- **Arabic justification.** Kashida is the lengthening of the joins between Arabic letters. PTS lengthens at most one join in each word. Microsoft's rules for Arabic justification rank the joins of a word in six levels of priority. PTS uses these rules in the order that LibreOffice gives them. For each word, PTS lengthens the join with the highest priority that the font allows.
  - Example: In a word with an initial seen, the join after the seen has the highest priority.
  - Example: PTS never lengthens the join between lam and alef, because the two letters form one ligature.

## 5. Modifiers

This section gives the source of each modifier that comes from other people's work or ideas. Each entry first says what the modifier does, then where it comes from.

The entries use these terms:

- The measure is the width of a line.
- A justified line fills the measure: PTS stretches or shrinks its spaces.
- A ragged line keeps its natural spacing and ends before the end of the measure.
- The rag is the uneven edge that ragged lines make.

### 5.1 Justification and the rag

The modifiers in this section control which lines are justified and what shape the rag has. Fraser Muggeridge's essay "Cuts and Tears as Justified and Unjustified Typesetting: From Bayer to the Kindle" (*Inscription* 6, pp. 118–129) collects many of their examples. In those examples, designers mostly made these settings by hand. The modifiers make them automatically.

- **Semi justify** justifies a line only when the justification settings allow it. Otherwise the line stays ragged.
  - Source: Heikki Lotvonen, "[Semi-Justified Text](https://blog.glyphdrawing.club/semi-justified-text/)" (2025). That post lists its own sources:
    - Jim Williams, *Type Matters!* (2012). The book tells how the advertising agency Cogent Elliott asked for "semi-justified" text in the 1980s.
    - A [Briar Press discussion](https://www.briarpress.org/20536) that calls the method "half justification".
    - Fraser Muggeridge's talk [*Justified and unjustified setting (at the same time)*](https://vimeo.com/1059643515).
  - Examples from Fraser Muggeridge's research for "Cuts and Tears":
    - Herbert Bayer's *Visual Communication, Architecture, Painting* (1967) is justified, except for lines whose last word does not fit. Those lines stay ragged.
    - At large text sizes with justification on, the Kindle also leaves such lines ragged.
    - In *An Essay on Typography* (1931), Eric Gill changed the word spacing of single lines to get a semi-justified edge.
  - Example that Heikki Lotvonen found: Lucas a Sancto Edmundo's *Vita poetica per omnes aetatum gradus deducta* (Tyrnavia: Friedl, 1693) also has semi-justified lines (look at page 200, for example). Scans: [Piarist library](https://pkk.piarista.hu/system/files/field/edokumentum/2023/vita_poetica_150.pdf), [Bayerische Staatsbibliothek](https://www.digitale-sammlungen.de/view/bsb10609614).
- **Soft justify** widens the spacing of ragged lines that end far from the end of the measure, so that all lines end close to it.
  - Source: Johannes Ammon, "[Better Justification for the Web](https://finaltype.de/en/topics/better-justification-for-the-web)", which calls the method soft justification.
  - Related example: Dieter Roth's design for *Birtingur* (1957) is ragged, but lines that end close to the measure are justified.
- **Alternate justified–rag** justifies the odd lines and leaves the even lines ragged.
  - Example: Lucas Luccini put a blank box on every second line of justified text (2016).
  - Example: Studio Lin (Alex Lin) made a "justified rag" for Naoya Hatakeyama's *Excavating the Future City* (2018).
- **Rag pattern** makes ragged lines end at a repeating series of distances from the end of the measure. For example, the lines can alternate long, short, long, short.
  - Source: Flattersatz, a Swiss method of ragged text with alternating long and short lines. Rudolf Barmettler, Dafi Kühne, Marietta Eugster and Giliane Cachin (ZHdK) teach Flattersatz. *Satztechnik und Typografie* lists its common faults.
  - Example: The studio Norm alternated lines between four widths (2019).
- **Alternate left–right rag** sets the odd lines flush left and the even lines flush right.
  - Example: The essay "Cuts and Tears" uses this alignment in *Inscription*.
- **Rag shaper** lets the lines near the start and the end of a paragraph end further from the measure than the lines in the middle.
  - Source: the "fuzzy D", a rag shape in British practice that the University of Reading taught (Paul Stiff, "The End of the Line", 1996).
  - Source: conversations with Fraser Muggeridge.
- **Rag, no word on air** moves the last word of a line down when the line below does not reach under that word.
  - Source: an idea from Fraser Muggeridge. In Muggeridge's design practice, this work is part of "doing the line endings".
- **Dropline indent** starts the first line of each paragraph at the horizontal position where the previous paragraph ended.
  - Example: Paul Buck's *Lust* (1976). Robert Bringhurst calls this layout "dropline" paragraphs in *The Elements of Typographic Style*.
- **Run-in paragraphs** continues each paragraph on the line where the previous paragraph ended, after a paragraph mark.
  - Example: Benjamin Vizcay León's *[Galería gráfica: revista profesional de artes gráficas](https://www.europeana.eu/item/343/https___hispana_mcu_es_lod_oai_bivaldi_gva_es_10000022959_ent0)*, no. 1 (May 1921). Biblioteca Valenciana Digital holds the scan.

Note: Giliane Cachin's [Alternative Layout System](http://www.alternativelayoutsystem.com) (2024) is a set of InDesign scripts for line endings that InDesign does not offer. Of the work listed in this file, the Alternative Layout System is the closest to the PTS modifiers.

### 5.2 Other modifiers

- **Center verse** centers the lines of a poem as a block, with every line flush left from one edge.
  - Source: the TypeDrawers discussion "[Dream big: your ideal composition/typesetting software](https://typedrawers.com/discussion/5369/dream-big-your-ideal-composition-typesetting-software)".
- **Cascading word sizes** makes the first word of a paragraph the largest and each following word smaller, down to the paragraph's size.
  - Source: Pierre-Simon Fournier, *Manuel typographique* (1764–66).
- **Shift paragraph ends** moves the first characters and the last characters of a paragraph in opposite directions.
  - Source: an idea from Arja Karhumaa.
  - Example: Arja Karhumaa first used this layout in *[Säihkyvät utopiat](https://kustantamo.sets.fi/kirja/saihkyvat-utopiat/?attribute_pa_format=nidottu)*, an essay mixtape by Aurora Ala-Hakula, Maaria Ylikangas and Arja Karhumaa (Kustantamo S&S, 2022).
- **Monospace** puts each character in a cell of the same width.
  - Source: the CSS property `text-transform: full-width`. Heikki Lotvonen made a [demo of full-width letters](https://hlnet.neocities.org/full-width-letters).
- **Kashida (Arabic)** lengthens the joins between Arabic letters before the word spaces stretch. The Lengthen option "Last line's last word" puts all the extra length of a paragraph's last line into one word. That word is the last word on the line that can take kashida.
  - Source: the "Last line's last word" option is an idea from Hares Bassil.
- **Humane title** moves each letter by a random amount, as if a person set the letters by hand. **Humane body** draws each line on a curved path, as if a person wrote the line by hand. **FlowType** changes the size, tracking and scale of the letters in a wave along the text.
  - Source: InDesign scripts by Beetroot design group ([labs.beetrootdesign.com](https://labs.beetrootdesign.com/?pro=humane)): *Humane Type* v1.5 (CC BY 4.0) and *FlowType* 1.0 (MIT).
- **Wave** moves letters up and down along a wave. **Tornado** moves letters around a circle.
  - Source: the `[wave]` and `[tornado]` effects of the RichTextLabel in [Godot](https://godotengine.org/) (MIT, © the Godot Engine contributors).
- **Mesostic** aligns the lines so that a string reads down a vertical axis.
  - Source: the mesostics of John Cage.

## 6. Help with scripts and languages

- **Hares Bassil** helped greatly with Arabic text in PTS.
- **So-Hyun Bae** helped greatly with Hangeul, the Korean script.
- **So-Hyun Bae** also suggested how to space French punctuation. The French punctuation spacing modifier uses those suggestions.

## 7. Inspiration

The projects in this section also work on line breaking and page layout. They are a general inspiration for PTS. PTS does not contain their code.

- [justif](https://github.com/lyallcooper/justif)
- [Pretext](https://pretextjs.dev/)
- [Ragshape](https://ragshape.com/)
- [Paged.js](https://pagedjs.org/)
- [typeset](https://github.com/bramstein/typeset/) by Bram Stein
- [newbreak](https://github.com/simoncozens/newbreak) by Simon Cozens
