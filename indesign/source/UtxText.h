//========================================================================================
//
//  A range of a paragraph's text as items, the glyphs it is set with.
//
//========================================================================================

#ifndef __UtxText_h__
#define __UtxText_h__

#include <functional>
#include <memory>
#include <vector>

#include "UtxParagraphSettings.h"

class IComposeScanner;
class IDrawingStyle;
class IFontInstance;
class IPairKernDict;

/** A run of text in one drawing style, with the font instance its items are
	measured with and its line height metrics. Holds a reference to both. A
	modifier may have resized it (styleRuns): it is then measured and drawn
	at that size, and has that leading.
*/
class UtxRun
{
public:
	/**	Constructor.
		@param drawingStyle IN an AddRef'd drawing style; the run takes over the reference.
		@param restyled IN if not null, the size and leading a modifier gave it, in points.
	*/
	UtxRun(IDrawingStyle* drawingStyle, const UtxStyleRun* restyled = nullptr);

	/** Destructor. Releases the drawing style and font instance.
	*/
	~UtxRun();

	/** @return kTrue if the run has a font instance and font metrics.
	*/
	bool16 IsValid() const { return fFontInstance != nil; }

	IDrawingStyle* GetDrawingStyle() const { return fDrawingStyle; }
	IFontInstance* GetFontInstance() const { return fFontInstance; }

	PMReal GetPointSize() const { return fPointSize; }
	/** @return its size over its drawing style's: 1 unless a modifier resized it. */
	PMReal GetScale() const { return fScale; }
	/** @return a glyph's advance at its size. */
	PMReal GetGlyphWidth(Text::GlyphID glyph) const;
	PMReal GetLeading() const { return fLeading; }
	PMReal GetAscent() const { return fAscent; }
	PMReal GetCapHeight() const { return fCapHeight; }
	PMReal GetXHeight() const { return fXHeight; }

	Text::GlyphID GetSpaceGlyph() const { return fSpaceGlyph; }
	PMReal GetSpaceWidth() const { return fSpaceWidth; }

private:
	UtxRun(const UtxRun&);
	UtxRun& operator=(const UtxRun&);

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
};

/** One character of the text and the glyph it is set with: plan.md's Item.
	Every character has one, so a wax run has as many glyphs as characters.
	A ligature's glyph is on its first character, which has the ligature's
	width; the others are components, set as an invisible space of no width.
*/
struct UtxItem
{
	/** The character code. */
	uint32 character;
	/** The glyph it is set with. */
	Text::GlyphID glyph;
	/** Its advance, with kerning and tracking. */
	PMReal width;
	/** Index of its run in UtxText. */
	int32 run;
	/** kTrue if it is a ligature's character after the first. */
	bool16 component;
};

/** A range of a paragraph's text as items, one per character, so item i is
	at text index GetStart() + i. Each run's glyphs are shaped with the
	OpenType ligatures and contextual alternates its text attributes turn on
	(IFontInstance::ApplyFeatures), kerned with its kerning method and tracked.
*/
class UtxText
{
public:
	UtxText() : fStart(0) {}

	/** Reads and shapes the text from start up to end.
		@param composeScanner IN the scanner to read with.
		@param kernDictionaries IN gives the kerning dictionaries.
		@param start IN text index of the first character.
		@param end IN text index after the last character to read.
		@param maxWidth IN stop once the items' natural width is past this and
			the white space after it is read; negative to read up to end.
		@param settings IN if not null, the paragraph's: its text is read at
			the sizes its modifiers gave it (UtxParagraphSettings::restyled).
		@return kFalse if a run could not be measured.
	*/
	bool16 Read(IComposeScanner* composeScanner, const UtxKernDictionaries& kernDictionaries,
				TextIndex start, TextIndex end, PMReal maxWidth = -1.0, const UtxParagraphSettings* settings = nullptr);

	TextIndex GetStart() const { return fStart; }
	int32 Count() const { return static_cast<int32>(fItems.size()); }
	const UtxItem& GetItem(int32 i) const { return fItems[i]; }
	UtxItem& GetItem(int32 i) { return fItems[i]; }
	const UtxRun& GetRun(int32 i) const { return *fRuns[i]; }

private:
	UtxText(const UtxText&);
	UtxText& operator=(const UtxText&);

	/** Shapes the items from first, the run's: ligatures and contextual
		alternates, kerning and tracking.
	*/
	void Shape(IComposeScanner* composeScanner, const UtxKernDictionaries& kernDictionaries,
			   int32 first, TextIndex runStart);

	/** Kerns the last glyph before first with the first glyph from it, when
		they are in different runs that may kern with each other.
	*/
	void KernAcrossRuns(const UtxKernDictionaries& kernDictionaries, IComposeScanner* composeScanner, int32 first);

	TextIndex fStart;
	std::vector<UtxItem> fItems;
	std::vector<std::unique_ptr<UtxRun>> fRuns;
};

/** @return kTrue if the line may break after this character, when the next
	one isn't another such character: a space or a zero width space.
*/
bool16 UtxIsBreakingSpace(uint32 character);

/** @return kTrue if the character ends a line: a paragraph return or a forced line break.
*/
bool16 UtxIsLineEnd(uint32 character);

/** @return kTrue if the character takes no part in fitting at the end of a
	line: a breaking space or a line end.
*/
bool16 UtxIsTrailingSpace(uint32 character);

/** Sets items from to end of the text as one line, in a tile width wide,
	with the paragraph's word spacing and modifiers. Line breaking and
	rebuilding both set lines with it, so a line is set the same both times.
	@param span IN the line's span, in the parcel's coordinates, as the wax
		line's tile has it: its x and its width.
	@param isLastLine IN kTrue if the line ends the paragraph.
	@param at IN the line's index in the paragraph, and the line state the lines before it left.
	@param baseline IN its wax line's composition y, line.baseline for modifiers.
	@param leadGlyphs OUT if not null, the glyphs of a lead a modifier set
		(LineStart), which come first in the solution: their x are
		solution.xs[0] to [line.lead - 1], and item k's is then
		solution.xs[line.lead + k - from].
	@return the line after its modifiers' glue, and its solution: item k's x,
		in the parcel's coordinates, is solution.xs[k - from]. With its break's
		penalty: after spaces, at a line end, at the paragraph's end, or
		inside a word.
*/
UtxEvaluation UtxEvaluateTile(const UtxText& text, int32 from, int32 end, const UtxSpan& span,
							  bool16 isLastLine, const UtxParagraphSettings& settings, const UtxLineStart& at,
							  double baseline, std::vector<UtxLeadGlyph>* leadGlyphs = nullptr);

/** What a line's hooks are told, from the paragraph's settings and where
	the line starts: all but isLastLine. */
UtxLineContext UtxContextOf(const UtxParagraphSettings& settings, const UtxLineStart& at, const UtxSpan& span);

/** The span a line from item from goes in: a tile's, x to x + width, as the
	paragraph's modifiers narrow it (UtxLineSpan), seeing the text's items
	from there on. Composing alone calls it: the wax line keeps the span as
	its tile's x and width, which rebuilding reads. */
UtxSpan UtxTileSpan(const UtxText& text, int32 from, const PMReal& x, const PMReal& width,
					const UtxParagraphSettings& settings, const UtxLineStart& at);

/** @return the span from x to x + width. */
UtxSpan UtxSpanOf(const PMReal& x, const PMReal& width);

/** Checks whether Untext can set a paragraph itself. If not, it goes to the
	Adobe Paragraph Composer.
	@param composeScanner IN the scanner to read with.
	@param start IN text index of the paragraph's start.
	@param end IN text index after the paragraph's end.
	@param isVertical IN kTrue for vertical text.
	@return kTrue if Untext can set the paragraph.
*/
bool16 UtxCanCompose(IComposeScanner* composeScanner, TextIndex start, TextIndex end, bool16 isVertical);

#endif // __UtxText_h__
// End, UtxText.h.
