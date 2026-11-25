//========================================================================================
//
//  Chooses where PTS's lines break and applies them as wax lines.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <vector>

// Interface includes:
#include "IComposeScanner.h"
#include "ICompositionStyle.h"
#include "IDrawingStyle.h"
#include "IGridRelatedStyle.h"
#include "ITextModel.h"
#include "ITextParcelList.h"
#include "IWaxIterator.h"
#include "IWaxLine.h"

// General includes:
#include "CreateObject.h"
#include "TextID.h"

// Project includes:
#include "PtsEngine.h"
#include "PtsFast.h"
#include "PtsLineBreaker.h"
#include "PtsLog.h"
#include "PtsParagraphSettings.h"
#include "PtsReplay.h"
#include "PtsText.h"
#include "PtsUnicode.h"

namespace
{
	/** Tries at asking for tiles before a line gives up, so a line that never
		fits can't keep the composer in a loop.
	*/
	const int32 kMaxAttempts = 100;

	/** How much more than the tiles' width a line's text is read: word spaces
		that shrink let a line hold more than its natural width.
	*/
	const PMReal kReadShrinkRoom(1.3);

	/** While ~/Library/Logs/PTS-test-overlap exists, a modifier's
		firstBaseline may move a paragraph's first line up onto rows already
		used, as run-in does onto the previous line's: two wax lines on one
		row, which breaks InDesign's cursor and clicking there (test T3).
		Without it, such a move is ignored.
	*/
	const char* kTestOverlapFlag = "PTS-test-overlap";

	/** While ~/Library/Logs/PTS-test-shared-row exists, the single-line
		composer's probe for a shared row: see ShareRow.
	*/
	const char* kTestSharedRowFlag = "PTS-test-shared-row";

	/** Space between a paragraph's end and the next one's start on a shared row. */
	const PMReal kSharedRowGap(12.0);

	/** Rows the paragraph composer asks for before it gives up, so a paragraph
		that never fits can't keep it asking.
	*/
	const int32 kMaxRows = 10000;

	/** The line height metrics of the runs on a line, each the maximum over
		the runs, indexed by Text::FirstLineOffsetMetric.
	*/
	class LineMetrics
	{
	public:
		LineMetrics()
		{
			for (int32 i = 0; i < Text::kFLOCount; i++)
			{
				fValues[i] = 0.0;
			}
		}

		void Include(const PtsRun& run)
		{
			this->Raise(Text::kFLOLeading, run.GetLeading());
			this->Raise(Text::kFLOAscent, run.GetAscent());
			this->Raise(Text::kFLOCapHeight, run.GetCapHeight());
			this->Raise(Text::kFLOxHeight, run.GetXHeight());
			this->Raise(Text::kFLOEmBoxHeight, run.GetPointSize());
			// Fixed height is the parcel's, not the text's. As in the SDK's
			// single-line composer, pass a non-zero value for it.
			this->Raise(Text::kFLOFixedHeight, run.GetAscent());
		}

		/** An anchored object on the line: its height above the baseline is
			the line's ascent, cap height and x height if it's taller, as the
			SDK's single-line composer has it. With auto leading it raises the
			leading to its height too, so it starts at the line above's
			baseline, with no space above it; with a fixed leading it doesn't,
			so it can reach into the line above, as in InDesign. */
		void IncludeInline(const PtsItem& item, const PtsRun& run)
		{
			const PMReal height = item.inlineHeight;
			this->Raise(Text::kFLOAscent, height);
			this->Raise(Text::kFLOCapHeight, height);
			this->Raise(Text::kFLOxHeight, height);
			this->Raise(Text::kFLOEmBoxHeight, height);
			this->Raise(Text::kFLOFixedHeight, height);
			IDrawingStyle* style = run.GetDrawingStyle();
			if (style != nil && style->UseAutoLeading())
			{
				this->Raise(Text::kFLOLeading, height);
			}
		}

		PMReal Get(Text::FirstLineOffsetMetric metric) const
		{
			if (metric < 0 || metric >= Text::kFLOCount)
			{
				return fValues[Text::kFLOLeading];
			}
			return fValues[metric];
		}

		/** @return the values, to tell metrics apart. */
		std::vector<double> Values() const
		{
			std::vector<double> values;
			for (int32 i = 0; i < Text::kFLOCount; i++)
			{
				values.push_back(::ToDouble(fValues[i]));
			}
			return values;
		}

	private:
		void Raise(Text::FirstLineOffsetMetric metric, const PMReal& value)
		{
			if (value > fValues[metric])
			{
				fValues[metric] = value;
			}
		}

		PMReal fValues[Text::kFLOCount];
	};

	/** A tile less the paragraph's indents, and the number of items set in it. */
	struct Tile
	{
		PMReal x;
		PMReal width;
		int32 span;
		/** The tile with no indents: the tiler's, within the parcel's margins. */
		PMReal x0;
		PMReal x1;
	};

	/** The tile for a line an Indent to Here on a line before starts
		(PtsLineStart::indent): from its x, in place of the paragraph's start
		indent, the left one, or the right in a right-to-left paragraph, as
		far as the tile goes. The tile as it is if none does. */
	Tile Indented(const Tile& tile, const PtsLineStart& at, const PtsParagraphSettings& settings)
	{
		if (!at.indented)
		{
			return tile;
		}
		Tile indented = tile;
		const PMReal end = tile.x + tile.width;
		if (settings.style.rtl)
		{
			// The indent is mirrored, as the line's positions are (PtsEvaluateTile).
			const PMReal x1 = std::max(std::min(tile.x1, PMReal(settings.MirrorAxis() - at.indent)), tile.x);
			indented.width = x1 - tile.x;
		}
		else
		{
			indented.x = std::min(std::max(tile.x0, PMReal(at.indent)), end);
			indented.width = end - indented.x;
		}
		return indented;
	}

	/** The grid alignment for the line, as the SDK's single-line composer works it out. */
	Text::GridAlignmentMetric GetGridAlignment(IDrawingStyle* drawingStyle, bool16 firstLine)
	{
		InterfacePtr<IGridRelatedStyle> gridRelatedStyle(drawingStyle, UseDefaultIID());
		if (gridRelatedStyle == nil)
		{
			return Text::kGANone;
		}
		if (gridRelatedStyle->GetAlignOnlyFirstLine() && !firstLine)
		{
			return Text::kGANone;
		}
		const Text::GridAlignmentMetric gridAlignment = gridRelatedStyle->GetGridAlignmentMetric();
		return gridAlignment <= Text::kGABaseline ? gridAlignment : Text::kGANone;
	}

	/** Takes the paragraph's indents off the tiles. A tile the indents cover is dropped.
		@param rects IN the tiles from the tiler.
		@param leftMargin IN the parcel's left margin, from the tiler.
		@param rightMargin IN the parcel's right margin, from the tiler.
	*/
	std::vector<Tile> MakeTiles(const PMRectCollection& rects, const PMReal& leftMargin, const PMReal& rightMargin,
								const PMReal& indentLeft, const PMReal& indentRight)
	{
		std::vector<Tile> tiles;
		const PMReal left = leftMargin + indentLeft;
		const PMReal right = rightMargin - indentRight;
		for (int32 i = 0; i < rects.size(); i++)
		{
			const PMReal x0 = rects[i].Left() > left ? rects[i].Left() : left;
			const PMReal x1 = rects[i].Right() < right ? rects[i].Right() : right;
			if (x1 > x0)
			{
				Tile tile = { x0, x1 - x0, 0, std::max(rects[i].Left(), leftMargin), std::min(rects[i].Right(), rightMargin) };
				tiles.push_back(tile);
			}
		}
		return tiles;
	}

	/** A row of tiles from the tiler, less the paragraph's indents, and where
		the tiler put it. */
	struct Row
	{
		std::vector<Tile> tiles;
		PMReal top;
		PMReal bottom;
		ParcelKey parcelKey;
		Text::FirstLineOffsetMetric topMetric;
		Text::GridAlignmentMetric gridAlignment;
		bool16 atTop;
		bool16 positionDependent;
	};

	/** Asks the tiler for a row for a line with these metrics, from yPosition
		in the parcel. At the top of a parcel the tiler may answer with the
		parcel's own first baseline metric: asks again with it.
		@param rightToLeft IN kTrue for a right-to-left paragraph, whose text
			fills the tiles from the right: row.tiles are then in that order.
		@return kFalse if the tiler gives no tiles.
	*/
	bool16 GetRow(IParagraphComposer::RecomposeHelper* helper, const LineMetrics& metrics,
				  const PMReal& indentLeft, const PMReal& indentRight, Text::GridAlignmentMetric gridAlignment,
				  TextIndex start, ParcelKey parcelKey, const PMReal& yPosition,
				  Text::FirstLineOffsetMetric topMetric, bool16 rightToLeft, Row& row)
	{
		const PMReal height = metrics.Get(Text::kFLOLeading);
		PMReal topHeight = metrics.Get(topMetric);
		PMRectCollection rects;
		PMReal yOffset = yPosition;
		PMReal leftMargin = 0.0;
		PMReal rightMargin = 0.0;
		bool16 found = kFalse;
		const PtsTimer timer(kPtsTimeTiles);
		for (int32 i = 0; i < 4 && !found; i++)
		{
			rects.clear();
			found = helper->GetTiles(height + indentLeft + indentRight,	// at least one glyph, as the SDK's composer asks
									 height,
									 topHeight,
									 gridAlignment,
									 0.0,
									 Text::kRomanLeadingModel,
									 metrics.Get(Text::kFLOLeading),
									 0.0,
									 metrics.Get(Text::kFLOLeading) - metrics.Get(Text::kFLOCapHeight),
									 start,
									 kTrue,
									 &parcelKey,
									 &yOffset,
									 &topMetric,
									 rects,
									 &row.atTop,
									 &row.positionDependent,
									 &leftMargin,
									 &rightMargin);
			topHeight = metrics.Get(topMetric);
		}
		if (!found || rects.size() == 0)
		{
			return kFalse;
		}
		row.tiles = MakeTiles(rects, leftMargin, rightMargin, indentLeft, indentRight);
		if (rightToLeft)
		{
			// Text fills a right-to-left paragraph's tiles from the right.
			std::reverse(row.tiles.begin(), row.tiles.end());
		}
		row.top = rects[0].Top();
		row.bottom = rects[0].Bottom();
		row.parcelKey = parcelKey;
		row.topMetric = topMetric;
		row.gridAlignment = gridAlignment;
		return kTrue;
	}

	/** Moves a break inside a word so it isn't inside a ligature: back to the
		ligature's start, or past its end if that would leave the line empty.
		@param from IN the line's first item.
		@param end IN the item the break is before.
		@return the item the break is before.
	*/
	int32 OutsideLigature(const PtsText& text, int32 from, int32 end)
	{
		int32 back = end;
		while (back > from && back < text.Count() && text.GetItem(back).component)
		{
			back--;
		}
		if (back > from)
		{
			return back;
		}
		while (end < text.Count() && text.GetItem(end).component)
		{
			end++;
		}
		return end;
	}

	/** An item's width at the desired word spacing, letter spacing and
		glyph scale, for a first guess at where a line ends, as engine.js's
		naturalWidths. */
	PMReal DesiredWidth(const PtsText& text, int32 k, const PtsParagraphSettings& settings)
	{
		const PtsItem& item = text.GetItem(k);
		if (PtsIsTrailingSpace(item.character))
		{
			return item.width * settings.wordSpacing.desired;
		}
		if (item.IsInline())
		{
			return item.width; // no glyph scaling or letter spacing
		}
		return item.width * settings.glyphScaling.desired + settings.letterSpacing.desired * text.GetRun(item.run).GetSpaceWidth();
	}

	/** Fits items into a tile at their natural widths, for a line the engine
		can't set (ChooseBreak): one that fits no tile, or overset text. The
		longest run of items that ends at a break and whose visible items fit
		its width. Trailing spaces and the line end go
		in with them, past the width if they must.
		@param text IN the items.
		@param from IN the first item to set.
		@param width IN the tile's width.
		@param anyBreak IN kTrue to break between any two items when no break fits.
		@param lineEnded OUT kTrue if the line ends in this tile: it holds a line
			end, or the text has no more items.
		@return the index after the last item set in the tile.
	*/
	int32 FitTile(const PtsText& text, int32 from, const PMReal& width, bool16 anyBreak, bool16* lineEnded)
	{
		*lineEnded = kFalse;
		PMReal setWidth = 0.0;		// up to the last visible item
		PMReal spaceWidth = 0.0;	// the breaking spaces after it
		int32 breakEnd = -1;		// after the last break that fits
		int32 i = from;
		for (; i < text.Count(); i++)
		{
			const PtsItem& item = text.GetItem(i);
			if (PtsIsLineEnd(item.character))
			{
				*lineEnded = kTrue;
				return i + 1;
			}
			if (PtsIsBreakingSpace(item.character))
			{
				spaceWidth += item.width;
				continue;
			}
			if (i > from && PtsIsBreakingSpace(text.GetItem(i - 1).character) && !PtsNoBreakAt(text, i))
			{
				breakEnd = i;
			}
			if (setWidth + spaceWidth + item.width > width)
			{
				break;
			}
			setWidth += spaceWidth + item.width;
			spaceWidth = 0.0;
		}
		if (i >= text.Count())
		{
			// Everything left fits.
			*lineEnded = kTrue;
			return i;
		}
		if (breakEnd > from)
		{
			return breakEnd;
		}
		if (anyBreak)
		{
			// No break fits: break inside the word, after at least one item.
			return OutsideLigature(text, from, i > from ? i : from + 1);
		}
		return from;
	}

	/** Where the text's items may end a line inside a word, after from and
		before to: between two Hangul syllables, which Korean allows, a
		syllable and an ideograph (Hanja), and in Korean two ideographs
		(PtsInsideBreakAt), as engine.js's inside breaks; not inside a
		ligature. The composers take them only when a word doesn't fit or
		every line without them stretches past the tolerance (PtsParagraph::isInside).
		@return item indices, in order. */
	std::vector<int32> InsideEnds(const PtsText& text, int32 from, int32 to, const PtsParagraphSettings& settings)
	{
		const std::string& language = settings.language;
		const bool korean = language.compare(0, 2, "ko") == 0 && (language.size() == 2 || language[2] == '_' || language[2] == '-');
		std::vector<int32> ends;
		for (int32 k = from + 1; k < to; k++)
		{
			if (!text.GetItem(k).component && PtsInsideBreakAt(text.GetItem(k - 1).character, text.GetItem(k).character, korean))
			{
				ends.push_back(k);
			}
		}
		return ends;
	}

	/** Where the text's items may end a line at a hyphen, after from and up
		to count: the paragraph's hyphenation points, but not inside a ligature.
		@return item indices, in order. */
	std::vector<int32> HyphenEnds(const PtsText& text, int32 from, int32 count, const PtsParagraphSettings& settings)
	{
		std::vector<int32> ends;
		for (int k : settings.hyphens)
		{
			const int32 end = static_cast<int32>(settings.paragraphStart + k - text.GetStart());
			if (end > from && end < count && !text.GetItem(end).component && PtsHyphenAt(text, end, settings))
			{
				ends.push_back(end);
			}
		}
		return ends;
	}

	/** Chooses where a tile's line ends, as the engine's single-line composer
		does (PtsBestLine): it may end after a run of spaces, after a dash
		between two words (PtsDashAt) or a tab (PtsTabBreakAt), between two
		words of a script without spaces (PtsWordBreakAt), at a line
		end, at a hyphenation point, unless the lines before reach the
		hyphen limit, or at the paragraph's end, and the solver says whether
		it fits, with the paragraph's modifiers. In ragged text, a word isn't
		hyphenated if the line before it is short by less than the
		hyphenation zone (PtsInHyphenationZone).
		@param text IN the items, read from the line's start.
		@param from IN the first item to set.
		@param tile IN-OUT the tile; narrowed to the line's span (PtsTileSpan), if it fits.
		@param paragraphEnd IN text index after the paragraph's end.
		@param settings IN the paragraph's word spacing and modifiers.
		@param at IN-OUT the line's index and line state; the next line's, if it fits.
		@param baseline IN the row's, the wax line's composition y.
		@param lineEnded OUT kTrue if the line ends in this tile: at a line end
			or the paragraph's end.
		@param endsParcel IN kTrue if the line is its parcel's last, the next
			going in another column or frame or overset, with Hyphenate Across
			Column off: it never ends at a hyphen (plan-parity.md 3.7, probe H1).
		@return the index after the last item set in the tile; from if nothing fits.
	*/
	int32 ChooseBreak(const PtsText& text, int32 from, Tile& tile, TextIndex paragraphEnd,
					  const PtsParagraphSettings& settings, PtsLineStart& at, double baseline, bool16* lineEnded,
					  bool16 endsParcel = kFalse)
	{
		const PtsSpan span = PtsTileSpan(text, from, tile.x, tile.width, settings, at);
		const PMReal width = span.x1 - span.x0;
		*lineEnded = kFalse;
		const int32 count = text.Count();
		std::vector<int32> ends;
		bool16 endsLine = kFalse;
		for (int32 k = from; k < count; k++)
		{
			const uint32 character = text.GetItem(k).character;
			if (PtsIsLineEnd(character))
			{
				ends.push_back(k + 1);
				endsLine = kTrue;
				break;
			}
			if ((PtsIsBreakingSpace(character) && (k + 1 == count || !PtsIsBreakingSpace(text.GetItem(k + 1).character))) ||
				PtsDashAt(text, k + 1) || PtsTabBreakAt(text, k + 1) || PtsWordBreakAt(text, k + 1, settings))
			{
				ends.push_back(k + 1);
			}
		}
		const bool16 readToEnd = text.GetStart() + count >= paragraphEnd;
		if (!endsLine && readToEnd && count > from && (ends.empty() || ends.back() != count))
		{
			ends.push_back(count);
		}
		const int limit = settings.hyphenation.limit;
		if ((limit <= 0 || at.hyphens < limit) && !endsParcel)
		{
			// Up to a line end, if the line has one; in the last word read too.
			const int32 before = endsLine ? ends.back() : count;
			for (int32 end : HyphenEnds(text, from, before, settings))
			{
				ends.push_back(end);
			}
		}
		// Between Hangul syllables, and beside Hanja, up to a line end too.
		const std::vector<int32> inside = InsideEnds(text, from, endsLine ? ends.back() : count, settings);
		ends.insert(ends.end(), inside.begin(), inside.end());
		std::sort(ends.begin(), ends.end());
		ends.erase(std::unique(ends.begin(), ends.end()), ends.end());
		// None between two characters of No Break text.
		ends.erase(std::remove_if(ends.begin(), ends.end(), [&text](int32 end) { return PtsNoBreakAt(text, end); }), ends.end());
		if (ends.empty())
		{
			return from;
		}
		// Those that are only inside ones.
		std::vector<bool> isInside(ends.size(), false);
		for (size_t n = 0; n < ends.size(); n++)
		{
			const int32 end = ends[n];
			isInside[n] = std::binary_search(inside.begin(), inside.end(), end) && !PtsHyphenAt(text, end, settings) &&
						  !PtsDashAt(text, end) && !PtsTabBreakAt(text, end);
		}

		// Natural widths up to each end, trailing spaces left out, for a first guess.
		std::vector<PMReal> visibleWidth(ends.size(), 0.0);
		{
			PMReal width = 0.0;
			PMReal visible = 0.0;
			size_t n = 0;
			for (int32 k = from; k < count && n < ends.size(); k++)
			{
				width += DesiredWidth(text, k, settings);
				if (!PtsIsTrailingSpace(text.GetItem(k).character))
				{
					visible = width;
				}
				while (n < ends.size() && ends[n] == k + 1)
				{
					PtsLeadGlyph hyphen;
					visibleWidth[n++] = visible + (PtsHyphenAt(text, k + 1, settings, &hyphen) ? PMReal(hyphen.width) : PMReal(0.0));
				}
			}
		}
		const auto isLastLine = [&text, &ends, paragraphEnd](int n)
		{
			return text.GetStart() + ends[n] >= paragraphEnd;
		};
		// For each hyphen end, the end before it that isn't one: the line
		// not hyphenating the word, which the hyphenation zone looks at.
		std::vector<int> unhyphenated(ends.size(), -1);
		if (settings.hyphenation.zone > 0.0)
		{
			int last = -1;
			for (size_t n = 0; n < ends.size(); n++)
			{
				if (PtsHyphenAt(text, ends[n], settings))
				{
					unhyphenated[n] = last;
				}
				else if (!isInside[n])
				{
					last = static_cast<int>(n);
				}
			}
		}
		std::vector<std::unique_ptr<PtsEvaluation>> evaluations(ends.size());
		std::function<const PtsEvaluation&(int)> evaluate = [&](int n) -> const PtsEvaluation&
		{
			if (evaluations[n] == nullptr)
			{
				evaluations[n].reset(new PtsEvaluation(
					PtsEvaluateTile(text, from, ends[n], span, isLastLine(n), settings, at, baseline)));
				if (unhyphenated[n] >= 0 && PtsInHyphenationZone(evaluate(unhyphenated[n]), settings.hyphenation.zone))
				{
					evaluations[n]->allowed = false;
				}
			}
			return *evaluations[n];
		};
		const int best = PtsBestLine(static_cast<int>(ends.size()),
									 [&visibleWidth](int n) { return ::ToDouble(visibleWidth[n]); },
									 ::ToDouble(width), evaluate, [&isInside](int n) { return static_cast<bool>(isInside[n]); },
									 200, settings.pushIn);
		if (best < 0)
		{
			return from;
		}
		*lineEnded = isLastLine(best) || PtsIsLineEnd(text.GetItem(ends[best] - 1).character);
		at = PtsNextLineStart(settings.stack, evaluate(best), at, PtsHyphenAt(text, ends[best], settings));
		tile.x = span.x0;
		tile.width = width;
		return ends[best];
	}

	/** Moves on past a line FitTile set, from to end: the next line's index and line state. */
	void Advance(const PtsText& text, int32 from, int32 end, const Tile& tile, TextIndex paragraphEnd,
				 const PtsParagraphSettings& settings, PtsLineStart& at, double baseline)
	{
		const PtsEvaluation evaluation = PtsEvaluateTile(text, from, end, PtsSpanOf(tile.x, tile.width),
														 text.GetStart() + end >= paragraphEnd, settings, at, baseline);
		at = PtsNextLineStart(settings.stack, evaluation, at, PtsHyphenAt(text, end, settings));
	}

	/** Marks a wax line about to be applied at the helper's starting index,
		span characters long, as holding an owned item if a footnote or endnote
		reference is among them, as the Adobe Paragraph Composer's lines are
		(probe F1). */
	void MarkFootnotes(const IParagraphComposer::RecomposeHelper* helper, IWaxLine* waxLine, int32 span)
	{
		const TextIndex from = helper->GetStartingTextIndex();
		for (OwnedItemDataList::const_iterator item = helper->GetOwnedItemBeginIter(); item != helper->GetOwnedItemEndIter(); ++item)
		{
			if ((item->fClassID == kFootnoteReferenceBoss || item->fClassID == kEndnoteAnchorBoss) && from <= item->fAt &&
				item->fAt < from + span)
			{
				waxLine->SetHasOwnedItem(kTrue);
				return;
			}
		}
	}

	/** Creates a wax line with the row's tiles and their text spans, at the tiler's position. */
	IWaxLine* CreateWaxLine(const Row& row, const LineMetrics& metrics)
	{
		// As the SDK's single-line composer does. The RecomposeHelper owns the
		// wax line once it is applied.
		IWaxLine* waxLine = ::CreateObject2<IWaxLine>(kWaxLineBoss);
		if (waxLine == nil)
		{
			return nil;
		}
		const std::vector<Tile>& tiles = row.tiles;
		const int32 numberOfTiles = static_cast<int32>(tiles.size());
		waxLine->SetNumberOfTiles(numberOfTiles);
		for (int32 i = 0; i < numberOfTiles; i++)
		{
			waxLine->SetTextSpanInTile(tiles[i].span, i);
			waxLine->SetXPosition(tiles[i].x, i);
			waxLine->SetTargetWidth(tiles[i].width, i);
		}
		if (numberOfTiles > 1)
		{
			// The line has intrusions and should not be shuffled.
			waxLine->SetNoShuffle(kTrue);
		}
		waxLine->SetCompositionYPosition(row.bottom);
		waxLine->SetLineHeight(metrics.Get(Text::kFLOLeading));
		waxLine->SetTOFLineHeight(metrics.Get(row.topMetric), row.topMetric);
		waxLine->SetLeadingModel(Text::kRomanLeadingModel);
		waxLine->SetGridAlignment(row.gridAlignment, 0.0);
		waxLine->SetParcelKey(row.parcelKey);
		waxLine->SetAtTOF(row.atTop);
		waxLine->SetParcelPositionDependent(row.positionDependent);
		return waxLine;
	}

	/** What composing from the helper's starting index needs to know of the
		paragraph, and where the tiler starts. */
	struct Start
	{
		IComposeScanner* composeScanner;
		TextIndex start;
		TextIndex paragraphEnd;
		/** kTrue if start is the paragraph's start. */
		bool16 firstLine;
		/** The line at start: its indents and grid alignment. The first
			line's indent is on its start side: the right in a right-to-left
			paragraph. */
		PMReal indentLeft;
		PMReal indentRight;
		Text::GridAlignmentMetric gridAlignment;
		/** The paragraph's other lines. */
		PMReal indentLeftBody;
		PMReal indentRightBody;
		Text::GridAlignmentMetric gridAlignmentBody;
		PtsParagraphSettings settings;
		ParcelKey parcelKey;
		PMReal yPosition;
		Text::FirstLineOffsetMetric topMetric;
	};

	/** @return kFalse if there is nothing to compose at the helper's starting index. */
	bool16 GetStart(IParagraphComposer::RecomposeHelper* helper, Start& start)
	{
		start.composeScanner = helper->GetComposeScanner();
		start.start = helper->GetStartingTextIndex();
		start.paragraphEnd = helper->GetParagraphStart() + helper->GetParagraphSpan();
		if (start.composeScanner == nil || start.start >= start.paragraphEnd)
		{
			return kFalse;
		}

		// Paragraph settings, from the style at the line's start.
		IDrawingStyle* drawingStyle = start.composeScanner->GetCompleteStyleAt(start.start);
		if (drawingStyle == nil)
		{
			return kFalse;
		}
		InterfacePtr<ICompositionStyle> compositionStyle(drawingStyle, UseDefaultIID());
		if (compositionStyle == nil)
		{
			return kFalse;
		}
		start.firstLine = (start.start == helper->GetParagraphStart());
		start.indentLeftBody = compositionStyle->IndentLeftBody();
		start.indentRightBody = compositionStyle->IndentRightBody();
		start.indentLeft = start.indentLeftBody;
		start.indentRight = start.indentRightBody;
		const PMReal firstLineIndent = compositionStyle->IndentLeftFirst();
		start.gridAlignment = GetGridAlignment(drawingStyle, start.firstLine);
		start.gridAlignmentBody = GetGridAlignment(drawingStyle, kFalse);
		start.parcelKey = helper->GetStartingParcelKey();
		start.yPosition = helper->GetStartingYPosition();
		PtsTextServices services = PtsServicesOf(helper);
		// The page's side of the spine, of the parcel the paragraph starts
		// in: Towards and Away from Spine only move lines, which the line
		// fitter places by their own parcels' pages.
		const ParcelKey parcelKey = start.parcelKey;
		services.spineSide = [helper, parcelKey]()
		{
			return PtsSpineSideOf(helper->GetDataBase(), parcelKey.IsValid() ? helper->GetParcelFrameUID(parcelKey) : kInvalidUID);
		};
		const PtsFrame frame = start.parcelKey.IsValid() ? PtsFrameOf(helper->GetParcelContentBounds(start.parcelKey)) : PtsFrame();
		if (!PtsGetParagraphSettings(start.composeScanner, services, start.start, helper->GetParagraphStart(),
									 start.paragraphEnd, frame, start.settings))
		{
			return kFalse;
		}
		// The first line's indent is at the side the paragraph starts: its
		// direction, InDesign's or a Direction modifier's.
		if (start.firstLine)
		{
			(start.settings.style.rtl ? start.indentRight : start.indentLeft) += firstLineIndent;
		}

		start.topMetric = Text::kFLOLeading;
		if (start.parcelKey.IsValid() && helper->GetTextParcelList() != nil)
		{
			start.topMetric = helper->GetTextParcelList()->GetFirstLineOffsetMetric(start.parcelKey);
		}
		return kTrue;
	}

	/** Asks the modifiers' FirstBaseline where the paragraph's first line
		goes, and moves where its first row is asked for if they move it down.
		A move up, onto rows already used, would put two wax lines on a row,
		which InDesign's cursor and clicking can't take (test T3): it is
		ignored, unless PTS-test-overlap exists. A baseline is a wax line's
		composition y, the bottom of its row, so a row is asked for one line
		height above it. Onto the previous wax line's baseline means onto its
		row, in its parcel.
	*/
	void MoveFirstBaseline(IParagraphComposer::RecomposeHelper* helper, Start& start, const LineMetrics& metrics)
	{
		if (!start.firstLine || start.settings.stack.empty())
		{
			return;
		}
		const PMReal height = metrics.Get(Text::kFLOLeading);
		const double proposed = ::ToDouble(start.yPosition + height);
		const double moved = PtsFirstBaseline(start.settings.stack, proposed,
											  PtsContextOf(start.settings, PtsLineStart(), PtsSpan()));
		if (std::abs(moved - proposed) < 1e-3)
		{
			return;
		}
		if (moved < proposed && !PtsLogFlag(kTestOverlapFlag))
		{
			static bool logged = false;
			if (!logged)
			{
				logged = true;
				PtsLog("First baseline at %d: a modifier moves it up from %.2f to %.2f, onto rows already used, which "
					   "InDesign's cursor can't take (T3), so the paragraph starts on its own row (logged once)\n",
					   start.start, proposed, moved);
			}
			return;
		}
		const IWaxLine* previous = helper->GetPreviousWaxLine();
		const bool16 onPrevious = previous != nil && std::abs(::ToDouble(previous->GetCompositionYPosition()) - moved) < 1e-3;
		if (onPrevious)
		{
			start.parcelKey = previous->GetParcelKey();
			start.yPosition = previous->GetCompositionYPosition() - previous->GetLineHeight();
		}
		else
		{
			start.yPosition = PMReal(moved) - height;
		}
		if (PtsLogVerbose())
		{
			PtsLog("First baseline at %d moved from %.2f to %.2f%s\n", start.start, proposed, moved,
				   onPrevious ? ", onto the previous line's row" : "");
		}
	}

	/** Probe for a shared row (PTS-test-shared-row): a paragraph's last
		line takes the next paragraph's first words in a second tile on its
		row, so one wax line holds text from both paragraphs. Two wax lines on
		one row break InDesign's cursor (T3); this finds out whether one line
		across a paragraph's end works instead. The words go at their natural
		widths, with no modifiers, and only if the rest of the next paragraph
		is left for its own lines.
		@param text IN the line's text, from its start.
		@param row IN-OUT the line's row, of one tile; gets the second tile.
		@param span IN the line's text span, which must end the paragraph.
		@return the next paragraph's characters in the second tile, or 0.
	*/
	int32 ShareRow(const Start& start, const PtsTextServices& services, const PtsText& text, Row& row, int32 span)
	{
		if (!PtsLogFlag(kTestSharedRowFlag) || row.tiles.size() != 1 || start.start + span != start.paragraphEnd)
		{
			return 0;
		}
		InterfacePtr<ITextModel> textModel(start.composeScanner, UseDefaultIID());
		int32 length = 0;
		if (textModel == nil || start.paragraphEnd >= textModel->TotalLength() - 1 ||
			start.composeScanner->FindSurroundingParagraph(start.paragraphEnd, &length) != start.paragraphEnd || length <= 1)
		{
			return 0;
		}
		// Where the line's text ends, at natural widths.
		PMReal used = 0.0;
		PMReal visible = 0.0;
		for (int32 i = 0; i < span && i < text.Count(); i++)
		{
			used += text.GetItem(i).width;
			if (!PtsIsTrailingSpace(text.GetItem(i).character))
			{
				visible = used;
			}
		}
		Tile& first = row.tiles[0];
		const PMReal x = first.x + visible + kSharedRowGap;
		const PMReal room = first.x + first.width - x;
		if (room <= 0.0)
		{
			return 0;
		}
		PtsText next;
		if (!next.Read(start.composeScanner, services, start.paragraphEnd, start.paragraphEnd + length, room))
		{
			return 0;
		}
		bool16 ended = kFalse;
		const int32 count = FitTile(next, 0, room, kFalse, &ended);
		if (count <= 0 || ended)
		{
			return 0;
		}
		first.width = x - first.x;
		Tile second = {x, room, count, x, x + room};
		row.tiles.push_back(second);
		PtsLog("Shared row probe: the line at %d ends its paragraph and takes %d characters of the next, at x %.2f\n",
			   start.start, count, ::ToDouble(x));
		return count;
	}

	/** The metrics of the runs of items from to end. */
	LineMetrics MetricsOf(const PtsText& text, int32 from, int32 end)
	{
		LineMetrics metrics;
		for (int32 i = from; i < end; i++)
		{
			const PtsItem& item = text.GetItem(i);
			metrics.Include(text.GetRun(item.run));
			if (item.IsInline())
			{
				metrics.IncludeInline(item, text.GetRun(item.run));
			}
		}
		return metrics;
	}

	/** @return kTrue if a line with these metrics is taller than the row was asked for. */
	bool16 IsTaller(const LineMetrics& line, const LineMetrics& asked, const Row& row)
	{
		return line.Get(Text::kFLOLeading) > asked.Get(Text::kFLOLeading) ||
			   (row.atTop && line.Get(row.topMetric) > asked.Get(row.topMetric));
	}
}

/*
*/
bool16 PtsLineBreaker::Recompose(IParagraphComposer::RecomposeHelper* helper)
{
	bool16 applied = kFalse;
	do
	{
		Start start;
		if (!GetStart(helper, start))
		{
			break;
		}
		const PtsTextServices services = PtsServicesOf(helper);

		// The first tile's line index, line state and Indent to Here, from the lines before it.
		PtsLineStart first;
		if (!start.settings.stack.empty() || !start.settings.hyphens.empty() ||
			PtsLastIndentToHere(start.composeScanner, helper->GetParagraphStart(), start.start) >= 0)
		{
			std::unique_ptr<IWaxIterator> iterator(helper->NewWaxIterator());
			if (!PtsFindLineStart(iterator.get(), start.composeScanner, services, helper->GetParagraphStart(),
								  start.start, start.settings, first))
			{
				PtsLog("PtsLineBreaker: no lines before %d to start from\n", start.start);
			}
		}

		// The first item's metrics size the first request for tiles.
		PtsText text;
		if (!text.Read(start.composeScanner, services, start.start, start.paragraphEnd, 0.0, &start.settings) || text.Count() == 0)
		{
			break;
		}
		LineMetrics metrics = MetricsOf(text, 0, 1);
		MoveFirstBaseline(helper, start, metrics);

		ParcelKey parcelKey = start.parcelKey;
		PMReal yPosition = start.yPosition;
		Text::FirstLineOffsetMetric topMetric = start.topMetric;
		Row row;
		int32 span = 0;
		for (int32 attempt = 0; attempt < kMaxAttempts && span == 0; attempt++)
		{
			// Ask for tiles as tall as the line.
			if (!GetRow(helper, metrics, start.indentLeft, start.indentRight, start.gridAlignment,
						start.start, parcelKey, yPosition, topMetric, start.settings.style.rtl, row))
			{
				PtsLog("PtsLineBreaker: no tiles at %d\n", start.start);
				break;
			}
			parcelKey = row.parcelKey;
			topMetric = row.topMetric;
			yPosition = row.top;
			std::vector<Tile>& tiles = row.tiles;
			if (tiles.empty())
			{
				// The indents cover the row: try the next one.
				yPosition = row.bottom;
				continue;
			}

			// Read enough text to fill every tile, with room for word spaces
			// that shrink, then fill them in order.
			PMReal totalWidth = 0.0;
			for (size_t i = 0; i < tiles.size(); i++)
			{
				totalWidth += tiles[i].width;
			}
			if (!text.Read(start.composeScanner, services, start.start, start.paragraphEnd, totalWidth * kReadShrinkRoom, &start.settings) ||
				text.Count() == 0)
			{
				break;
			}
			const bool16 overset = !parcelKey.IsValid();
			// Hyphenate Across Column off: whether the row below, as tall as
			// this one, is in another parcel, or overset, or there is none,
			// which makes the row's last tile its parcel's last line
			// (plan-parity.md 3.7, probe H1).
			bool16 rowEndsParcel = kFalse;
			if (!overset && start.settings.hyphenation.enabled && start.settings.hyphenation.notAcrossParcels)
			{
				Row below;
				rowEndsParcel = !GetRow(helper, metrics, start.indentLeftBody, start.indentRightBody, start.gridAlignmentBody,
										start.start, parcelKey, row.bottom, topMetric, start.settings.style.rtl, below) ||
								below.parcelKey != parcelKey;
			}
			int32 next = 0;
			bool16 lineEnded = kFalse;
			PtsLineStart at = first;
			for (size_t i = 0; i < tiles.size(); i++)
			{
				int32 end = next;
				if (!lineEnded)
				{
					tiles[i] = Indented(tiles[i], at, start.settings);
					end = ChooseBreak(text, next, tiles[i], start.paragraphEnd, start.settings, at, ::ToDouble(row.bottom), &lineEnded,
									  rowEndsParcel && i + 1 == tiles.size());
					if (end == next && overset)
					{
						// Overset text goes anywhere: break wherever it must.
						end = FitTile(text, next, tiles[i].width, kTrue, &lineEnded);
						Advance(text, next, end, tiles[i], start.paragraphEnd, start.settings, at, ::ToDouble(row.bottom));
					}
				}
				tiles[i].span = end - next;
				next = end;
			}
			if (next == 0 && !overset && !helper->GetHasAnyIntrusionsAt(parcelKey))
			{
				// Not even one word fits the column: break inside it, rather
				// than going down row by row until the text is overset.
				next = FitTile(text, 0, tiles[0].width, kTrue, &lineEnded);
				tiles[0].span = next;
			}
			if (next == 0)
			{
				// Nothing fits beside the intrusions: try the next row.
				yPosition = row.bottom;
				continue;
			}

			// If the text on the line is taller than the tiles, ask again with its height.
			const LineMetrics lineMetrics = MetricsOf(text, 0, next);
			const bool16 taller = IsTaller(lineMetrics, metrics, row);
			metrics = lineMetrics;
			if (!taller)
			{
				span = next;
			}
		}
		if (span <= 0)
		{
			break;
		}
		const int32 shared = ShareRow(start, services, text, row, span);

		IWaxLine* waxLine = CreateWaxLine(row, metrics);
		if (waxLine == nil)
		{
			break;
		}
		// The helper moves on to the next paragraph with the paragraph's last line.
		const TextIndex paragraphStart = helper->GetParagraphStart();
		MarkFootnotes(helper, waxLine, span + shared);
		helper->ApplyComposedLine(waxLine, span + shared);
		applied = kTrue;
		if (start.start + span >= start.paragraphEnd)
		{
			PtsParagraphComposed(helper, services, paragraphStart, start.paragraphEnd, start.settings);
		}
	} while (false);
	return applied;
}

/*
*/
bool16 PtsLineBreaker::RecomposeParagraph(IParagraphComposer::RecomposeHelper* helper)
{
	// Lines are chosen for the whole paragraph at once, so compose from its
	// start, as the Adobe Paragraph Composer does. InDesign calls again from there.
	if (helper->GetStartingTextIndex() != helper->GetParagraphStart() && helper->BackupTowardsParagraphStart())
	{
		return kFalse;
	}

	Start start;
	if (!GetStart(helper, start))
	{
		return kFalse;
	}
	const TextIndex paragraphStart = helper->GetParagraphStart();
	const PtsTextServices services = PtsServicesOf(helper);
	PtsText text;
	if (!text.Read(start.composeScanner, services, start.start, start.paragraphEnd, -1.0, &start.settings) ||
		text.Count() == 0 || text.GetStart() + text.Count() < start.paragraphEnd)
	{
		return this->Recompose(helper);
	}
	const int32 count = text.Count();

	const LineMetrics metrics = MetricsOf(text, 0, 1);
	MoveFirstBaseline(helper, start, metrics);

	// Rows are asked for as the search reaches them, each below its parent,
	// the row before it, with the height of the first item of the line that
	// starts it. A line taller than its row was asked for is fitted again in a
	// row asked for with its own height, below the same parent (refit below),
	// so a paragraph's rows are a tree, of which the chosen lines take one
	// branch. Slots are the rows' tiles, a row's in a row.
	struct RowNode
	{
		Row row;
		int32 parent;
		LineMetrics asked;
		int firstSlot;
	};
	std::vector<RowNode> rows;
	std::vector<int32> rowOfSlot;
	std::map<std::pair<int32, std::vector<double>>, int32> rowsAsked; // by parent and metrics; -1 if the tiler gave none
	const auto rowBelow = [&](int32 parent, const LineMetrics& asked) -> int32
	{
		const std::pair<int32, std::vector<double>> key(parent, asked.Values());
		const std::map<std::pair<int32, std::vector<double>>, int32>::const_iterator found = rowsAsked.find(key);
		if (found != rowsAsked.end())
		{
			return found->second;
		}
		int32 index = -1;
		RowNode node;
		node.parent = parent;
		node.asked = asked;
		node.firstSlot = static_cast<int>(rowOfSlot.size());
		const bool16 first = parent < 0;
		if (static_cast<int32>(rows.size()) < kMaxRows &&
			GetRow(helper, asked, first ? start.indentLeft : start.indentLeftBody, first ? start.indentRight : start.indentRightBody,
				   first ? start.gridAlignment : start.gridAlignmentBody, start.start,
				   first ? start.parcelKey : rows[parent].row.parcelKey, first ? start.yPosition : rows[parent].row.bottom,
				   first ? start.topMetric : rows[parent].row.topMetric, start.settings.style.rtl, node.row))
		{
			index = static_cast<int32>(rows.size());
			rowOfSlot.insert(rowOfSlot.end(), node.row.tiles.size(), index);
			rows.push_back(node);
		}
		rowsAsked[key] = index;
		return index;
	};
	// The first slot below a row (-1 for the paragraph's first), past rows with no tiles; -1 if there is none.
	const auto firstSlotBelow = [&](int32 parent, const LineMetrics& asked) -> int
	{
		for (int32 r = rowBelow(parent, asked); r >= 0; r = rowBelow(r, asked))
		{
			if (!rows[r].row.tiles.empty())
			{
				return rows[r].firstSlot;
			}
		}
		return -1;
	};
	const auto hasSlot = [&](int slot) { return slot >= 0 && slot < static_cast<int>(rowOfSlot.size()); };
	const auto rowOf = [&](int slot) -> RowNode& { return rows[rowOfSlot[slot]]; };
	const auto tileOf = [&](int slot) -> Tile& { return rowOf(slot).row.tiles[slot - rowOf(slot).firstSlot]; };
	if (firstSlotBelow(-1, metrics) != 0)
	{
		PtsLog("PtsLineBreaker: no row for the paragraph at %d: single-line\n", start.start);
		return this->Recompose(helper);
	}

	// Where lines may end: after a run of spaces, after a dash between two
	// words or after a tab, between two words of Thai and the other scripts
	// without spaces, at a line end, at a hyphenation point and at the
	// paragraph's end. A line ends at the first line end after its start.
	std::vector<int> candidates;
	std::vector<bool> isLineEnd(count + 1, false);
	std::vector<PMReal> widthBefore(count + 1, 0.0);	// sum of item widths before k, at the desired settings
	std::vector<int32> visibleEnd(count + 1, 0);		// after the last item before k that isn't a trailing space
	for (int32 k = 0; k < count; k++)
	{
		const uint32 character = text.GetItem(k).character;
		widthBefore[k + 1] = widthBefore[k] + DesiredWidth(text, k, start.settings);
		visibleEnd[k + 1] = PtsIsTrailingSpace(character) ? visibleEnd[k] : k + 1;
		if (PtsIsLineEnd(character))
		{
			isLineEnd[k + 1] = true;
			candidates.push_back(k + 1);
		}
		else if ((PtsIsBreakingSpace(character) && (k + 1 == count || !PtsIsBreakingSpace(text.GetItem(k + 1).character))) ||
				 PtsDashAt(text, k + 1) || PtsTabBreakAt(text, k + 1) || PtsWordBreakAt(text, k + 1, start.settings))
		{
			candidates.push_back(k + 1);
		}
	}
	if (candidates.empty() || candidates.back() != count)
	{
		candidates.push_back(count);
	}
	const std::vector<int32> hyphenEnds = HyphenEnds(text, 0, count, start.settings);
	candidates.insert(candidates.end(), hyphenEnds.begin(), hyphenEnds.end());
	// Between Hangul syllables: inside ones (PtsParagraph::isInside), unless
	// also a hyphenation point.
	std::vector<bool> isInside(count + 1, false);
	for (int32 end : InsideEnds(text, 0, count, start.settings))
	{
		isInside[end] = !std::binary_search(hyphenEnds.begin(), hyphenEnds.end(), end);
		candidates.push_back(end);
	}
	std::sort(candidates.begin(), candidates.end());
	candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
	// None between two characters of No Break text.
	candidates.erase(std::remove_if(candidates.begin(), candidates.end(), [&text](int32 end) { return PtsNoBreakAt(text, end); }),
					 candidates.end());
	std::vector<PMReal> hyphenWidth(count + 1, 0.0);
	for (int32 end : hyphenEnds)
	{
		PtsLeadGlyph hyphen;
		PtsHyphenAt(text, end, start.settings, &hyphen);
		hyphenWidth[end] = hyphen.width;
	}

	const PtsParagraphSettings& settings = start.settings;
	PtsParagraph paragraph;
	paragraph.count = count;
	paragraph.ends = [&candidates, &isLineEnd](int from)
	{
		std::vector<int> ends;
		for (std::vector<int>::const_iterator end = std::upper_bound(candidates.begin(), candidates.end(), from);
			 end != candidates.end(); ++end)
		{
			ends.push_back(*end);
			if (isLineEnd[*end])
			{
				break;
			}
		}
		return ends;
	};
	paragraph.naturalWidth = [&widthBefore, &visibleEnd, &hyphenWidth](int from, int end)
	{
		return visibleEnd[end] > from ? ::ToDouble(widthBefore[visibleEnd[end]] - widthBefore[from] + hyphenWidth[end]) : 0.0;
	};
	paragraph.isHyphen = [&text, &settings](int end) { return PtsHyphenAt(text, end, settings) == kTrue; };
	paragraph.isInside = [&isInside](int end) { return static_cast<bool>(isInside[end]); };
	paragraph.hyphenLimit = settings.hyphenation.limit;
	paragraph.hyphenationZone = settings.hyphenation.zone;
	paragraph.pushIn = settings.pushIn;
	// Toward Fewer Hyphens, looser lines are tried, so one may stand in for a
	// hyphen (engine.js's hyphenFactor).
	if (settings.hyphenation.enabled)
	{
		paragraph.tolerance *= std::max(settings.hyphenation.factor, 1.0);
	}
	paragraph.sharesAcrossLines = PtsSharesAcrossLines(settings.stack);
	paragraph.span = [&](int from, int slot, const PtsLineStart& at)
	{
		if (!hasSlot(slot))
		{
			return PtsSpan();
		}
		const Tile tile = Indented(tileOf(slot), at, settings);
		return PtsTileSpan(text, from, tile.x, tile.width, settings, at);
	};
	// Tried lines measured from the paragraph's totals, without building
	// them, where the modifiers let them be (plan-performance.md 5.6).
	const std::unique_ptr<PtsFastLines> fast = PtsFastLinesOf(text, settings);
	paragraph.evaluate = [&](int from, int end, int slot, const PtsSpan& span, const PtsLineStart& at)
	{
		const double baseline = hasSlot(slot) ? ::ToDouble(rowOf(slot).row.bottom) : 0.0;
		return PtsEvaluateTile(text, from, end, span, text.GetStart() + end >= start.paragraphEnd, settings, at, baseline,
							   nullptr, fast.get());
	};
	paragraph.finish = [&settings](const PtsEvaluation& evaluation) { return PtsFinishLine(settings.stack, evaluation); };
	if (!settings.stack.empty() || PtsLastIndentToHere(start.composeScanner, paragraphStart, start.start) >= 0)
	{
		// Composing from the paragraph's start unless it couldn't back up that far.
		std::unique_ptr<IWaxIterator> iterator(helper->NewWaxIterator());
		if (!PtsFindLineStart(iterator.get(), start.composeScanner, services, helper->GetParagraphStart(),
							  start.start, settings, paragraph.start))
		{
			PtsLog("PtsLineBreaker: no lines before %d to start from\n", start.start);
		}
	}
	// The slot after a slot, for a line from a position: the row's next tile,
	// unless newRow, else the first of the row below, asked for with the
	// height of the line's first item.
	const auto after = [&](int slot, int from, bool newRow) -> int
	{
		if (!hasSlot(slot) || from >= count)
		{
			return -1;
		}
		const RowNode& row = rowOf(slot);
		if (!newRow && slot + 1 < row.firstSlot + static_cast<int>(row.row.tiles.size()))
		{
			return slot + 1;
		}
		return firstSlotBelow(rowOfSlot[slot], MetricsOf(text, from, from + 1));
	};
	// After a line end, the next line starts a row.
	paragraph.next = [&](int slot, int end) { return after(slot, end, isLineEnd[end]); };
	// Hyphenate Across Column off: a line whose next goes in another parcel
	// (a column or a frame), or is overset, or has no row, ends its parcel,
	// and never ends at a hyphen, as in Adobe's composers (plan-parity.md
	// 3.7, probe H1).
	if (settings.hyphenation.enabled && settings.hyphenation.notAcrossParcels)
	{
		paragraph.endsParcel = [&](int slot, int end)
		{
			if (!hasSlot(slot) || end >= count || !rowOf(slot).row.parcelKey.IsValid())
			{
				return false;
			}
			const int next = after(slot, end, isLineEnd[end]); // may ask for rows, so rowOf again after it
			return !hasSlot(next) || rowOf(next).row.parcelKey != rowOf(slot).row.parcelKey;
		};
	}
	paragraph.skip = [&](int slot, int from) { return after(slot, from, false); };
	paragraph.maySkip = [&](int slot)
	{
		// As the single-line composer does: only beside intrusions, and never overset.
		return hasSlot(slot) && rowOf(slot).row.parcelKey.IsValid() &&
			   helper->GetHasAnyIntrusionsAt(rowOf(slot).row.parcelKey);
	};
	// A line taller than its row was asked for goes in a row asked for with
	// its height instead, if it is the row's first line; in a later tile it
	// can't go, the row's height being its first line's.
	paragraph.refit = [&](int slot, int from, int end, int* to)
	{
		*to = slot;
		if (!hasSlot(slot) || end <= from)
		{
			return true;
		}
		const LineMetrics line = MetricsOf(text, from, end);
		const RowNode& row = rowOf(slot);
		if (!IsTaller(line, row.asked, row.row))
		{
			return true;
		}
		if (slot != row.firstSlot)
		{
			return false;
		}
		*to = firstSlotBelow(row.parent, line);
		return *to >= 0;
	};
	paragraph.overflow = [&](int from, const PtsSpan& span)
	{
		bool16 lineEnded = kFalse;
		return FitTile(text, from, span.x1 - span.x0, kTrue, &lineEnded);
	};

	std::vector<PtsBreak> breaks;
	{
		const PtsTimer timer(kPtsTimeBreak);
		breaks = PtsBreakParagraph(paragraph);
	}
	if (fast != nullptr && PtsLogVerbose())
	{
		PtsLog("PtsLineBreaker: %d tried lines measured from totals, %d built, at %d\n", fast->measured, fast->built,
			   static_cast<int32>(start.start));
	}
	if (breaks.empty() || !hasSlot(breaks.back().slot))
	{
		PtsLog("PtsLineBreaker: no paragraph breaks at %d: single-line\n", start.start);
		return this->Recompose(helper);
	}

	// The rows the lines went in, and those left empty between them: the
	// last line's row and its parents.
	std::vector<int32> chain;
	for (int32 r = rowOfSlot[breaks.back().slot]; r >= 0; r = rows[r].parent)
	{
		chain.push_back(r);
	}
	std::reverse(chain.begin(), chain.end());

	// Each line's text span goes in its tile, which takes the line's span;
	// tiles no line went in hold none.
	int32 from = 0;
	for (const PtsBreak& line : breaks)
	{
		if (!hasSlot(line.slot) || std::find(chain.begin(), chain.end(), rowOfSlot[line.slot]) == chain.end())
		{
			PtsLog("PtsLineBreaker: a line at %d isn't on the paragraph's rows: single-line\n", start.start + from);
			return this->Recompose(helper);
		}
		Tile& tile = tileOf(line.slot);
		tile.span = line.end - from;
		tile.x = line.span.x0;
		tile.width = line.span.x1 - line.span.x0;
		from = line.end;
	}
	std::vector<LineMetrics> rowMetrics;
	from = 0;
	for (int32 r : chain)
	{
		int32 span = 0;
		for (const Tile& tile : rows[r].row.tiles)
		{
			span += tile.span;
		}
		rowMetrics.push_back(MetricsOf(text, from, from + span));
		if (span > 0 && IsTaller(rowMetrics.back(), rows[r].asked, rows[r].row))
		{
			PtsLog("PtsLineBreaker: a line at %d is taller than its row: single-line\n", start.start + from);
			return this->Recompose(helper);
		}
		from += span;
	}

	bool16 applied = kFalse;
	for (size_t n = 0; n < chain.size(); n++)
	{
		const Row& row = rows[chain[n]].row;
		int32 span = 0;
		for (const Tile& tile : row.tiles)
		{
			span += tile.span;
		}
		if (span == 0)
		{
			continue; // nothing fit beside the intrusions; the next row is below it
		}
		IWaxLine* waxLine = CreateWaxLine(row, rowMetrics[n]);
		if (waxLine == nil)
		{
			break;
		}
		MarkFootnotes(helper, waxLine, span);
		helper->ApplyComposedLine(waxLine, span);
		applied = kTrue;
	}
	if (applied)
	{
		PtsParagraphComposed(helper, services, paragraphStart, start.paragraphEnd, settings);
	}
	return applied;
}

// End, PtsLineBreaker.cpp.
