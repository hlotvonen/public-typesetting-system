//========================================================================================
//
//  A range of a paragraph's text as items, the glyphs it is set with.
//
//========================================================================================

#ifndef __PtsText_h__
#define __PtsText_h__

#include <functional>
#include <memory>
#include <vector>

#include "UIDRef.h"

#include "PtsParagraphSettings.h"
#include "PtsShaper.h"

class PtsFastLines;

class IComposeScanner;
class IDrawingStyle;
class IFontInstance;
class IPairKernDict;

/** A run of text in one drawing style, with the font instance its items are
	measured with and its line height metrics. Holds a reference to both. A
	modifier may have resized it (styleRuns): it is then measured and drawn
	at that size, and has that leading.
*/
class PtsRun
{
public:
	/**	Constructor.
		@param drawingStyle IN an AddRef'd drawing style; the run takes over the reference.
		@param restyled IN if not null, the size and leading a modifier gave it, in points.
	*/
	PtsRun(IDrawingStyle* drawingStyle, const PtsStyleRun* restyled = nullptr);

	/** Destructor. Releases the drawing style and font instance.
	*/
	~PtsRun();

	/** @return kTrue if the run has a font instance and font metrics.
	*/
	bool16 IsValid() const { return fFontInstance != nil; }

	IDrawingStyle* GetDrawingStyle() const { return fDrawingStyle; }
	IFontInstance* GetFontInstance() const { return fFontInstance; }

	PMReal GetPointSize() const { return fPointSize; }
	/** @return its size over its drawing style's: 1 unless a modifier resized it. */
	PMReal GetScale() const { return fScale; }
	/** Gives a HarfBuzz request the run's font: its file, PostScript name,
		variable axes and size (PtsShaper).
		@return kFalse if the font's file can't be found. */
	bool16 GetShapeFont(PtsShapeRequest& request) const;
	/** @return a glyph's advance at its size. */
	PMReal GetGlyphWidth(Text::GlyphID glyph) const;
	/** Gives the left and right of a glyph's ink at its size, from its
		origin, as GetGlyphWidth measures.
		@return kFalse if it has none. */
	bool16 GetGlyphInk(Text::GlyphID glyph, double& left, double& right) const;
	PMReal GetLeading() const { return fLeading; }
	PMReal GetAscent() const { return fAscent; }
	PMReal GetCapHeight() const { return fCapHeight; }
	PMReal GetXHeight() const { return fXHeight; }

	Text::GlyphID GetSpaceGlyph() const { return fSpaceGlyph; }
	PMReal GetSpaceWidth() const { return fSpaceWidth; }
	/** kTrue if its text is No Break (ICompositionStyle::GetNoBreak). */
	bool16 GetNoBreak() const { return fNoBreak; }

private:
	PtsRun(const PtsRun&);
	PtsRun& operator=(const PtsRun&);

	IDrawingStyle* fDrawingStyle;
	IFontInstance* fFontInstance;
	PMReal fPointSize;
	PMReal fScale;
	PMReal fLeading;
	PMReal fAscent;
	PMReal fCapHeight;
	PMReal fXHeight;
	Text::GlyphID fSpaceGlyph;
	PMReal fSpaceWidth;
	bool16 fNoBreak;
};

/** A glyph HarfBuzz shaped (PtsShaper): its advance and its offsets, y up. */
struct PtsGlyph
{
	Text::GlyphID glyph;
	PMReal advance;
	PMReal dx;
	PMReal dy;
};

/** A word whose best kashida point is inside a ligature a typed tatweel
	parts (Plex's fa-yeh), as it is set if a modifier breaks the ligature
	(PtsExpansion::unligate): engine.js's unligated. */
struct PtsUnligated
{
	/** How much wider it is so. */
	double width = 0.0;
	/** The word, by text index from the paragraph's start. */
	int start = 0;
	int end = 0;
	/** Its glyphs so, left to right, at the run's size, each cluster a text
		index from the paragraph's start; the tatweel's place is after the
		first split of them, where the kashida goes. */
	std::vector<PtsShapedGlyph> glyphs;
	int split = 0;
};

/** One character of the text and the glyph it is set with: plan.md's Item.
	Every character has one, so a wax run has as many glyphs as characters.
	A ligature's glyph is on its first character, which has the ligature's
	width; the others are components, set as an invisible space of no width.
*/
struct PtsItem
{
	/** The character code. */
	uint32 character;
	/** The glyph it is set with. */
	Text::GlyphID glyph;
	/** Its advance, with kerning and tracking. */
	PMReal width;
	/** Index of its run in PtsText. */
	int32 run;
	/** kTrue if it is a ligature's character after the first. */
	bool16 component;
	/** The horizontal scale it is drawn at, glyph scaling's: 1 until a line is set. */
	PMReal scale = 1.0;
	/** For an anchored object's character (kTextChar_ObjectReplacementCharacter):
		its kInlineBoss, drawn in a wax run of its own (kWaxILGRunBoss); its
		width is what the object takes on the line, and inlineHeight its height
		above the baseline. An inline graphic has both, an above line object
		only a height, a custom positioned one neither. Otherwise nil. */
	UIDRef inlineRef = UIDRef(nil, kInvalidUID);
	PMReal inlineHeight = 0.0;
	/** Its baseline shift, from a placeLine hook, in points, up positive: 0 until a line is set. */
	PMReal shift = 0.0;
	/** A letter of a joining script (Arabic): nothing goes between two (PtsSolverItem::joining). */
	bool16 joining = kFalse;
	/** A character of a script with a headline (Devanagari, Bengali, Gurmukhi):
		no letter spacing between two (PtsSolverItem::headline). */
	bool16 headline = kFalse;
	/** It starts a syllable the headline runs into from the one before it
		(ShapeWithHarfBuzz): a headline join goes before it (kHeadlineGap). */
	bool16 headlineJoin = kFalse;
	/** Its aki, if it's punctuation HarfBuzz shaped with some (PtsAkiOf). */
	PtsAki aki;
	/** If HarfBuzz shaped it, its cluster's glyphs, left to right: glyph is
		the first, width their advances'. A mark is a cluster of its own, with
		offsets; a letter may be more than one glyph. Empty otherwise. */
	std::vector<PtsGlyph> glyphs;
	/** A kashida may go before it: its word's best join a tatweel may go in
		(PtsSolverItem::kashida); and it's the word's other join, the one
		taken while a ligature its best join is inside is kept (kashidaFallback). */
	bool16 kashida = kFalse;
	bool16 kashidaFallback = kFalse;
	/** Before it, its word's best join, inside a ligature a typed tatweel
		parts: the word as it is set unligated. Null otherwise. */
	std::shared_ptr<const PtsUnligated> unligated;

	/** A tab's leader, once its line is set: each glyph and its x from the
		tab's start, at the run's size. Empty otherwise. */
	std::vector<std::pair<Text::GlyphID, double>> leader;

	/** For a footnote or endnote reference (kTextChar_FootnoteMarker,
		kTextChar_EndnoteMarker): its number's glyphs,
		as InDesign calculates it, and their advances; glyph is the first, width
		their sum. Drawn in a run of its own, all mapped to the character.
		Empty otherwise, or if there was no number. */
	std::vector<std::pair<Text::GlyphID, PMReal>> footnote;

	bool16 IsInline() const { return inlineRef.GetDataBase() != nil; }
	bool16 IsFootnote() const { return !footnote.empty(); }
};

/** A range of a paragraph's text as items, one per character, so item i is
	at text index GetStart() + i. Each run's glyphs are shaped with the
	OpenType ligatures and contextual alternates its text attributes turn on
	(IFontInstance::ApplyFeatures), kerned with its kerning method and tracked.
*/
class PtsText
{
public:
	PtsText() : fStart(0) {}

	/** Reads and shapes the text from start up to end.
		@param composeScanner IN the scanner to read with.
		@param services IN gives the kerning dictionaries.
		@param start IN text index of the first character.
		@param end IN text index after the last character to read.
		@param maxWidth IN stop once the items' natural width is past this and
			the white space after it is read; negative to read up to end.
		@param settings IN if not null, the paragraph's: its text is read at
			the sizes its modifiers gave it (PtsParagraphSettings::restyled).
		@return kFalse if a run could not be measured.
	*/
	bool16 Read(IComposeScanner* composeScanner, const PtsTextServices& services,
				TextIndex start, TextIndex end, PMReal maxWidth = -1.0, const PtsParagraphSettings* settings = nullptr);

	TextIndex GetStart() const { return fStart; }
	int32 Count() const { return static_cast<int32>(fItems.size()); }
	const PtsItem& GetItem(int32 i) const { return fItems[i]; }
	PtsItem& GetItem(int32 i) { return fItems[i]; }
	const PtsRun& GetRun(int32 i) const { return *fRuns[i]; }
	/** kTrue if item i is No Break text: as the paragraph's modifiers left
		it (PtsParagraphSettings::noBreak), or the text's own. */
	bool16 IsNoBreak(int32 i) const;

private:
	PtsText(const PtsText&);
	PtsText& operator=(const PtsText&);

	/** Shapes the items from first, the run's: in a paragraph with
		right-to-left text, each part of it in a script other than Latin with
		HarfBuzz (ShapeWithHarfBuzz), the rest as Shape does.
	*/
	void ShapeRun(IComposeScanner* composeScanner, const PtsTextServices& services, int32 first);

	/** Shapes the items from first to end, which are in one run: ligatures
		and contextual alternates, kerning and tracking.
	*/
	void Shape(IComposeScanner* composeScanner, const PtsTextServices& services,
			   int32 first, int32 end);

	/** Shapes the items from first to end, in one run, script and level,
		with HarfBuzz, the paragraph's text around them as context.
		@return kFalse if HarfBuzz couldn't: they are then left to Shape.
	*/
	bool16 ShapeWithHarfBuzz(IComposeScanner* composeScanner, int32 first, int32 end, const std::string& script, bool rtl);
	/** Marks each item from first to end, shaped by HarfBuzz, that starts a
		syllable of Devanagari, Bengali or Gurmukhi the headline runs into from
		the one before: the syllable's last glyph with a width has the headline
		at its right edge, the item's first at its left, by the font's outlines
		(PtsFontHeadline). Not after ध, open on the left. engine.js's
		headlineJoins. */
	void MarkHeadlineJoins(int32 first, int32 end);

	/** Kerns the last glyph before first with the first glyph from it, when
		they are in different runs that may kern with each other.
	*/
	void KernAcrossRuns(const PtsTextServices& services, IComposeScanner* composeScanner, int32 first);

	/** Each whole word's kashida (PtsItem::kashida, unligated), from the
		paragraph's words' joins (PtsParagraphSettings::kashidaWords): its
		first join a tatweel may go in, which HarfBuzz-shaped text tells by
		shaping the word with one (PtsShapeWithTatweel), other text by its
		ligatures. engine.js's kashidaItems.
	*/
	void MarkKashidas();

	/** A part of the items shaped with HarfBuzz, and how. */
	struct Shaped
	{
		int32 first;
		int32 end;
		PtsShapeRequest request;
	};

	TextIndex fStart;
	/** The paragraph's settings, if Read was given them. */
	const PtsParagraphSettings* fSettings = nullptr;
	std::vector<PtsItem> fItems;
	std::vector<std::unique_ptr<PtsRun>> fRuns;
	std::vector<Shaped> fShaped;
};

/** @return kTrue if the line may break after this character, when the next
	one isn't another such character: a space, a flush space or a zero width
	space.
*/
bool16 PtsIsBreakingSpace(uint32 character);

/** @return kTrue if the character ends a line: a paragraph return or a forced line break.
*/
bool16 PtsIsLineEnd(uint32 character);

/** @return kTrue if the character takes no part in fitting at the end of a
	line: a breaking space or a line end.
*/
bool16 PtsIsTrailingSpace(uint32 character);

/** Sets items from to end of the text as one line, in a tile width wide,
	with the paragraph's word spacing and modifiers. Line breaking and
	rebuilding both set lines with it, so a line is set the same both times.
	@param span IN the line's span, in the parcel's coordinates, as the wax
		line's tile has it: its x and its width. In a right-to-left paragraph
		(PtsTextStyle::rtl) it is mirrored about the parcel's middle
		(PtsParagraphSettings::MirrorAxis) before the hooks see it, and the
		solution is in those mirrored coordinates.
	@param isLastLine IN kTrue if the line ends the paragraph.
	@param at IN the line's index in the paragraph, and the line state the lines before it left.
	@param baseline IN its wax line's composition y, line.baseline for modifiers.
	@param leadGlyphs OUT if not null, the glyphs of a lead a modifier set
		(LineStart), which come first in the solution: their x are
		solution.xs[0] to [line.lead - 1], and item k's is then
		solution.xs[line.lead + k - from].
	@param fast IN if not null, the paragraph's tried lines from totals
		(PtsFastLinesOf): a line it can measure is, without being built,
		and has no items and no positions; others are built as usual.
	@return the line after its modifiers' glue, and its solution: item k's x,
		in the parcel's coordinates (mirrored, right to left), is solution.xs[k - from],
		or where it reads on the page if the solution is visual. With its break's
		penalty: after spaces, at a line end, at the paragraph's end, inside a
		word, or at a hyphen (PtsHyphenAt), whose glyph is then the line's
		last item, after item end - 1.
*/
PtsEvaluation PtsEvaluateTile(const PtsText& text, int32 from, int32 end, const PtsSpan& span,
							  bool16 isLastLine, const PtsParagraphSettings& settings, const PtsLineStart& at,
							  double baseline, std::vector<PtsLeadGlyph>* leadGlyphs = nullptr, PtsFastLines* fast = nullptr);

/** The paragraph composer's tried lines from totals (PtsFastLines) for the
	text's items, from its start, with the paragraph's modifiers.
	@return null if they need every tried line built (PtsFastLines::Applies). */
std::unique_ptr<PtsFastLines> PtsFastLinesOf(const PtsText& text, const PtsParagraphSettings& settings);

/** Whether a line whose last item is end - 1 ends at a hyphen: whether the
	paragraph may break there at one (PtsParagraphSettings::hyphens).
	@param glyph OUT if not null and it does, the hyphen's glyph and width,
		in the run of the line's last item.
*/
bool16 PtsHyphenAt(const PtsText& text, int32 end, const PtsParagraphSettings& settings, PtsLeadGlyph* glyph = nullptr);

/** Whether a line whose last item is end - 1 may end there, after a dash
	between two words: a hyphen, en or em dash with a letter or number on
	each side ("well-known", "precisely—having"), the next one not part of a
	ligature. engine.js's break candidates of kind "dash". The line takes no
	hyphen, and the break costs nothing of its own.
*/
bool16 PtsDashAt(const PtsText& text, int32 end);

/** Whether a line whose last item is end - 1 may end there, after a tab
	(UAX #14's class BA), the next item being neither a space nor another
	tab, which the line takes too. Its break kind is "tab". The tab ends the
	line, so it has no width (PtsSetTabs).
*/
bool16 PtsTabBreakAt(const PtsText& text, int32 end);

/** Whether a line whose last item is end - 1 may end there, between two
	words of a script written without spaces (PtsParagraphSettings::
	wordBreaks), the next item not part of a cluster. Its break kind is
	"char", as engine.js's; no hyphen, no cost of its own.
*/
bool16 PtsWordBreakAt(const PtsText& text, int32 end, const PtsParagraphSettings& settings);

/** Whether a line may not end with item end - 1: it and item end are both
	No Break text (InDesign's attribute, or a modifier's), and it isn't a
	line end. A break
	inside a word as a last resort still may. engine.js's noBreakBetween.
*/
bool16 PtsNoBreakAt(const PtsText& text, int32 end);

/** The line start after a line set as evaluation, from the one before:
	the next line's index, line state, hyphenated lines in a row, and the
	Indent to Here it starts at, the line's own last one's or the one
	before's (PtsIndentAfter). */
PtsLineStart PtsNextLineStart(const PtsModifierStack& stack, const PtsEvaluation& evaluation, const PtsLineStart& at,
							  bool16 hyphen);

/** @return the text index of the last Indent to Here from from to end; -1 if there is none. */
TextIndex PtsLastIndentToHere(IComposeScanner* composeScanner, TextIndex from, TextIndex end);

/** What a line's hooks are told, from the paragraph's settings and where
	the line starts: all but isLastLine. */
PtsLineContext PtsContextOf(const PtsParagraphSettings& settings, const PtsLineStart& at, const PtsSpan& span);

/** The span a line from item from goes in: a tile's, x to x + width, as the
	paragraph's modifiers narrow it (PtsLineSpan), seeing the text's items
	from there on. Composing alone calls it: the wax line keeps the span as
	its tile's x and width, which rebuilding reads. Physical, as the tile:
	in a right-to-left paragraph the hooks see it mirrored. */
PtsSpan PtsTileSpan(const PtsText& text, int32 from, const PMReal& x, const PMReal& width,
					const PtsParagraphSettings& settings, const PtsLineStart& at);

/** @return the span from x to x + width. */
PtsSpan PtsSpanOf(const PMReal& x, const PMReal& width);

/** Checks whether PTS can set a paragraph itself. If not, it goes to the
	Adobe Paragraph Composer, or to the Adobe World-Ready Paragraph Composer
	when worldReady says so.
	@param composeScanner IN the scanner to read with.
	@param start IN text index of the paragraph's start.
	@param end IN text index after the paragraph's end.
	@param isVertical IN kTrue for vertical text.
	@param worldReady OUT if not null, kTrue when the paragraph needs the
		World-Ready Composer: it has text in a script other than Latin,
		Hebrew and Arabic, or combining marks on Latin, or is right to left
		or Hebrew or Arabic with no HarfBuzz to shape it (PtsCanShape). Also
		kTrue when PTS can set it but it has Hebrew or Arabic or is right
		to left: the composer to fall back on, or to probe with.
	@return kTrue if PTS can set the paragraph: not if it is vertical, has
		bullets or numbering, or has a character PTS can't set.
*/
bool16 PtsCanCompose(IComposeScanner* composeScanner, TextIndex start, TextIndex end, bool16 isVertical,
					 bool16* worldReady = nullptr);

#endif // __PtsText_h__
// End, PtsText.h.
