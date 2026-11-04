//========================================================================================
//
//  A range of a paragraph's text as items, the glyphs it is set with.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <string>

// Interface includes:
#include "IAttrReport.h"
#include "IComposeScanner.h"
#include "IDrawingStyle.h"
#include "IFontInstance.h"
#include "IAnchoredObjectData.h"
#include "IGeometry.h"
#include "IHyphenationStyle.h"
#include "IItemStrand.h"
#include "ILanguage.h"
#include "IPairKernDict.h"
#include "IPMFont.h"
#include "ITextModel.h"
#include "ITextAttrBoolean.h"
#include "ITextAttrClassID.h"
#include "ITextAttrRealNumber.h"

// General includes:
#include "PMRealGlyphPoint.h"
#include "TextAttrID.h"
#include "TextID.h"
#include "textiterator.h"

// Project includes:
#include "UtxLog.h"
#include "UtxText.h"

namespace
{
	/** With a width limit, how far past it UtxText::Read reads before it
		stops at the next word: shaping only narrows text a little.
	*/
	const PMReal kReadMargin(1.25);
	const PMReal kReadExtra(72.0);

	/** A boolean text attribute at start.
		@return its value, or kFalse if the attribute can't be read.
	*/
	bool16 GetFlag(IComposeScanner* composeScanner, TextIndex start, TextIndex end, ClassID attribute)
	{
		InterfacePtr<const IAttrReport> attrReport(composeScanner->QueryAttributeAt(start, end, attribute));
		InterfacePtr<const ITextAttrBoolean> flag(attrReport, UseDefaultIID());
		return flag != nil && flag->GetFlag();
	}

	/** The kerning method at start, the class of its kerning dictionary.
		@return the class, or kInvalidClass if the attribute can't be read.
	*/
	ClassID GetKerningMethod(IComposeScanner* composeScanner, TextIndex start, TextIndex end)
	{
		InterfacePtr<const IAttrReport> attrReport(composeScanner->QueryAttributeAt(start, end, kTextAttrPairKernMethodBoss));
		InterfacePtr<const ITextAttrClassID> method(attrReport, UseDefaultIID());
		return method != nil ? method->GetClassData() : kInvalidClass;
	}

	/** The tracking at start, in ems; 0 if it can't be read. */
	PMReal GetTracking(IComposeScanner* composeScanner, TextIndex start, TextIndex end)
	{
		InterfacePtr<const IAttrReport> attrReport(composeScanner->QueryAttributeAt(start, end, kTextAttrTrackKernBoss));
		InterfacePtr<const ITextAttrRealNumber> tracking(attrReport, UseDefaultIID());
		return tracking != nil ? tracking->Get() : PMReal(0.0);
	}

	/** Reads an anchored object's character as an item: its kInlineBoss, and
		the width and height the object takes on the line, as the SDK's
		single-line composer's SLCInlineGraphicGlyphNode finds them, with
		IAnchoredObjectData::CalculateWaxLineImpact where the inline has it.
		@return kFalse if there is no object at index.
	*/
	bool16 ReadInline(IComposeScanner* composeScanner, TextIndex index, const UtxRun& run, UtxItem& item)
	{
		InterfacePtr<ITextModel> textModel(composeScanner, UseDefaultIID());
		InterfacePtr<IItemStrand> strand(textModel != nil ?
			static_cast<IItemStrand*>(textModel->QueryStrand(kOwnedItemStrandBoss, IItemStrand::kDefaultIID)) : nil);
		const UID uid = strand != nil ? strand->GetOwnedUID(index, kInlineBoss) : kInvalidUID;
		if (uid == kInvalidUID)
		{
			return kFalse;
		}
		IDataBase* database = ::GetDataBase(textModel);
		PMReal width = 0.0;
		PMReal height = 0.0;
		PMReal strokeOffset = 0.0;
		InterfacePtr<IAnchoredObjectData> anchored(database, uid, UseDefaultIID());
		if (anchored != nil)
		{
			anchored->CalculateWaxLineImpact(run.GetLeading(), width, height, strokeOffset);
		}
		else
		{
			InterfacePtr<IGeometry> geometry(database, uid, UseDefaultIID());
			if (geometry == nil)
			{
				return kFalse;
			}
			// Inline geometry is relative to the baseline of the text.
			const PMRect bounds = geometry->GetStrokeBoundingBox();
			width = bounds.Width();
			height = -bounds.Top();
		}
		item.inlineRef = UIDRef(database, uid);
		item.inlineHeight = height > 0.0 ? height : PMReal(0.0);
		item.glyph = kInvalidGlyphID;
		item.width = width > 0.0 ? width : PMReal(0.0);
		if (UtxLogVerbose())
		{
			UtxLog("Anchored object at %d: %s, width %.2f, height %.2f\n", index,
				   anchored == nil ? "no anchored data" : anchored->GetPosition() == IAnchoredObjectData::kStandardInline ? "inline" :
				   anchored->GetPosition() == IAnchoredObjectData::kAboveLine ? "above line" : "custom",
				   ::ToDouble(item.width), ::ToDouble(item.inlineHeight));
		}
		return kTrue;
	}

	/** Characters set as an invisible space of no width. */
	bool16 IsInvisible(uint32 character)
	{
		return character == kTextChar_DiscretionaryHyphen ||
			character == kTextChar_ZeroSpaceBreak ||
			character == kTextChar_ZeroSpaceNoBreak ||
			character == 0x200C ||		// zero width non-joiner
			character == 0x200D;		// zero width joiner
	}

	/** Characters Untext can set as one glyph each, without shaping. */
	bool16 IsSupportedCharacter(uint32 character)
	{
		if (character == kTextChar_Tab ||
			character == kTextChar_SoftCR ||
			character == kTextChar_CR ||
			character == kTextChar_ObjectReplacementCharacter ||	// an anchored object
			character == kTextChar_NonRomanSpecialGlyph ||
			character == kTextChar_SpecialGlyph ||
			IsInvisible(character))
		{
			return kTrue;
		}
		if (character < kTextChar_Space)
		{
			// Footnotes, tables, page numbers and other markers.
			return kFalse;
		}
		if (character == 0x200E || character == 0x200F ||	// directional marks
			(character >= 0x202A && character <= 0x202E) ||	// directional embeddings
			(character >= 0x2066 && character <= 0x2069))	// directional isolates
		{
			return kFalse;
		}
		return character < 0x0300 ||						// Latin, up to the combining marks
			(character >= 0x1E00 && character <= 0x1EFF) ||	// Latin Extended Additional
			(character >= 0x2000 && character <= 0x2BFF) ||	// punctuation and symbols
			(character >= 0xFB00 && character <= 0xFB06);	// Latin ligatures
	}
}

/* Constructor
*/
UtxRun::UtxRun(IDrawingStyle* drawingStyle, const UtxStyleRun* restyled)
: fDrawingStyle(drawingStyle),
  fFontInstance(nil),
  fPointSize(0.0),
  fScale(1.0),
  fLeading(0.0),
  fAscent(0.0),
  fCapHeight(0.0),
  fXHeight(0.0),
  fSpaceGlyph(kInvalidGlyphID),
  fSpaceWidth(0.0)
{
	do
	{
		if (fDrawingStyle == nil)
		{
			break;
		}
		InterfacePtr<IPMFont> font(fDrawingStyle->QueryFont());
		if (font == nil)
		{
			break;
		}
		fPointSize = fDrawingStyle->GetPointSize();
		fLeading = fDrawingStyle->GetLeading();
		if (restyled != nullptr && restyled->fontSize > 0.0 && fPointSize > 0.0)
		{
			fScale = restyled->fontSize / fPointSize;
			fPointSize = restyled->fontSize;
			fLeading = restyled->leading;
		}
		fAscent = font->GetAscent(fPointSize);
		fCapHeight = font->GetCapHeight(fPointSize);
		fXHeight = font->GetXHeight(fPointSize);

		fFontInstance = fDrawingStyle->QueryFontInstance(kFalse /*horizontal*/);
		if (fFontInstance == nil)
		{
			break;
		}
		fSpaceGlyph = fFontInstance->GetGlyphID(UTF32TextChar(kTextChar_Space));
		fSpaceWidth = this->GetGlyphWidth(fSpaceGlyph);
	} while (false);
}

/*
*/
PMReal UtxRun::GetGlyphWidth(Text::GlyphID glyph) const
{
	// Advances scale with the size, so a resized run is measured at its drawing style's.
	return fFontInstance->GetGlyphWidth(glyph) * fScale;
}

/* Destructor
*/
UtxRun::~UtxRun()
{
	if (fFontInstance != nil)
	{
		fFontInstance->Release();
	}
	if (fDrawingStyle != nil)
	{
		fDrawingStyle->Release();
	}
}

/*
*/
bool16 UtxText::Read(IComposeScanner* composeScanner, const UtxTextServices& services,
					 TextIndex start, TextIndex end, PMReal maxWidth, const UtxParagraphSettings* settings)
{
	const UtxTimer timer(kUtxTimeRead);
	const std::vector<UtxStyleRun> none;
	const std::vector<UtxStyleRun>& restyled = settings != nullptr ? settings->restyled : none;
	const TextIndex restyledBase = settings != nullptr ? settings->paragraphStart : 0;
	fStart = start;
	fItems.clear();
	fRuns.clear();

	// With a width limit, read past it by a margin and stop between words,
	// so whole words are shaped and kerned.
	const PMReal readLimit = maxWidth < 0.0 ? PMReal(-1.0) : maxWidth * kReadMargin + kReadExtra;
	PMReal unshapedWidth = 0.0;
	bool16 stopped = kFalse;
	TextIndex index = start;
	while (index < end && !stopped)
	{
		IDrawingStyle* drawingStyle = nil;
		int32 length = 0;
		TextIterator iter = composeScanner->QueryDataAt(index, &drawingStyle, &length);
		if (iter.IsNull() || drawingStyle == nil || length <= 0)
		{
			if (drawingStyle != nil)
			{
				drawingStyle->Release();
			}
			break;
		}

		// A run ends where a modifier's resizing starts or ends; the next is read from there.
		const UtxStyleRun* resized = nullptr;
		for (const UtxStyleRun& run : restyled)
		{
			const TextIndex runStart = restyledBase + run.start;
			const TextIndex runEnd = restyledBase + run.end;
			if (runStart <= index && index < runEnd)
			{
				resized = &run;
				length = std::min(length, static_cast<int32>(runEnd - index));
			}
			else if (index < runStart)
			{
				length = std::min(length, static_cast<int32>(runStart - index));
			}
		}

		// The run takes over the drawing style's reference.
		fRuns.push_back(std::unique_ptr<UtxRun>(new UtxRun(drawingStyle, resized)));
		const int32 runIndex = static_cast<int32>(fRuns.size()) - 1;
		const UtxRun& run = *fRuns[runIndex];
		if (!run.IsValid())
		{
			UtxLog("UtxText::Read: no font instance at %d\n", index);
			return kFalse;
		}

		int32 first = this->Count();
		length = std::min(length, static_cast<int32>(end - index));
		int32 i = 0;
		for (; i < length; i++)
		{
			const uint32 character = UTF32TextChar(iter[i]).GetValue();
			if (readLimit >= 0.0 && unshapedWidth > readLimit && !UtxIsBreakingSpace(character) &&
				!fItems.empty() && UtxIsBreakingSpace(fItems.back().character))
			{
				stopped = kTrue;
				break;
			}

			UtxItem item;
			item.character = character;
			item.run = runIndex;
			item.component = kFalse;
			if (character == kTextChar_ObjectReplacementCharacter)
			{
				// An anchored object. The text before it and after it are shaped
				// and kerned on their own, as the object isn't a glyph.
				if (this->Count() > first)
				{
					this->Shape(composeScanner, services, first, fStart + first);
					this->KernAcrossRuns(services, composeScanner, first);
				}
				if (!ReadInline(composeScanner, index + i, run, item))
				{
					item.glyph = run.GetSpaceGlyph(); // no object there: an invisible space
					item.width = 0.0;
				}
				fItems.push_back(item);
				unshapedWidth += item.width;
				first = this->Count();
				continue;
			}
			if (character == kTextChar_CR || character == kTextChar_SoftCR || character == kTextChar_Tab)
			{
				// Set line ends as spaces, as InDesign does; tabs too, for now.
				item.glyph = run.GetSpaceGlyph();
				item.width = run.GetSpaceWidth();
			}
			else if (IsInvisible(character))
			{
				item.glyph = run.GetSpaceGlyph();
				item.width = 0.0;
			}
			else if (character == kTextChar_SpecialGlyph || character == kTextChar_NonRomanSpecialGlyph)
			{
				// A glyph with no character code, set by a text attribute.
				item.glyph = run.GetDrawingStyle()->GetSpecialGlyph();
				item.width = run.GetGlyphWidth(item.glyph);
			}
			else
			{
				item.glyph = run.GetFontInstance()->GetGlyphID(UTF32TextChar(character));
				item.width = run.GetGlyphWidth(item.glyph);
			}
			fItems.push_back(item);
			unshapedWidth += item.width;
		}
		if (this->Count() > first)
		{
			this->Shape(composeScanner, services, first, fStart + first);
			this->KernAcrossRuns(services, composeScanner, first);
		}
		index += i;
	}

	if (maxWidth >= 0.0)
	{
		// Keep the items up to maxWidth and the white space after it, and
		// never cut a ligature.
		PMReal width = 0.0;
		bool16 passedMaxWidth = kFalse;
		for (int32 i = 0; i < this->Count(); i++)
		{
			if (passedMaxWidth && !UtxIsTrailingSpace(fItems[i].character) && !fItems[i].component)
			{
				fItems.resize(i);
				break;
			}
			width += fItems[i].width;
			if (width > maxWidth)
			{
				passedMaxWidth = kTrue;
			}
		}
	}
	return kTrue;
}

/*
*/
void UtxText::Shape(IComposeScanner* composeScanner, const UtxTextServices& services,
					int32 first, TextIndex runStart)
{
	const int32 count = this->Count() - first;
	const UtxRun& run = *fRuns[fItems[first].run];
	IFontInstance* fontInstance = run.GetFontInstance();
	const TextIndex runEnd = runStart + count;

	// Ligatures and contextual alternates: substitutions only. Positions come
	// from InDesign's kerning below.
	std::string features;
	if (GetFlag(composeScanner, runStart, runEnd, kTextAttrLigaturesBoss))
	{
		features += "ligaclig";
	}
	if (GetFlag(composeScanner, runStart, runEnd, kTextAttrOTFContextAltBoss))
	{
		features += "calt";
	}
	const int32 numFeatures = static_cast<int32>(features.size() / 4);
	if (numFeatures > 0)
	{
		// ApplyFeatures applies nothing without a script tag, though its
		// documentation says it then uses the font's writing script.
		InterfacePtr<IHyphenationStyle> hyphenationStyle(run.GetDrawingStyle(), UseDefaultIID());
		InterfacePtr<ILanguage> language(hyphenationStyle != nil ? hyphenationStyle->QueryLanguage() : nil);
		const char* scriptTag = language != nil ? language->GetOpenTypeScriptTag() : nil;
		const char* langTag = language != nil ? language->GetOpenTypeLanguageTag() : nil;
		if (scriptTag == nil || langTag == nil)
		{
			scriptTag = "latn";
			langTag = kDefaultLanguageTag;
		}

		std::vector<PMRealGlyphPoint> points(2 * count);
		for (int32 i = 0; i < count; i++)
		{
			points[i].Set(fItems[first + i].glyph);
		}
		size_t numPoints = count;
		size_t numPointsAvailable = points.size();
		std::vector<char> changes(count, IFontInstance::kNoChange);
		std::vector<int32> choices(numFeatures, -1);
		const bool16 applied = fontInstance->ApplyFeatures(&points[0], numPoints, numPointsAvailable,
														   numFeatures, features.c_str(), &choices[0], nil,
														   &changes[0], IFontInstance::kApplyGlyphSub,
														   nil, nil, scriptTag, langTag);
		int32 deleted = 0;
		for (int32 i = 0; i < count; i++)
		{
			if (changes[i] & IFontInstance::kGlyphDeleted)
			{
				deleted++;
			}
		}
		if (applied && static_cast<int32>(numPoints) == count - deleted)
		{
			// Each glyph left goes to the next character that wasn't deleted
			// into a ligature; the deleted ones become its components.
			int32 next = 0;
			for (int32 i = 0; i < count; i++)
			{
				UtxItem& item = fItems[first + i];
				if (changes[i] & IFontInstance::kGlyphDeleted)
				{
					item.glyph = run.GetSpaceGlyph();
					item.width = 0.0;
					item.component = kTrue;
					continue;
				}
				const Text::GlyphID glyph = points[next++].GetGlyphID();
				if (glyph != item.glyph)
				{
					item.glyph = glyph;
					item.width = run.GetGlyphWidth(glyph);
				}
			}
		}
		else if (applied)
		{
			// More glyphs than characters: the run can't be one glyph per
			// character, so it stays unshaped.
			UtxLog("UtxText::Shape: %d characters at %d gave %d glyphs, %d deleted: left unshaped\n",
				   count, runStart, static_cast<int32>(numPoints), deleted);
		}
	}

	// Kerning, between the visible glyphs, with the run's kerning method.
	const ClassID kerningMethod = GetKerningMethod(composeScanner, runStart, runEnd);
	if (kerningMethod != kInvalidClass && kerningMethod != kPairKerningOffBoss)
	{
		IPairKernDict* kernDictionary = services.kernDictionary(kerningMethod);
		// The visible glyphs at their positions without kerning, at the drawing
		// style's size. The kerning dictionary moves them; each pair's kern is
		// then how much nearer the next glyph came. The form that gives kerns
		// instead gives Metrics' summed along the run, not pair by pair, in
		// InDesign 21.6 (Optical's are pair by pair), so positions it is.
		std::vector<int32> visible;
		std::vector<PMRealGlyphPoint> points;
		PMReal x = 0.0;
		for (int32 i = first; i < this->Count(); i++)
		{
			if (!fItems[i].component)
			{
				visible.push_back(i);
				points.push_back(PMRealGlyphPoint(fItems[i].glyph, ::ToFloat(x)));
				x += fItems[i].width / run.GetScale();
			}
		}
		if (kernDictionary != nil && points.size() > 1)
		{
			std::vector<PMRealGlyphPoint> kerned = points;
			const bool16 done = kernDictionary->SingleStyleKerns(kFalse /*horizontal*/, run.GetDrawingStyle(), &kerned[0],
																 static_cast<int32>(kerned.size()));
			if (done)
			{
				for (size_t j = 0; j + 1 < kerned.size(); j++)
				{
					const float kern = (kerned[j + 1].GetXPosition() - kerned[j].GetXPosition()) -
									   (points[j + 1].GetXPosition() - points[j].GetXPosition());
					fItems[visible[j]].width += PMReal(kern) * run.GetScale();
				}
			}
		}
	}

	// Tracking, after every character but a line end. The attribute holds it in
	// ems: the UI's 100 (thousandths of an em) is 0.1.
	const PMReal tracking = GetTracking(composeScanner, runStart, runEnd);
	if (tracking != 0.0)
	{
		const PMReal amount = tracking * run.GetPointSize();
		for (int32 i = first; i < this->Count(); i++)
		{
			if (!fItems[i].component && !UtxIsLineEnd(fItems[i].character))
			{
				fItems[i].width += amount;
			}
		}
	}
}

/*
*/
void UtxText::KernAcrossRuns(const UtxTextServices& services, IComposeScanner* composeScanner, int32 first)
{
	int32 before = first - 1;
	while (before >= 0 && fItems[before].component)
	{
		before--;
	}
	if (before < 0 || first >= this->Count() || fItems[before].IsInline() || fItems[first].IsInline())
	{
		return;
	}
	const UtxRun& run1 = *fRuns[fItems[before].run];
	const UtxRun& run2 = *fRuns[fItems[first].run];
	if (!run1.GetDrawingStyle()->CanSimpleKernWith(run2.GetDrawingStyle(), kFalse /*horizontal*/))
	{
		return;
	}
	const ClassID kerningMethod = GetKerningMethod(composeScanner, fStart + before, fStart + before + 1);
	if (kerningMethod == kInvalidClass || kerningMethod == kPairKerningOffBoss)
	{
		return;
	}
	IPairKernDict* kernDictionary = services.kernDictionary(kerningMethod);
	PMReal xKern = 0.0;
	PMReal yKern = 0.0;
	if (kernDictionary != nil &&
		kernDictionary->MultiStyleKern(kFalse /*horizontal*/, run1.GetDrawingStyle(), fItems[before].glyph,
									   run2.GetDrawingStyle(), fItems[first].glyph, &xKern, &yKern))
	{
		fItems[before].width += xKern * run1.GetScale();
	}
}

/*
*/
bool16 UtxIsBreakingSpace(uint32 character)
{
	return character == kTextChar_Space || character == kTextChar_ZeroSpaceBreak;
}

/*
*/
bool16 UtxIsLineEnd(uint32 character)
{
	return character == kTextChar_CR || character == kTextChar_SoftCR;
}

/*
*/
bool16 UtxIsTrailingSpace(uint32 character)
{
	return UtxIsBreakingSpace(character) || UtxIsLineEnd(character);
}

/*
*/
namespace
{
	/** The items from to end as the solver sees them. */
	std::vector<UtxSolverItem> ItemsOf(const UtxText& text, int32 from, int32 end, const UtxParagraphSettings& settings)
	{
		std::vector<UtxSolverItem> items;
		for (int32 i = from; i < end; i++)
		{
			UtxSolverItem item;
			item.width = ::ToDouble(text.GetItem(i).width);
			item.isSpace = UtxIsTrailingSpace(text.GetItem(i).character);
			item.isBox = text.GetItem(i).IsInline();
			item.charIndex = static_cast<int>(text.GetStart() + i - settings.paragraphStart);
			item.unit = ::ToDouble(text.GetRun(text.GetItem(i).run).GetSpaceWidth());
			items.push_back(item);
		}
		return items;
	}
}

/*
*/
UtxSpan UtxSpanOf(const PMReal& x, const PMReal& width)
{
	UtxSpan span;
	span.x0 = ::ToDouble(x);
	span.x1 = ::ToDouble(x + width);
	return span;
}

/*
*/
bool16 UtxHyphenAt(const UtxText& text, int32 end, const UtxParagraphSettings& settings, UtxLeadGlyph* glyph)
{
	if (end <= 0 || end > text.Count() || settings.hyphens.empty())
	{
		return kFalse;
	}
	const int index = static_cast<int>(text.GetStart() + end - settings.paragraphStart);
	if (!std::binary_search(settings.hyphens.begin(), settings.hyphens.end(), index))
	{
		return kFalse;
	}
	if (glyph != nullptr)
	{
		const UtxRun& run = text.GetRun(text.GetItem(end - 1).run);
		glyph->glyph = run.GetFontInstance()->GetGlyphID(UTF32TextChar(kTextChar_HyphenMinus));
		glyph->width = ::ToDouble(run.GetGlyphWidth(glyph->glyph));
	}
	return kTrue;
}

/*
*/
UtxLineStart UtxNextLineStart(const UtxModifierStack& stack, const UtxEvaluation& evaluation, const UtxLineStart& at,
							  bool16 hyphen)
{
	UtxLineStart next;
	next.lineIndex = at.lineIndex + 1;
	next.lineState = UtxFinishLine(stack, evaluation);
	next.hyphens = hyphen ? at.hyphens + 1 : 0;
	return next;
}

/*
*/
UtxSpan UtxTileSpan(const UtxText& text, int32 from, const PMReal& x, const PMReal& width,
					const UtxParagraphSettings& settings, const UtxLineStart& at)
{
	const UtxSpan slot = UtxSpanOf(x, width);
	if (settings.stack.empty())
	{
		return slot;
	}
	UtxLineContext ctx = UtxContextOf(settings, at, slot);
	ctx.startChar = static_cast<int>(text.GetStart() + from - settings.paragraphStart);
	return UtxLineSpan(settings.stack, slot, ItemsOf(text, from, text.Count(), settings), ctx);
}

/*
*/
UtxLineContext UtxContextOf(const UtxParagraphSettings& settings, const UtxLineStart& at, const UtxSpan& span)
{
	UtxLineContext ctx;
	ctx.span = span;
	ctx.text = settings.text.empty() ? nullptr : &settings.text;
	ctx.nextText = settings.hasNextText ? &settings.nextText : nullptr;
	ctx.frame = settings.frame;
	ctx.measure = settings.measure;
	ctx.lineIndex = at.lineIndex;
	ctx.lineState = at.lineState;
	ctx.state = settings.state;
	ctx.style = settings.style;
	return ctx;
}

/*
*/
UtxEvaluation UtxEvaluateTile(const UtxText& text, int32 from, int32 end, const UtxSpan& span,
							  bool16 isLastLine, const UtxParagraphSettings& settings, const UtxLineStart& at,
							  double baseline, std::vector<UtxLeadGlyph>* leadGlyphs)
{
	const UtxTimer timer(kUtxTimeEvaluate);
	std::vector<UtxSolverItem> items = ItemsOf(text, from, end, settings);
	UtxLeadGlyph hyphen;
	const bool16 hyphenated = end > from && UtxHyphenAt(text, end, settings, &hyphen);
	if (hyphenated)
	{
		UtxSolverItem item;
		item.width = hyphen.width;
		item.unit = ::ToDouble(text.GetRun(text.GetItem(end - 1).run).GetSpaceWidth());
		items.push_back(item); // charIndex -1: no character, as engine.js's hyphen
	}
	UtxLineContext ctx = UtxContextOf(settings, at, span);
	ctx.startChar = static_cast<int>(text.GetStart() + from - settings.paragraphStart);
	ctx.isLastLine = isLastLine;

	// Text a modifier sets at the line's start, in the paragraph's first font.
	std::vector<UtxSolverItem> lead;
	UtxLead defined;
	if (settings.shape && UtxLeadOf(settings.stack, ctx, defined))
	{
		const std::vector<UtxLeadGlyph> glyphs = settings.shape(defined.text);
		for (const UtxLeadGlyph& glyph : glyphs)
		{
			UtxSolverItem item;
			item.width = glyph.width;
			lead.push_back(item);
		}
		if (leadGlyphs != nullptr)
		{
			*leadGlyphs = glyphs;
		}
	}
	UtxSolverLine line = UtxMakeLine(items, span, settings.GetJustification(), lead, defined.space);
	line.baseline = baseline;
	UtxBreakCandidate candidate;
	const uint32 last = end > from ? text.GetItem(end - 1).character : 0;
	if (UtxIsLineEnd(last))
	{
		candidate.kind = isLastLine ? UtxBreakCandidate::kEnd : UtxBreakCandidate::kLineEnd;
	}
	else if (UtxIsBreakingSpace(last))
	{
		candidate.kind = UtxBreakCandidate::kSpace;
	}
	else if (hyphenated)
	{
		candidate.kind = UtxBreakCandidate::kHyphen;
		candidate.penalty = settings.hyphenation.penalty;
	}
	else
	{
		candidate.kind = isLastLine ? UtxBreakCandidate::kEnd : UtxBreakCandidate::kInside;
	}
	candidate.charIndex = static_cast<int>(text.GetStart() + end - settings.paragraphStart);
	candidate.end = candidate.charIndex; // one item per character
	return UtxEvaluateLine(settings.stack, line, ctx, &candidate);
}

/*
*/
bool16 UtxCanCompose(IComposeScanner* composeScanner, TextIndex start, TextIndex end, bool16 isVertical)
{
	const UtxTimer timer(kUtxTimeCanCompose);
	if (composeScanner == nil)
	{
		return kFalse;
	}
	if (isVertical)
	{
		UtxLog("Paragraph at %d is vertical: Adobe Paragraph Composer\n", start);
		return kFalse;
	}
	TextIndex index = start;
	while (index < end)
	{
		int32 length = 0;
		TextIterator iter = composeScanner->QueryDataAt(index, nil, &length);
		if (iter.IsNull() || length <= 0)
		{
			break;
		}
		length = std::min(length, static_cast<int32>(end - index));
		for (int32 i = 0; i < length; i++)
		{
			const uint32 character = UTF32TextChar(iter[i]).GetValue();
			if (!IsSupportedCharacter(character))
			{
				UtxLog("Paragraph at %d has U+%04X at %d: Adobe Paragraph Composer\n", start, character, index + i);
				return kFalse;
			}
		}
		index += length;
	}
	return kTrue;
}

// End, UtxText.cpp.
