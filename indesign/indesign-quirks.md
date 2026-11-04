# InDesign quirks

What InDesign 21.6 did that its SDK documentation doesn't say, or says otherwise, as Untext ran into it: what happened, how it was found, and what Untext does about it. Kept so the next surprise starts from what's known. Sections of [../plan-develop.md](../plan-develop.md) have the longer stories.

## Text and composition

### Metrics kerning comes summed along the run

`IPairKernDict::SingleStyleKerns(vertical, style, glyphs, xKerns, yKerns, bufSize)` is documented to give each pair's kern: "if the first 2 glyphs are … 'W' 'A' then xKerns[0] will be kern pair value". With **Optical** kerning it does. With **Metrics** it gives them summed: each value is the total kerning up to that glyph. For a PT Sans run the values went -0.048, -0.048, -0.204, -0.204, -0.204, -0.252, -0.444, … reaching -28.4 pt by the run's end.

- **Symptom:** taken as pair kerns, the sums made long runs ever narrower, so lines took in too much text, ran past the frame and were drawn backwards. Short runs looked only tight. Any font with metrics kerning: PT Sans, Minion Pro (InDesign's default font and kerning).
- **Found** (Nov 3, 2026) by logging every value: the differences between neighbours were the same for the same glyph pair every time (glyphs 85→73: +0.072 pt in all 744 places), as pair kerns are.
- **Untext:** uses the other form, `SingleStyleKerns(vertical, style, PMRealGlyphPoint* strike, number)`, which moves glyph positions. Each pair's kern is how much nearer the next glyph came, whichever way InDesign sums (`UtxText::Shape`). `MultiStyleKern`, for one pair across two runs, is unaffected.

### `ApplyFeatures` needs a script tag

`IFontInstance::ApplyFeatures` is documented to use the font's writing script when given none. It applies nothing then. Untext passes the language's OpenType script and language tags, or `latn` and the default language (`UtxText::Shape`).

### A composer has drop caps to do itself

InDesign leaves Drop Caps to the composer: `ICompositionStyle::GetDropCapInfo` gives the settings, and nothing else happens unless the composer sets the cap. The first wax line records it with `IWaxLine::SetDropCapIndents`. `IFontInstance::GetGlyphBBox` doesn't say which way its y goes. The Adobe composers size a cap that has a character style by scaling the automatic size by the style's size over the text's (12 pt text, 2 lines, a 30 pt style: about 85 pt). Untext's drop caps, which read descents either way and took a style's size as it is, are parked on the branch `drop-caps` (plan-develop 13); on master, a paragraph with a drop cap is set as if it had none.

### Nested styles only while asked for

The compose scanner applies nested styles (Drop Caps and Nested Styles, the Drop Cap's character style) only between `IComposeScanner::StartComposingNestedStyles` and `StopComposingNestedStyles`, which are undocumented. The drop caps on the branch `drop-caps` call them around composing and rebuilding; master doesn't, so nested styles don't apply to Untext's paragraphs.

### One paragraph per row, one row per wax line

- A paragraph never starts mid-row, after another's end: the Adobe Paragraph Composer leaves the rest of the row empty (test T1, plan-develop 3). Untext does the same.
- Two wax lines on one row draw, but break the cursor and clicking there: a click lands in the earlier line, and the cursor moved into the later one is drawn tiny (T3). So a `firstBaseline` that moves a paragraph up onto rows already used is ignored.
- One wax line holding text of two paragraphs is taken, but InDesign's paragraph bookkeeping then breaks for every paragraph after it.

### Wax lines are rebuilt alone

Glyph runs aren't saved with a document. InDesign keeps each wax line's tiles, height and flags, and calls `RebuildLineToFit` to make its runs again, one line at a time, with no room for a composer's own data. So Untext sets each line again as it was set (`UtxFindLineStart` replays the lines before it), and a modifier's `placeLine` also runs as a line is drawn.

### Glyphs without characters, and ligatures

- Glyphs a modifier adds (a run-in ¶) work when drawn at no width, shifted back with `AddGlyph(glyph, 0, offset)`, and mapped to the line's first character. Given widths of their own, the character spanned them and the cursor and selection went wrong (T7).
- A ligature's other characters are invisible glyphs of no width, so the cursor can't stop inside a ligature (T6).

### Anchored objects

An anchored object's character is U+FFFC, its object the kInlineBoss in the owned item strand, drawn as a `kWaxILGRunBoss` run with `IInlineGraphic::SetGraphic`. With auto leading, the SDK's single-line composer sample takes the object's height times the auto leading as the line's leading, which leaves space above a tall object; Untext takes the height itself.

## Panels and dialogs

### Composers in the menus only from model plug-ins

Declared a UI plug-in, Untext's composers worked but were missing from InDesign's composer menus. It's a model plug-in, InDesign and InCopy, not InDesign Server, as it links the UI framework.

### Panel widgets aren't laid out

A palette panel's widgets need frames of their own: with frames at 0 they lay on one another, and buttons of no size didn't show. Nor is a panel added to a dialog at runtime laid out (below).

### Paragraph Style Options never asks for plug-in panels

An `IDList` naming the dialog's boss, its service and `kTextPanelSelectableCreatorImpl` with `CREATE_TEXTPANEL_DATA` were all tried: the dialog never asks. So an idle task (`UtxStyleDialogWatcher`) looks at the frontmost dialog every 250 ms and adds Untext's panel with `AddDialogPanel`, every time, as the dialog loads its panels after it shows. The list down the dialog's side is a tree view (class 0x6ED) made as the dialog opens, so it is made again (`ITreeViewMgr::ChangeRoot`) once the panel is added. `ShowDialogPanel` does nothing to it.

### Don't delete the widget whose event is being handled

Deleting a panel row's widget while InDesign handled its click crashed InDesign, in its keyboard focus code. Untext makes its rows once and shows or hides them.

### A panel's controls outlive its observer

InDesign may delete a palette panel's observer and make a new one, on a new panel boss, whose panel already has the controls Untext made at runtime for the old one (logged Nov 3, 2026: "60 controls there before, 0 made"). Untext listed the controls to observe only as it made them, so the new observer observed none of them: the Add button, from the panel's resource and observed on its own, worked, and every row button, checkbox and param did nothing. When it happened depended on InDesign, not on Untext's code, so it came and went between builds and was first blamed on a Modifiers Folder button. Untext now lists the controls every time it attaches, making only those not there (`UtxStackView::MakeRowsAndParams`), and logs each attach.

## Plug-in life

- **Quitting:** objects InDesign gave (drawing styles, fonts) mustn't be released after InDesign's own are gone. Released by Untext's script host as it was destroyed at quit, they crashed InDesign.
- **Release builds:** the release build of InDesign loads only release builds of plug-ins, and ignores `PlugInConfig.txt`.
