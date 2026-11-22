# InDesign quirks

What InDesign 21.6 did that its SDK documentation doesn't say, or says otherwise, as PTS ran into it: what happened, how it was found, and what PTS does about it. Kept so the next surprise starts from what's known. Sections of [../docs/plans/plan-develop.md](../docs/plans/plan-develop.md) have the longer stories.

## Text and composition

### Metrics kerning comes summed along the run

`IPairKernDict::SingleStyleKerns(vertical, style, glyphs, xKerns, yKerns, bufSize)` is documented to give each pair's kern: "if the first 2 glyphs are … 'W' 'A' then xKerns[0] will be kern pair value". With **Optical** kerning it does. With **Metrics** it gives them summed: each value is the total kerning up to that glyph. For a PT Sans run the values went -0.048, -0.048, -0.204, -0.204, -0.204, -0.252, -0.444, … reaching -28.4 pt by the run's end.

- **Symptom:** taken as pair kerns, the sums made long runs ever narrower, so lines took in too much text, ran past the frame and were drawn backwards. Short runs looked only tight. Any font with metrics kerning: PT Sans, Minion Pro (InDesign's default font and kerning).
- **Found** (Nov 3, 2026) by logging every value: the differences between neighbours were the same for the same glyph pair every time (glyphs 85→73: +0.072 pt in all 744 places), as pair kerns are.
- **PTS:** uses the other form, `SingleStyleKerns(vertical, style, PMRealGlyphPoint* strike, number)`, which moves glyph positions. Each pair's kern is how much nearer the next glyph came, whichever way InDesign sums (`PtsText::Shape`). `MultiStyleKern`, for one pair across two runs, is unaffected.

### `ApplyFeatures` needs a script tag

`IFontInstance::ApplyFeatures` is documented to use the font's writing script when given none. It applies nothing then. PTS passes the language's OpenType script and language tags, or `latn` and the default language (`PtsText::Shape`).

### A composer has drop caps to do itself

InDesign leaves Drop Caps to the composer: `ICompositionStyle::GetDropCapInfo` gives the settings, and nothing else happens unless the composer sets the cap. The first wax line records it with `IWaxLine::SetDropCapIndents`. `IFontInstance::GetGlyphBBox` doesn't say which way its y goes. The Adobe composers size a cap that has a character style by scaling the automatic size by the style's size over the text's (12 pt text, 2 lines, a 30 pt style: about 85 pt). PTS's drop caps, which read descents either way and took a style's size as it is, are parked on the branch `drop-caps` (plan-develop 13); on main, a paragraph with a drop cap is set as if it had none.

### Bullets and numbering are the composer's, and a third-party one can't make them

The SDK doesn't say who draws a list paragraph's bullet or number. It's an adornment on the first wax run of the paragraph's first line: `kBNTextAdornmentBoss`, with data of class `kBNTextAdornmentDataBoss`, drawn in pass 0. The Adobe Paragraph Composer adds it itself, two for a bullet and one for a number, and starts that run past the marker, at the first tab stop after it. It isn't among the adornments `IDrawingStyle::AddAdornments` adds from the text's attributes, and the bullet offset (`IWaxLine::GetBulletNumberOffset`) stays 0.

- **Symptom:** paragraphs set by PTS showed no bullets or numbers. Their first line started at the indent, with nothing in front.
- **Found** (Nov 21, 2026) with the list probe (`PTS-list-probe`, README), which logs each list line's runs and the adornments on them, for PTS and for the Adobe composer.
- **Why PTS can't do it:** `kBNTextAdornmentDataBoss` has no public interface to fill in. A paragraph's number (its place in the list, its level, lists continuing across stories) and the marker's format aren't public either: the numbered-list interfaces in BNCoreID.h have no headers. Only turning a number into text is public: the numbering style `IBNDrawingStyle::GetNumberingStyle` gives is a service boss with `INumberConverter::NumberToString`. The SDK's sample composers don't do lists.
- **PTS:** a paragraph with bullets or numbering goes to the Adobe Paragraph Composer, or the World-Ready one if its text needs that (`PtsCanCompose`), so its modifiers don't apply. Untried: letting Adobe's composer set the first line and copying its marker adornments and first-run x onto PTS's line with `IWaxRun::GetAdornments` and `AddAdornment`, all public calls (probe L2, docs/plans/plan-parity.md).

### Footnotes are laid out for any composer's lines

The SDK doesn't say what a paragraph composer must do for a footnote reference (U+0004, a `kFootnoteReferenceBoss` owned item), only that committing a line to a parcel "will resolve pending composing, such as footnotes" (`IParagraphComposer::Tiler::GetParcelTileableContentBottom`). Little, it turns out. The Adobe Paragraph Composer draws the number as ordinary text, its glyph standing for the character, in the reference's style (superscript is a Position override Footnote Options put on the character), and marks the line `IWaxLine::SetHasOwnedItem`. InDesign does the rest: it lays out the footnote at the column's bottom and keeps the text above it.

- **Found** (Nov 21, 2026) with the footnote probe (`PTS-footnote-probe`, README) on Adobe's lines, then by PTS setting footnote paragraphs the same way behind a switch: the footnotes came out right, and the cursor moved across the references as usual.
- **PTS:** the number from `ICompositionUtils::GetCalculatedTextString`, in a run of its own (`PtsText`, `PtsLineFitter`), and the mark on each line holding one (`PtsLineBreaker`). The run's drawing style gives a superscript's size and shift, so nothing reads the Position attribute.

### The Hyphenation Zone works in the paragraph composer too

The SDK says the zone is "not used by the paragraph composer" and "controls hyphenation in the single line composer in ragged text" (`IHyphenationStyle::HyphenationZone`), and InDesign's help says the same. The Adobe Paragraph Composer keeps it anyway, as a cost rather than a rule: in ragged text, a hyphen where the line ending before the word would be short by less than the zone costs more, about twice a hyphen's penalty, so it's still taken where the alternative is worse.

- **Found** (Nov 21, 2026) by trying the zone on a ragged paragraph set by each Adobe composer: the paragraph composer's hyphens changed with it.
- **Measured** (Nov 22, 2026, plan-parity.md probe B1): with a 36 pt zone, Adobe's paragraph composer hyphenated words where the line before them would have been 22.5 pt short. Counting such a hyphen's penalty twice fits its breaks best; ruling it out fits far fewer.
- **PTS:** both its composers keep the zone, the paragraph composer as that cost (`TentativeLine::zoned`, engine.js's `linesFrom`), as the single-line one always did (`PtsInHyphenationZone`, PtsEngine.cpp's `LinesFrom`; engine.js's `inZone`). What counts as ragged is PTS's guess: a line whose spacing took less than half the room it was short by.

### Ragged lines a little past the column

Adobe's Paragraph Composer sets an occasional ragged line slightly wider than the column, measured with the widths InDesign's own kerning gives. In 258 logged paragraphs, 41 lines were over: ten by 0.001 pt, the rest by 0.02 to 0.17 pt. It isn't the kern against a following space, because Minion Pro's letters have their plain widths before a space.

- **Found** (Nov 22, 2026, plan-parity.md probe B1): "Entering that gable-ended…" at Minion Pro 10 pt. Adobe's line ending "contemplation, and" is 0.03 pt over the column. PTS can't set that line, so it hyphenates be-witched and the paragraph breaks differently from there on.
- **Measured:** an exact search under PTS's costs sets 190 of the 258 paragraphs as Adobe does with no allowance, 200 allowing 0.01 pt, 206 allowing 0.05 pt, and fewer with more (197 at 0.1 pt).
- **PTS:** never passes the column, by choice. An allowance of 0.05 pt would match those breaks if wanted.

### Nested styles only while asked for

The compose scanner applies nested styles (Drop Caps and Nested Styles, the Drop Cap's character style) only between `IComposeScanner::StartComposingNestedStyles` and `StopComposingNestedStyles`, which are undocumented. The drop caps on the branch `drop-caps` call them around composing and rebuilding; main doesn't, so nested styles don't apply to PTS's paragraphs.

### One paragraph per row, one row per wax line

- A paragraph never starts mid-row, after another's end: the Adobe Paragraph Composer leaves the rest of the row empty (test T1, plan-develop 3). PTS does the same.
- Two wax lines on one row draw, but break the cursor and clicking there: a click lands in the earlier line, and the cursor moved into the later one is drawn tiny (T3). So a `firstBaseline` that moves a paragraph up onto rows already used is ignored.
- One wax line holding text of two paragraphs is taken, but InDesign's paragraph bookkeeping then breaks for every paragraph after it.

### Wax lines are rebuilt alone

Glyph runs aren't saved with a document. InDesign keeps each wax line's tiles, height and flags, and calls `RebuildLineToFit` to make its runs again, one line at a time, with no room for a composer's own data. So PTS sets each line again as it was set (`PtsFindLineStart` replays the lines before it), and a modifier's `placeLine` also runs as a line is drawn.

### Glyphs without characters, and ligatures

- Glyphs a modifier adds (a run-in ¶) work when drawn at no width, shifted back with `AddGlyph(glyph, 0, offset)`, and mapped to the line's first character. Given widths of their own, the character spanned them and the cursor and selection went wrong (T7).
- A ligature's other characters are invisible glyphs of no width, so the cursor can't stop inside a ligature (T6).

### Anchored objects

An anchored object's character is U+FFFC, its object the kInlineBoss in the owned item strand, drawn as a `kWaxILGRunBoss` run with `IInlineGraphic::SetGraphic`. With auto leading, the SDK's single-line composer sample takes the object's height times the auto leading as the line's leading, which leaves space above a tall object; PTS takes the height itself.

## Right-to-left text

Found Nov 8–9, 2026, setting Arabic with InDesign's own HarfBuzz (from WRServices) and comparing PTS's wax with the World-Ready Composer's: the probe (`PTS-adobe-probe`) logs what it builds, and with `PTS-verbose` and `PTS-cursor-probe` PTS's lines are read back, with the line's log and where InDesign puts the cursor for each character (`IWaxHitTest::GetLocationOf`). The longer story is in [../docs/plans/plan-scripts.md](../docs/plans/plan-scripts.md), tests S1 and S2.

### Paragraph Direction and Justification method only in Middle East editions

Other editions have no Paragraph Direction or Justification method (kashida) in their UI, though the attributes are there (`ICompositionStyle::GetParagraphDirection`, `IJustificationStyle::GetJustificationMethod`). PTS's Direction modifier sets a paragraph's direction, and the Kashida modifier turns kashida on, in any edition. InDesign's own direction attribute stays left to right, so its arrow keys and the Paragraph panel's alignment icons don't follow.

### The World-Ready Composer's wax

- Runs in visual order, left to right, all `kWaxTextRunBoss`, each one level and style. A right-to-left run's glyphs are left to right too, its mapping reversed: its first character maps to its last glyph.
- **`IWaxGlyphsME::AddGlyphMEData(num, xOffsets, yOffsets, width, lineGlyphOffset, lineTextOffset)`**: the third array is each glyph's **left offset**, not its width, as the parameter name says; 0 in the World-Ready Composer's runs. Passing widths moved every glyph by its own width.
- Its **y offsets go down**, unlike HarfBuzz's: marks came out too high until negated.
- Marks are glyphs of no width with their offsets in `IWaxGlyphsME`; `IWaxGlyphs`' own x offsets stay 0.
- A trailing space or a story's end is a run of its own, last, **inside** the tile. PTS's once sat just past the tile's right edge, and clicking at a one-line right-to-left story's right edge then crashed InDesign (a null pointer in its Text plug-in, handling the click).

### Line offsets and a run's text origin

- With a run's ME line offsets set (not -1), InDesign maps its characters to glyphs through the line's log (`IWaxLineSubLog`) and ignores `AddMappingRange`. A line without a log then maps character n to glyph n.
- A run's `TextOrigin` is the line's start plus the characters of the runs before it in the collection, unless the line has a log: then it is the run's line text offset. So without a log, runs must go in text order; with one they can go left to right, as the World-Ready Composer's do.

### The cursor goes by the line's log, which a plug-in can't make

- InDesign puts the cursor in a line, and selects and moves by arrow keys in it, through the line's log, a `TEInputOutputMapping`: each character's glyph, which way it reads, and where in its glyph it starts (an inner of 100: at the glyph's right edge, for right to left). A run's own `GetLocationOf` ignores it and goes left to right, even in the World-Ready Composer's runs.
- The World-Ready Composer's log is HarfBuzz's (type 0), made inside WRServices from structures a plug-in has no way to make. Other lines have an empty default (type 2) that holds nothing. With no log, InDesign takes a right-to-left line as left to right: put at its right edge, the cursor is at the line's end, and Backspace deletes the letter at its left.
- `IWaxLineSubLog::SetLogType(1)` gives a line a **substitution log** (WRServices' `SubstitutionLog`, Lipika's, from before HarfBuzz), which a plug-in can fill through `TEInputOutputMapping`'s `Resize`, `GetSubs`, `ResizeClusters`, `Clusters` and counts. Its record format is documented in the SDK, `sdk/external/WRServices/Public/Includes/SubstitutionLog.h`: Multiple `81nn [index]`, ligature `80nn [indexes] 80nn`, Delete `82nn [index]`, Swap `8300 [start] [end]`, Move `8400 [src] [dst] [src+count]` (dst counted after the moved glyphs are taken out). Swapping a range makes its characters right to left. `PtsWaxLog.cpp` writes them; `tests/PtsWaxLogTest.cpp` checks them against WRServices' own `SubstitutionLog`, linked from InDesign's Frameworks folder (call `InitWRMem` first, or it crashes).
- **But InDesign reads a substitution log's glyph indexes as if they were characters.** It finds the run holding "character" n and puts the cursor at that run's glyph n less the characters before it; an index that reaches the line's character count gives no position at all. That rule gave every cursor position logged. Marking the line as HarfBuzz's (`IWaxLine::SetHarfBuzzParagraphShapingEngine`) didn't change it. The log itself reads right offline, in its plain and client-encoding lookups alike, so the limit is in InDesign.
- **And the cursor before a line's first character is at the left edge of the line's first run**, whatever the log says: in every line logged.
- **PTS:** gives each character of a line with a log exactly one glyph, in order: its widest (or, for a ligature's other characters, an invisible one), its advance to the next character's start. A character's other glyphs (a dot drawn apart, marks, kashida tatweels, line-start text, a hyphen) follow all of them in the run, of no width, moved back to where they belong. Glyph indexes are then characters, as InDesign reads them. The runs go left to right, but turned to start with the one whose left edge is where the first character's cursor goes (in a right-to-left line, usually the trailing space or paragraph mark's), and the log follows that order. Then the cursor, clicking and Backspace go right (Nov 9, 2026). Flags, to compare: `PTS-no-wax-log` (no log), `PTS-wax-log-all-glyphs` (each character's glyphs together), `PTS-wax-log-unrotated` (from the leftmost run), `PTS-wax-log-text-order`, `PTS-wax-log-unmarked`.
- **Arrow keys still go by the text's order** outside the Middle East editions: Right goes to the next character, which in Arabic is at the left. InDesign turns them only for its own right-to-left paragraph direction. PTS would have to replace the arrow actions (`IActionFilter` on `kMoveToRightOneCharActionID` and its neighbours) and move by the log's visual order; not done.

## Panels and dialogs

### Composers in the menus only from model plug-ins

Declared a UI plug-in, PTS's composers worked but were missing from InDesign's composer menus. It's a model plug-in, InDesign and InCopy, not InDesign Server, as it links the UI framework.

### Panel widgets aren't laid out

A palette panel's widgets need frames of their own: with frames at 0 they lay on one another, and buttons of no size didn't show. Nor is a panel added to a dialog at runtime laid out (below).

### Paragraph Style Options never asks for plug-in panels

An `IDList` naming the dialog's boss, its service and `kTextPanelSelectableCreatorImpl` with `CREATE_TEXTPANEL_DATA` were all tried: the dialog never asks. So an idle task (`PtsStyleDialogWatcher`) looks at the frontmost dialog every 250 ms and adds PTS's panel with `AddDialogPanel`, every time, as the dialog loads its panels after it shows. The list down the dialog's side is a tree view (class 0x6ED) made as the dialog opens, so it is made again (`ITreeViewMgr::ChangeRoot`) once the panel is added. `ShowDialogPanel` does nothing to it.

### Don't delete the widget whose event is being handled

Deleting a panel row's widget while InDesign handled its click crashed InDesign, in its keyboard focus code. PTS made its rows once and showed or hid them, with a scroll bar of its own, which didn't show. The rows are now a tree view (`PtsRowsTree.cpp`), which makes and deletes a node's widget as it scrolls and as rows are added and removed; a row's control tells the tree view's observers of its click, and the panel changes the stack then, but shows the rows (`ITreeViewMgr::NodeAdded`, `BeforeNodeDeleted`, `NodeChanged`) from an idle task, once the click is handled (`PtsStackView::RefreshPending`). That alone still crashed (Nov 17, 2026): the × button kept the keyboard focus once its row's widget was deleted, and the next click on another control, a drop-down, crashed in `DVHostedWidgetView::KeyfocusChangeCallback`, telling the deleted button it lost the focus. So before the rows are shown, a row's control that has the focus gives it to the tree view (`IKeyFocusHandler::SetCurrentTargetEventHandler`). The params' controls are still made once and shown or hidden.

### A panel's controls outlive its observer

InDesign may delete a palette panel's observer and make a new one, on a new panel boss, whose panel already has the controls PTS made at runtime for the old one (logged Nov 3, 2026: "60 controls there before, 0 made"). PTS listed the controls to observe only as it made them, so the new observer observed none of them: the Add button, from the panel's resource and observed on its own, worked, and every row button, checkbox and param did nothing. When it happened depended on InDesign, not on PTS's code, so it came and went between builds and was first blamed on a Modifiers Folder button. PTS now lists the controls every time it attaches, making only those not there (`PtsStackView::MakeRowsAndParams`), and logs each attach.

## Plug-in life

- **Quitting:** objects InDesign gave (drawing styles, fonts) mustn't be released after InDesign's own are gone. Released by PTS's script host as it was destroyed at quit, they crashed InDesign.
- **Release builds:** the release build of InDesign loads only release builds of plug-ins, and ignores `PlugInConfig.txt`.
