//========================================================================================
//
//  A range of a paragraph's text as items, the glyphs it is set with.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <string>

// Interface includes:
#include "IAttrReport.h"
#include "IBNDrawingStyle.h"
#include "ICompositionUtils.h"
#include "IComposeScanner.h"
#include "ICompositionStyle.h"
#include "IDrawingStyle.h"
#include "IEdgeAlignDict.h"
#include "IFontInstance.h"
#include "IAnchoredObjectData.h"
#include "IGeometry.h"
#include "IHyphenationStyle.h"
#include "IItemStrand.h"
#include "IKentenStyle.h"
#include "ILanguage.h"
#include "IPairKernDict.h"
#include "IPMFont.h"
#include "IRubyStyle.h"
#include "ITextModel.h"
#include "ITextAttrBoolean.h"
#include "ITextAttrClassID.h"
#include "ITextAttrRealNumber.h"
#include "IWarichuStyle.h"

// General includes:
#include "FileUtils.h"
#include "OTFeature.h"
#include "Utils.h"
#include "PMRealGlyphPoint.h"
#include "TextAttrID.h"
#include "TextID.h"
#include "textiterator.h"

// Project includes:
#include "PtsFast.h"
#include "PtsFontHeadline.h"
#include "PtsLog.h"
#include "PtsShaper.h"
#include "PtsText.h"
#include "PtsUnicode.h"

namespace
{
	/** With a width limit, how far past it PtsText::Read reads before it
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

	/** The OpenType features a run's drawing style turns on, as InDesign's
		composers have them (ICompositionUtils::GetCalculatedOTFeaturesList),
		each tag's four characters in tags and its choice in choices; or, if
		that can't be had, ligatures and contextual alternates from the text's
		attributes. Kerning and other positioning features are left out:
		kerning is the kerning method's. */
	void FeaturesOf(IComposeScanner* composeScanner, const IDrawingStyle* drawingStyle, TextIndex start, TextIndex end,
					std::string& tags, std::vector<int32>& choices)
	{
		static const std::set<std::string> positioning = {"kern", "vkrn", "palt", "vpal", "halt", "vhal", "mark", "mkmk",
														  "cpsp", "dist", "abvm", "blwm", "curs"};
		Utils<ICompositionUtils> compositionUtils;
		if (compositionUtils != nil && drawingStyle != nil)
		{
			const OpenTypeFeatureList list = compositionUtils->GetCalculatedOTFeaturesList(drawingStyle);
			for (int32 n = 0; n < list.size(); n++)
			{
				const std::string tag(list[n].GetFeature(), 4);
				if (tag[0] == '_' || positioning.count(tag) > 0)
				{
					continue; // InDesign's own, as _APF, auto positional forms
				}
				tags += tag;
				choices.push_back(list[n].GetChoice());
			}
			if (PtsLogVerbose())
			{
				static std::mutex mutex;
				static std::set<std::string> logged;
				const std::lock_guard<std::mutex> lock(mutex);
				if (logged.insert(tags).second)
				{
					std::string named;
					for (size_t k = 0; k < tags.size(); k += 4)
					{
						named += (named.empty() ? "" : " ") + tags.substr(k, 4) + "(" + std::to_string(choices[k / 4]) + ")";
					}
					PtsLog("OpenType features: %s\n", named.empty() ? "none" : named.c_str());
				}
			}
			return;
		}
		if (GetFlag(composeScanner, start, end, kTextAttrLigaturesBoss))
		{
			tags += "ligaclig";
			choices.insert(choices.end(), 2, -1);
		}
		if (GetFlag(composeScanner, start, end, kTextAttrOTFContextAltBoss))
		{
			tags += "calt";
			choices.push_back(-1);
		}
	}

	/** A run's manual kerning, the kern after each of its characters, in
		ems as tracking is; kAutoKernMagicNumber if it has none and is
		kerned with its kerning method (ICompositionStyle::GetPairKern). */
	PMReal ManualKern(const PtsRun& run)
	{
		InterfacePtr<ICompositionStyle> compositionStyle(run.GetDrawingStyle(), UseDefaultIID());
		return compositionStyle != nil ? compositionStyle->GetPairKern() : PMReal(kAutoKernMagicNumber);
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
	bool16 ReadInline(IComposeScanner* composeScanner, TextIndex index, const PtsRun& run, PtsItem& item)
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
		if (PtsLogVerbose())
		{
			PtsLog("Anchored object at %d: %s, width %.2f, height %.2f\n", index,
				   anchored == nil ? "no anchored data" : anchored->GetPosition() == IAnchoredObjectData::kStandardInline ? "inline" :
				   anchored->GetPosition() == IAnchoredObjectData::kAboveLine ? "above line" : "custom",
				   ::ToDouble(item.width), ::ToDouble(item.inlineHeight));
		}
		return kTrue;
	}

	/** The directional marks, embeddings, overrides and isolates. */
	bool16 IsDirectionalControl(uint32 character)
	{
		return character == 0x200E || character == 0x200F || (character >= 0x202A && character <= 0x202E) ||
			(character >= 0x2066 && character <= 0x2069);
	}

	/** Characters PTS sets with HarfBuzz (PtsText::ShapeWithHarfBuzz):
		Hebrew and Arabic, their presentation forms, the scripts PtsIsComplex
		names (Indic, Thai and others, combining marks), and the directional
		controls, which the bidi levels take care of. */
	bool16 IsShapedCharacter(uint32 character)
	{
		return (character >= 0x0591 && character <= 0x05FF) ||	// Hebrew
			(character >= 0x0600 && character <= 0x06FF) ||		// Arabic
			(character >= 0x0750 && character <= 0x077F) ||		// Arabic Supplement
			(character >= 0x0870 && character <= 0x08FF) ||		// Arabic Extended-B and -A
			(character >= 0xFB1D && character <= 0xFB4F) ||		// Hebrew presentation forms
			(character >= 0xFB50 && character <= 0xFDFF) ||		// Arabic presentation forms A
			(character >= 0xFE70 && character <= 0xFEFF) ||		// Arabic presentation forms B
			PtsIsComplex(character) ||							// Indic, Thai and others, combining marks
			IsDirectionalControl(character);
	}

	/** JLReq's classes of punctuation with aki (3.9), by a character: full
		stops, commas, middle dots, opening and closing brackets. Others (?
		and !, cl-04) have none. engine.js's punctuationClass. */
	PtsAki::Class PunctuationClass(uint32 character)
	{
		switch (character)
		{
		case 0x3002: case 0xFF0E: case 0xFF61: return PtsAki::kStop;		// 。．｡
		case 0x3001: case 0xFF0C: case 0xFF64: return PtsAki::kComma;	// 、，､
		case 0x30FB: case 0xFF1A: case 0xFF1B: case 0xFF65: return PtsAki::kDot; // ・：；･
		default: break;
		}
		if (character > 0xFFFF)
		{
			return PtsAki::kNone;
		}
		return PtsIsOpening(character) ? PtsAki::kOpen : PtsIsClosing(character) ? PtsAki::kClose : PtsAki::kNone;
	}

	/** Characters set as an invisible space of no width; an Indent to Here
		too, whose x the paragraph's lines after its line start at
		(PtsIndentAfter). */
	bool16 IsInvisible(uint32 character)
	{
		return character == kTextChar_DiscretionaryHyphen ||
			character == kTextChar_IndentToHere ||
			character == kTextChar_ZeroSpaceBreak ||
			character == kTextChar_ZeroSpaceNoBreak ||
			character == 0x200C ||		// zero width non-joiner
			character == 0x200D ||		// zero width joiner
			IsDirectionalControl(character);
	}

	/** The letter drawn for a character of a run: its capital with All Caps,
		its lowercase with Lowercase (IDrawingStyle::GetCapitalsMode), as
		InDesign's composers draw them; one to one, so ß stays ß. Small caps
		come with the run's OpenType features instead (FeaturesOf). */
	uint32 DrawnCharacter(const PtsRun& run, uint32 character)
	{
		IDrawingStyle* style = run.GetDrawingStyle();
		const IDrawingStyle::CapitalizeMode mode = style != nil ? style->GetCapitalsMode() : IDrawingStyle::kCapNormal;
		if (mode == IDrawingStyle::kCapAll)
		{
			return PtsToUpper(character);
		}
		if (mode == IDrawingStyle::kCapLowercase)
		{
			return PtsToLower(character);
		}
		return character;
	}

	/** @return kTrue for a footnote or endnote reference's character. */
	bool16 IsNoteReference(uint32 character)
	{
		return character == kTextChar_FootnoteMarker || character == kTextChar_EndnoteMarker;
	}

	/** Reads a footnote or endnote reference as an item: its number, as
		InDesign calculates it (ICompositionUtils::GetCalculatedTextString),
		in the reference's run. With no number, an invisible space.
	*/
	void ReadFootnote(IComposeScanner* composeScanner, TextIndex index, uint32 character, const PtsRun& run, PtsItem& item)
	{
		item.glyph = run.GetSpaceGlyph();
		item.width = 0.0;
		InterfacePtr<ITextModel> textModel(composeScanner, UseDefaultIID());
		WideString number;
		if (textModel == nil ||
			Utils<ICompositionUtils>()->GetCalculatedTextString(textModel, index, UTF32TextChar(character),
																run.GetDrawingStyle(), &number) != kSuccess)
		{
			PtsLog("%s at %d: no number\n", character == kTextChar_EndnoteMarker ? "Endnote" : "Footnote", index);
			return;
		}
		PMReal width = 0.0;
		for (int32 k = 0; k < number.CharCount(); k++)
		{
			const Text::GlyphID glyph = run.GetFontInstance()->GetGlyphID(number[k]);
			const PMReal advance = run.GetGlyphWidth(glyph);
			item.footnote.emplace_back(glyph, advance);
			width += advance;
		}
		if (!item.footnote.empty())
		{
			item.glyph = item.footnote.front().first;
			item.width = width;
		}
	}

	/** Characters only the World-Ready Composer sets: directional controls,
		and any letter or mark outside the Latin ranges IsSupportedCharacter
		has. */
	bool16 NeedsWorldReady(uint32 character)
	{
		return character >= 0x0300;
	}

	/** Characters PTS can set as one glyph each, without shaping. */
	bool16 IsSupportedCharacter(uint32 character)
	{
		if (character == kTextChar_Tab ||
			character == kTextChar_RightAlignedTab ||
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
		if (IsShapedCharacter(character))
		{
			return PtsCanShape();
		}
		// Alphabets set as Latin is, a glyph each, their marks shaped above
		// (plan-parity.md, 2.6); Korean's syllables too, its conjoining jamo
		// shaped above (plan-scripts.md, R.1); Chinese and Japanese, in the
		// Basic Multilingual Plane (R.2).
		if (PtsIsCjk(character))
		{
			return character <= 0xFFFF;
		}
		return character < 0x0300 ||						// Latin, up to the combining marks
			(character >= 0x0370 && character <= 0x03FF) ||	// Greek
			(character >= 0x0400 && character <= 0x052F) ||	// Cyrillic, its supplement
			(character >= 0x0531 && character <= 0x058F) ||	// Armenian
			(character >= 0x10A0 && character <= 0x10FF) ||	// Georgian
			(character >= 0x1C80 && character <= 0x1C8F) ||	// Cyrillic Extended-C
			(character >= 0x1C90 && character <= 0x1CBF) ||	// Georgian Extended (Mtavruli)
			(character >= 0x1E00 && character <= 0x1EFF) ||	// Latin Extended Additional
			(character >= 0x1F00 && character <= 0x1FFF) ||	// Greek Extended (polytonic)
			(character >= 0x2000 && character <= 0x2BFF) ||	// punctuation and symbols
			(character >= 0x2D00 && character <= 0x2D2F) ||	// Georgian Supplement
			(character >= 0x3130 && character <= 0x318F) ||	// Hangul compatibility jamo
			(character >= 0xA640 && character <= 0xA69F) ||	// Cyrillic Extended-B
			(character >= 0xAC00 && character <= 0xD7A3) ||	// Hangul syllables (plan-scripts.md, R.1)
			(character >= 0xFB00 && character <= 0xFB06) ||	// Latin ligatures
			(character >= 0xFB13 && character <= 0xFB17) ||	// Armenian ligatures
			(character >= 0xFFA0 && character <= 0xFFDC);	// halfwidth Hangul
	}
}

/* Constructor
*/
PtsRun::PtsRun(IDrawingStyle* drawingStyle, const PtsStyleRun* restyled)
: fDrawingStyle(drawingStyle),
  fFontInstance(nil),
  fPointSize(0.0),
  fScale(1.0),
  fLeading(0.0),
  fAscent(0.0),
  fCapHeight(0.0),
  fXHeight(0.0),
  fSpaceGlyph(kInvalidGlyphID),
  fSpaceWidth(0.0),
  fNoBreak(kFalse)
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
		InterfacePtr<ICompositionStyle> compositionStyle(fDrawingStyle, UseDefaultIID());
		fNoBreak = compositionStyle != nil && compositionStyle->GetNoBreak();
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
bool16 PtsRun::GetShapeFont(PtsShapeRequest& request) const
{
	InterfacePtr<IPMFont> font(fDrawingStyle != nil ? fDrawingStyle->QueryFont() : nil);
	if (font == nil)
	{
		return kFalse;
	}
	// Each font's file, by its PostScript name, found once.
	static std::map<std::string, std::string> paths;
	const std::string name = font->GetPostScriptName();
	auto found = paths.find(name);
	if (found == paths.end())
	{
		K2Vector<IDFile> files;
		font->GetFontFiles(files);
		std::string path;
		for (const IDFile& file : files)
		{
			PMString string;
			FileUtils::IDFileToPMString(file, string);
			path = string.GetUTF8String();
			if (!path.empty())
			{
				break;
			}
		}
		std::string faces;
		for (const std::string& face : PtsFacePostScriptNames(path))
		{
			faces += (faces.empty() ? "" : ", ") + face;
		}
		PtsLog("Shaping %s with HarfBuzz from %s (%d files; faces %s)\n", name.c_str(), path.empty() ? "no file" : path.c_str(),
			   static_cast<int>(files.size()), faces.c_str());
		found = paths.emplace(name, path).first;
	}
	if (found->second.empty())
	{
		return kFalse;
	}
	request.fontPath = found->second;
	request.postScriptName = name;
	request.axes.clear();
	if (font->IsVariableFont())
	{
		const Fixed* axes = font->AccessDesignVector();
		for (int32 a = 0; axes != nil && a < font->GetNumDesignAxes(); a++)
		{
			request.axes.push_back(static_cast<float>(axes[a] / 65536.0));
		}
	}
	request.xSize = ::ToDouble(fPointSize * fDrawingStyle->GetXScale());
	request.ySize = ::ToDouble(fPointSize * fDrawingStyle->GetYScale());
	return kTrue;
}

/*
*/
PMReal PtsRun::GetGlyphWidth(Text::GlyphID glyph) const
{
	// Advances scale with the size, so a resized run is measured at its drawing style's.
	return fFontInstance->GetGlyphWidth(glyph) * fScale;
}

/*
*/
bool16 PtsRun::GetGlyphInk(Text::GlyphID glyph, double& left, double& right) const
{
	const PMRect bounds = fFontInstance->GetGlyphBBox(glyph);
	left = ::ToDouble(bounds.Left() * fScale);
	right = ::ToDouble(bounds.Right() * fScale);
	return right > left;
}

/* Destructor
*/
PtsRun::~PtsRun()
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
bool16 PtsText::Read(IComposeScanner* composeScanner, const PtsTextServices& services,
					 TextIndex start, TextIndex end, PMReal maxWidth, const PtsParagraphSettings* settings)
{
	const PtsTimer timer(kPtsTimeRead);
	const std::vector<PtsStyleRun> none;
	const std::vector<PtsStyleRun>& restyled = settings != nullptr ? settings->restyled : none;
	const TextIndex restyledBase = settings != nullptr ? settings->paragraphStart : 0;
	fStart = start;
	fSettings = settings;
	fItems.clear();
	fRuns.clear();
	fShaped.clear();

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
		const PtsStyleRun* resized = nullptr;
		for (const PtsStyleRun& run : restyled)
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
		fRuns.push_back(std::unique_ptr<PtsRun>(new PtsRun(drawingStyle, resized)));
		const int32 runIndex = static_cast<int32>(fRuns.size()) - 1;
		const PtsRun& run = *fRuns[runIndex];
		if (!run.IsValid())
		{
			PtsLog("PtsText::Read: no font instance at %d\n", index);
			return kFalse;
		}

		int32 first = this->Count();
		length = std::min(length, static_cast<int32>(end - index));
		int32 i = 0;
		for (; i < length; i++)
		{
			const uint32 character = UTF32TextChar(iter[i]).GetValue();
			if (readLimit >= 0.0 && unshapedWidth > readLimit && !PtsIsBreakingSpace(character) &&
				!fItems.empty() && PtsIsBreakingSpace(fItems.back().character))
			{
				stopped = kTrue;
				break;
			}

			PtsItem item;
			item.character = character;
			item.run = runIndex;
			item.component = kFalse;
			item.joining = character >= 0x0600 && PtsIsLetter(character) && PtsIsJoiningScript(PtsScriptOf(character));
			item.headline = character >= 0x0900 && character <= 0x0A7F && PtsHasHeadline(PtsScriptOf(character));
			if (character == kTextChar_ObjectReplacementCharacter)
			{
				// An anchored object. The text before it and after it are shaped
				// and kerned on their own, as the object isn't a glyph.
				if (this->Count() > first)
				{
					this->ShapeRun(composeScanner, services, first);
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
			if (IsNoteReference(character))
			{
				// A footnote or endnote reference: its number, shaped and
				// kerned on its own, as an anchored object is. InDesign lays
				// out the note itself (plan-parity.md, probes F1 and F2).
				if (this->Count() > first)
				{
					this->ShapeRun(composeScanner, services, first);
					this->KernAcrossRuns(services, composeScanner, first);
				}
				ReadFootnote(composeScanner, index + i, character, run, item);
				fItems.push_back(item);
				unshapedWidth += item.width;
				first = this->Count();
				continue;
			}
			if (character == kTextChar_CR || character == kTextChar_SoftCR || character == kTextChar_Tab ||
				character == kTextChar_RightAlignedTab || character == kTextChar_FlushSpace)
			{
				// Set line ends as spaces, as InDesign does; tabs too, as wide
				// as their stops make them once a line is set (PtsSetTabs);
				// and a flush space, as wide as a word space until it stretches.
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
				item.glyph = run.GetFontInstance()->GetGlyphID(UTF32TextChar(DrawnCharacter(run, character)));
				item.width = run.GetGlyphWidth(item.glyph);
			}
			fItems.push_back(item);
			unshapedWidth += item.width;
		}
		if (this->Count() > first)
		{
			this->ShapeRun(composeScanner, services, first);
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
			if (passedMaxWidth && !PtsIsTrailingSpace(fItems[i].character) && !fItems[i].component)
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
	this->MarkKashidas();
	return kTrue;
}

/*
*/
void PtsText::MarkKashidas()
{
	if (fSettings == nullptr || fSettings->kashidaWords.empty())
	{
		return;
	}
	// Item i is the paragraph's character base + i.
	const int base = static_cast<int>(fStart - fSettings->paragraphStart);
	const int count = this->Count();
	for (const PtsKashidaWord& word : fSettings->kashidaWords)
	{
		if (word.start < base || word.end - base > count || word.joins.empty())
		{
			continue; // not all read
		}
		// The part shaped with HarfBuzz it's in, if it's all in one: one
		// font and size.
		const Shaped* shaped = nullptr;
		for (const Shaped& part : fShaped)
		{
			if (part.first <= word.start - base && word.end - base <= part.end)
			{
				shaped = &part;
				break;
			}
		}
		PtsShapeRequest request;
		if (shaped != nullptr)
		{
			request = shaped->request;
			request.start = word.start;
			request.end = word.end;
		}
		std::map<int, PtsTatweelShape> typed;
		const auto typedAt = [&](int c) -> const PtsTatweelShape&
		{
			auto found = typed.find(c);
			if (found == typed.end())
			{
				PtsTatweelShape shape;
				if (!PtsShapeWithTatweel(request, c, shape))
				{
					shape = PtsTatweelShape();
				}
				found = typed.emplace(c, shape).first;
			}
			return found->second;
		};
		// Not inside a ligature, nor, shaped with HarfBuzz, where a tatweel
		// would change what the font made (a contextual form).
		const auto allowed = [&](int c)
		{
			const PtsItem& item = fItems[c - base];
			return !item.component && !item.IsInline() && (shaped == nullptr || typedAt(c).same);
		};
		const PtsKashidaPoint* chosen = nullptr;
		for (const PtsKashidaPoint& join : word.joins)
		{
			if (allowed(join.charIndex))
			{
				chosen = &join;
				break;
			}
		}
		if (chosen != nullptr)
		{
			fItems[chosen->charIndex - base].kashida = kTrue;
		}
		// Its best join, if a tatweel typed there parts a ligature: offered,
		// for a modifier to break.
		const PtsKashidaPoint& best = word.joins.front();
		if (shaped == nullptr || chosen == &best)
		{
			continue;
		}
		const PtsTatweelShape& shape = typedAt(best.charIndex);
		if (!shape.tatweel || shape.same)
		{
			continue; // no tatweel in the font, or no ligature there to break
		}
		std::shared_ptr<PtsUnligated> unligated = std::make_shared<PtsUnligated>();
		unligated->width = shape.width - shape.plainWidth;
		unligated->start = word.start;
		unligated->end = word.end;
		unligated->glyphs = shape.glyphs;
		unligated->split = shape.split;
		fItems[best.charIndex - base].unligated = unligated;
		if (chosen != nullptr)
		{
			fItems[chosen->charIndex - base].kashidaFallback = kTrue;
		}
	}
}

/*
*/
void PtsText::ShapeRun(IComposeScanner* composeScanner, const PtsTextServices& services, int32 first)
{
	const int32 count = this->Count();
	if (fSettings == nullptr || fSettings->scripts.empty() || fSettings->levels.levels.empty() || !PtsCanShape())
	{
		this->Shape(composeScanner, services, first, count);
		return;
	}
	// Split where the script or the level changes; Latin and text in no
	// script is shaped as before, the rest with HarfBuzz.
	const std::vector<PtsScriptRun>& scripts = fSettings->scripts;
	const std::vector<uint8_t>& levels = fSettings->levels.levels;
	const auto offset = [this](int32 i) { return static_cast<int>(fStart + i - fSettings->paragraphStart); };
	const auto scriptAt = [&scripts](int at) -> const std::string&
	{
		const auto run = std::upper_bound(scripts.begin(), scripts.end(), at,
										  [](int at, const PtsScriptRun& run) { return at < run.start; });
		return run == scripts.begin() ? scripts.front().script : (run - 1)->script;
	};
	int32 from = first;
	while (from < count)
	{
		const int at = offset(from);
		if (at < 0 || at >= static_cast<int>(levels.size()))
		{
			this->Shape(composeScanner, services, from, count);
			return;
		}
		const std::string& script = scriptAt(at);
		const uint8_t level = levels[at];
		int32 end = from + 1;
		while (end < count && offset(end) < static_cast<int>(levels.size()) && levels[offset(end)] == level &&
			   scriptAt(offset(end)) == script)
		{
			end++;
		}
		// Latin with a combining mark goes to HarfBuzz too, which places the
		// mark on its letter (plan-scripts.md, A.4 and Q.1).
		bool16 marked = kFalse;
		for (int32 i = from; i < end && !marked; i++)
		{
			marked = PtsIsComplex(fItems[i].character);
		}
		const bool16 latin = (script == "Latn" || script == "Zyyy") && !marked;
		if (latin || !this->ShapeWithHarfBuzz(composeScanner, from, end, script == "Zyyy" ? std::string("Latn") : script, level % 2 == 1))
		{
			this->Shape(composeScanner, services, from, end);
		}
		from = end;
	}
}

/*
*/
bool16 PtsText::ShapeWithHarfBuzz(IComposeScanner* composeScanner, int32 first, int32 end, const std::string& script, bool rtl)
{
	const PtsRun& run = *fRuns[fItems[first].run];
	PtsShapeRequest request;
	if (!run.GetShapeFont(request))
	{
		return kFalse;
	}
	const TextIndex runStart = fStart + first;
	const TextIndex runEnd = fStart + end;
	request.text = &fSettings->text;
	request.start = static_cast<int>(runStart - fSettings->paragraphStart);
	request.end = static_cast<int>(runEnd - fSettings->paragraphStart);
	request.rtl = rtl;
	request.script = script;
	InterfacePtr<IHyphenationStyle> hyphenationStyle(run.GetDrawingStyle(), UseDefaultIID());
	InterfacePtr<ILanguage> language(hyphenationStyle != nil ? hyphenationStyle->QueryLanguage() : nil);
	if (language != nil && language->GetOpenTypeLanguageTag() != nil)
	{
		request.language = language->GetOpenTypeLanguageTag();
	}
	if (!GetFlag(composeScanner, runStart, runEnd, kTextAttrLigaturesBoss))
	{
		request.features.push_back("liga=0");
	}
	// Consecutive CJK punctuation set solid as the font says (JLReq 3.1.4);
	// kanji and kana not kerned, on their em grid, as the demo shapes them (R.4).
	request.features.push_back("chws");
	const bool solid = script == "Hani" || script == "Hira" || script == "Kana";
	const ClassID kerningMethod = GetKerningMethod(composeScanner, runStart, runEnd);
	if (kerningMethod == kPairKerningOffBoss || solid)
	{
		request.features.push_back("kern=0");
	}
	std::vector<PtsShapedGlyph> glyphs;
	if (!PtsShape(request, glyphs))
	{
		return kFalse;
	}
	fShaped.push_back(Shaped{first, end, request});
	for (int32 i = first; i < end; i++)
	{
		fItems[i].glyphs.clear();
	}
	for (const PtsShapedGlyph& shaped : glyphs)
	{
		const int32 i = static_cast<int32>(fSettings->paragraphStart + shaped.cluster - fStart);
		if (i < first || i >= end)
		{
			continue;
		}
		PtsGlyph glyph = {static_cast<Text::GlyphID>(shaped.glyph), shaped.advance, shaped.dx, shaped.dy};
		fItems[i].glyphs.push_back(glyph);
	}
	for (int32 i = first; i < end; i++)
	{
		PtsItem& item = fItems[i];
		if (item.IsInline())
		{
			item.glyphs.clear();
			continue;
		}
		const bool16 invisible = IsInvisible(item.character);
		if (invisible || PtsIsLineEnd(item.character) || item.character == kTextChar_Tab ||
			item.character == kTextChar_RightAlignedTab || item.character == kTextChar_FlushSpace)
		{
			// Set as Read sets them, as spaces, an invisible one of no width:
			// HarfBuzz gives them the font's glyph for the character, which
			// most fonts don't have, so they were drawn as .notdef boxes. They
			// still shape the text around them (a joiner, a non-joiner).
			item.glyphs.clear();
			item.glyph = run.GetSpaceGlyph();
			item.width = invisible ? PMReal(0.0) : run.GetSpaceWidth();
			continue;
		}
		if (item.glyphs.empty())
		{
			// In a ligature, or a character HarfBuzz left no glyph for.
			item.glyph = run.GetSpaceGlyph();
			item.width = 0.0;
			item.component = kTrue;
			continue;
		}
		item.glyph = item.glyphs[0].glyph;
		item.width = 0.0;
		for (const PtsGlyph& glyph : item.glyphs)
		{
			item.width += glyph.advance;
		}
	}
	// A letter an unseen virama joins to the syllable before it (स्|व) is
	// part of that syllable: its glyphs go on the syllable's first item, so
	// no break, letter spacing or tracking parts the conjunct, as engine.js's
	// joinSyllables (plan-scripts.md, Q.2).
	for (int32 i = first + 1; i < end; i++)
	{
		PtsItem& item = fItems[i];
		const int at = static_cast<int>(fStart + i - fSettings->paragraphStart);
		if (item.component || item.glyphs.empty() || !PtsContinuesSyllable(fSettings->text, at))
		{
			continue;
		}
		int32 head = i - 1;
		while (head > first && fItems[head].component)
		{
			head--;
		}
		if (fItems[head].component || fItems[head].glyphs.empty() || fItems[head].IsInline())
		{
			continue;
		}
		fItems[head].glyphs.insert(fItems[head].glyphs.end(), item.glyphs.begin(), item.glyphs.end());
		fItems[head].width += item.width;
		item.glyphs.clear();
		item.glyph = run.GetSpaceGlyph();
		item.width = 0.0;
		item.component = kTrue;
	}
	this->MarkHeadlineJoins(first, end);
	// Punctuation's aki, which halt takes out (R.4; engine.js's markAki).
	for (int32 i = first; i < end; i++)
	{
		PtsItem& item = fItems[i];
		const PtsAki::Class cls = PunctuationClass(item.character);
		if (cls == PtsAki::kNone || item.component || item.glyphs.size() != 1)
		{
			continue;
		}
		PtsShapedGlyph shaped;
		shaped.glyph = item.glyphs[0].glyph;
		shaped.advance = ::ToDouble(item.glyphs[0].advance);
		shaped.dx = ::ToDouble(item.glyphs[0].dx);
		double before = 0.0;
		double after = 0.0;
		if (PtsAkiOf(request, static_cast<char16_t>(item.character), shaped, before, after))
		{
			item.aki.cls = cls;
			item.aki.before = before;
			item.aki.after = after;
		}
	}
	// Tracking, as Shape, but never between two joining letters.
	const PMReal tracking = GetTracking(composeScanner, runStart, runEnd);
	if (tracking != 0.0)
	{
		const PMReal amount = tracking * run.GetPointSize();
		for (int32 i = first; i < end; i++)
		{
			const bool16 joined = fItems[i].joining && i + 1 < this->Count() && fItems[i + 1].joining;
			if (!fItems[i].component && !PtsIsLineEnd(fItems[i].character) && !joined)
			{
				fItems[i].width += amount;
			}
		}
	}
	return kTrue;
}

/*
*/
void PtsText::MarkHeadlineJoins(int32 first, int32 end)
{
	if (std::none_of(fItems.begin() + first, fItems.begin() + end, [](const PtsItem& item) { return item.headline; }))
	{
		return;
	}
	const PtsRun& run = *fRuns[fItems[first].run];
	InterfacePtr<IPMFont> font(run.GetDrawingStyle()->QueryFont());
	IFontInstance* instance = run.GetFontInstance();
	if (font == nil || instance == nil)
	{
		return;
	}
	const Fixed* axes = font->IsVariableFont() ? font->AccessDesignVector() : nil;
	const int32 axisCount = axes != nil ? font->GetNumDesignAxes() : 0;
	for (int32 i = first + 1; i < end; i++)
	{
		PtsItem& b = fItems[i];
		if (!b.headline || !fItems[i - 1].headline || b.component || b.glyphs.empty() || !(b.glyphs[0].advance > 0.0))
		{
			continue;
		}
		// The syllable's last glyph with a width: the one the headline leaves
		// it by, its first item's (ShapeWithHarfBuzz put a conjunct's there).
		int32 head = i - 1;
		while (head > first && fItems[head].component)
		{
			head--;
		}
		const PtsItem& a = fItems[head];
		const PtsGlyph* before = nullptr;
		for (const PtsGlyph& glyph : a.glyphs)
		{
			if (glyph.advance > 0.0)
			{
				before = &glyph;
			}
		}
		if (before == nullptr || !a.headline)
		{
			continue;
		}
		const std::string script = PtsScriptOf(b.character);
		const std::string scriptBefore = PtsScriptOf(a.character);
		b.headlineJoin =
			PtsFontGlyphHeadline(font, axes, axisCount, instance, scriptBefore, before->glyph).edges.right &&
			PtsFontGlyphHeadline(font, axes, axisCount, instance, script, b.glyphs[0].glyph).edges.left;
	}
}

/*
*/
void PtsText::Shape(IComposeScanner* composeScanner, const PtsTextServices& services,
					int32 first, int32 end)
{
	const int32 count = end - first;
	const PtsRun& run = *fRuns[fItems[first].run];
	IFontInstance* fontInstance = run.GetFontInstance();
	const TextIndex runStart = fStart + first;
	const TextIndex runEnd = fStart + end;

	// The OpenType features the run's attributes turn on, as InDesign's
	// composers calculate them: substitutions only. Positions come from
	// InDesign's kerning below.
	std::string features;
	std::vector<int32> choices;
	FeaturesOf(composeScanner, run.GetDrawingStyle(), runStart, runEnd, features, choices);
	const int32 numFeatures = static_cast<int32>(choices.size());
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
				PtsItem& item = fItems[first + i];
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
			PtsLog("PtsText::Shape: %d characters at %d gave %d glyphs, %d deleted: left unshaped\n",
				   count, runStart, static_cast<int32>(numPoints), deleted);
		}
	}

	// Manual kerning: the run's own kern after each of its characters, in
	// place of its kerning method's.
	const PMReal manualKern = ManualKern(run);
	if (manualKern != kAutoKernMagicNumber)
	{
		const PMReal amount = manualKern * run.GetPointSize();
		for (int32 i = first; i < end; i++)
		{
			if (!fItems[i].component && !PtsIsLineEnd(fItems[i].character))
			{
				fItems[i].width += amount;
			}
		}
		if (PtsLogVerbose())
		{
			PtsLog("Manual kerning at %d to %d: %.4f em, %.3f pt after each character\n", runStart, runEnd,
				   ::ToDouble(manualKern), ::ToDouble(amount));
		}
	}

	// Kerning, between the visible glyphs, with the run's kerning method.
	const ClassID kerningMethod = GetKerningMethod(composeScanner, runStart, runEnd);
	if (manualKern == kAutoKernMagicNumber && kerningMethod != kInvalidClass && kerningMethod != kPairKerningOffBoss)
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
		for (int32 i = first; i < end; i++)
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
					// None beside Chinese or Japanese, each an em on the grid
					// (JLReq 3.1.1), as the demo shapes them with -kern (R.2).
					if (PtsIsCjk(fItems[visible[j]].character) || PtsIsCjk(fItems[visible[j + 1]].character))
					{
						continue;
					}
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
		for (int32 i = first; i < end; i++)
		{
			if (!fItems[i].component && !PtsIsLineEnd(fItems[i].character))
			{
				fItems[i].width += amount;
			}
		}
	}
}

/*
*/
void PtsText::KernAcrossRuns(const PtsTextServices& services, IComposeScanner* composeScanner, int32 first)
{
	int32 before = first - 1;
	while (before >= 0 && fItems[before].component)
	{
		before--;
	}
	if (before < 0 || first >= this->Count() || fItems[before].IsInline() || fItems[first].IsInline() ||
		fItems[before].IsFootnote() || fItems[first].IsFootnote() ||
		!fItems[before].glyphs.empty() || !fItems[first].glyphs.empty())
	{
		return;
	}
	const PtsRun& run1 = *fRuns[fItems[before].run];
	const PtsRun& run2 = *fRuns[fItems[first].run];
	if (PtsIsCjk(fItems[before].character) || PtsIsCjk(fItems[first].character) ||
		ManualKern(run1) != kAutoKernMagicNumber ||
		!run1.GetDrawingStyle()->CanSimpleKernWith(run2.GetDrawingStyle(), kFalse /*horizontal*/))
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
bool16 PtsIsBreakingSpace(uint32 character)
{
	return character == kTextChar_Space || character == kTextChar_ZeroSpaceBreak || character == kTextChar_FlushSpace;
}

/*
*/
bool16 PtsIsLineEnd(uint32 character)
{
	return character == kTextChar_CR || character == kTextChar_SoftCR;
}

/*
*/
bool16 PtsIsTrailingSpace(uint32 character)
{
	return PtsIsBreakingSpace(character) || PtsIsLineEnd(character);
}

/*
*/
namespace
{
	/** The Chinese and Japanese gap before item i (engine.js's gapItems):
		between two glyphs, the one before not a component of a ligature
		with it, by the characters on either side (PtsCjkClassOf). */
	PtsSolverItem::Gap CjkGapBefore(const PtsText& text, int32 i)
	{
		const PtsItem& a = text.GetItem(i - 1);
		const PtsItem& b = text.GetItem(i);
		if (b.component || a.IsInline() || b.IsInline() || PtsIsTrailingSpace(a.character) || PtsIsTrailingSpace(b.character))
		{
			return PtsSolverItem::kNoGap;
		}
		const PtsCjkClass before = PtsCjkClassOf(a.character);
		const PtsCjkClass after = PtsCjkClassOf(b.character);
		if (before == kPtsCjkLetter && after == kPtsCjkLetter)
		{
			return PtsSolverItem::kCjkGap;
		}
		if (before == kPtsCjkLetter && after == kPtsWestern)
		{
			return PtsSolverItem::kMixedBefore;
		}
		if (before == kPtsWestern && after == kPtsCjkLetter)
		{
			return PtsSolverItem::kMixedAfter;
		}
		return PtsSolverItem::kNoGap;
	}

	/** The items from to end as the solver sees them. */
	std::vector<PtsSolverItem> ItemsOf(const PtsText& text, int32 from, int32 end, const PtsParagraphSettings& settings)
	{
		std::vector<PtsSolverItem> items;
		for (int32 i = from; i < end; i++)
		{
			PtsSolverItem item;
			item.width = ::ToDouble(text.GetItem(i).width);
			item.isSpace = PtsIsTrailingSpace(text.GetItem(i).character);
			item.isTab = text.GetItem(i).character == kTextChar_Tab || text.GetItem(i).character == kTextChar_RightAlignedTab;
			item.tabToEnd = text.GetItem(i).character == kTextChar_RightAlignedTab;
			item.flush = text.GetItem(i).character == kTextChar_FlushSpace;
			item.isBox = text.GetItem(i).IsInline() || item.isTab;
			item.character = static_cast<char32_t>(text.GetItem(i).character);
			item.charIndex = static_cast<int>(text.GetStart() + i - settings.paragraphStart);
			item.unit = ::ToDouble(text.GetRun(text.GetItem(i).run).GetSpaceWidth());
			item.size = ::ToDouble(text.GetRun(text.GetItem(i).run).GetPointSize());
			item.joining = text.GetItem(i).joining;
			item.headline = text.GetItem(i).headline;
			// A gap before it between two words of Thai and the scripts like
			// it, or between two of their clusters (engine.js's gapItems); or
			// a headline join (MarkHeadlineJoins). None between Chinese or
			// Japanese characters, which break there too (R.2).
			if (PtsWordBreakAt(text, i, settings) && PtsIsUnspaced(text.GetItem(i - 1).character) &&
				PtsIsUnspaced(text.GetItem(i).character))
			{
				item.gap = PtsSolverItem::kWordGap;
			}
			else if (i > from && text.GetItem(i).headlineJoin)
			{
				item.gap = PtsSolverItem::kHeadlineGap;
			}
			else if (i > from && !settings.wordBreaks.empty())
			{
				const PtsItem& a = text.GetItem(i - 1);
				const PtsItem& b = text.GetItem(i);
				if (!b.component && PtsIsUnspaced(a.character) && PtsIsUnspaced(b.character) && !PtsIsMark(b.character))
				{
					item.gap = PtsSolverItem::kClusterGap;
				}
			}
			// Chinese and Japanese gaps (R.3): between two kanji or kana,
			// and beside a Latin letter or digit, where no other gap is.
			if (settings.cjkText && i > from && item.gap == PtsSolverItem::kNoGap)
			{
				item.gap = CjkGapBefore(text, i);
			}
			const PtsItem& textItem = text.GetItem(i);
			item.aki = textItem.aki;
			item.kashida = textItem.kashida;
			item.kashidaFallback = textItem.kashidaFallback;
			item.ligatureKashida = textItem.unligated != nullptr;
			item.ligatureWidth = textItem.unligated != nullptr ? textItem.unligated->width : 0.0;
			items.push_back(item);
		}
		return items;
	}

	/** A span mirrored about axis: still from x0 to x1. */
	PtsSpan Mirrored(const PtsSpan& span, double axis)
	{
		PtsSpan mirrored;
		mirrored.x0 = axis - span.x1;
		mirrored.x1 = axis - span.x0;
		return mirrored;
	}
}

/*
*/
PtsSpan PtsSpanOf(const PMReal& x, const PMReal& width)
{
	PtsSpan span;
	span.x0 = ::ToDouble(x);
	span.x1 = ::ToDouble(x + width);
	return span;
}

/*
*/
bool16 PtsHyphenAt(const PtsText& text, int32 end, const PtsParagraphSettings& settings, PtsLeadGlyph* glyph)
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
		const PtsRun& run = text.GetRun(text.GetItem(end - 1).run);
		glyph->glyph = run.GetFontInstance()->GetGlyphID(UTF32TextChar(kTextChar_HyphenMinus));
		glyph->width = ::ToDouble(run.GetGlyphWidth(glyph->glyph));
	}
	return kTrue;
}

/*
*/
bool16 PtsDashAt(const PtsText& text, int32 end)
{
	if (end < 2 || end >= text.Count())
	{
		return kFalse;
	}
	const uint32 dash = text.GetItem(end - 1).character;
	if (dash != '-' && dash != 0x2010 && dash != 0x2013 && dash != 0x2014)
	{
		return kFalse;
	}
	const PtsItem& next = text.GetItem(end);
	return !next.component && !text.GetItem(end - 1).component && PtsIsLetterOrNumber(text.GetItem(end - 2).character) &&
		   PtsIsLetterOrNumber(next.character);
}

/*
*/
bool16 PtsWordBreakAt(const PtsText& text, int32 end, const PtsParagraphSettings& settings)
{
	if (end < 1 || end >= text.Count() || settings.wordBreaks.empty())
	{
		return kFalse;
	}
	const int at = static_cast<int>(text.GetStart() + end - settings.paragraphStart);
	return std::binary_search(settings.wordBreaks.begin(), settings.wordBreaks.end(), at) && !text.GetItem(end).component;
}

/*
*/
bool16 PtsTabBreakAt(const PtsText& text, int32 end)
{
	if (end < 1 || end >= text.Count() || text.GetItem(end - 1).character != kTextChar_Tab)
	{
		return kFalse;
	}
	const uint32 next = text.GetItem(end).character;
	return !PtsIsTrailingSpace(next) && next != kTextChar_Tab;
}

/*
*/
bool16 PtsNoBreakAt(const PtsText& text, int32 end)
{
	if (end < 1 || end >= text.Count())
	{
		return kFalse;
	}
	return !PtsIsLineEnd(text.GetItem(end - 1).character) && text.IsNoBreak(end - 1) && text.IsNoBreak(end);
}

/*
*/
bool16 PtsText::IsNoBreak(int32 i) const
{
	if (fSettings != nullptr && !fSettings->noBreak.empty())
	{
		const TextIndex k = fStart + i - fSettings->paragraphStart;
		return k >= 0 && k < static_cast<TextIndex>(fSettings->noBreak.size()) && fSettings->noBreak[k];
	}
	return fRuns[fItems[i].run]->GetNoBreak();
}

/*
*/
PtsLineStart PtsNextLineStart(const PtsModifierStack& stack, const PtsEvaluation& evaluation, const PtsLineStart& at,
							  bool16 hyphen)
{
	PtsLineStart next;
	next.lineIndex = at.lineIndex + 1;
	next.lineState = PtsFinishLine(stack, evaluation);
	next.hyphens = hyphen ? at.hyphens + 1 : 0;
	next.indented = at.indented;
	next.indent = at.indent;
	double x = 0.0;
	if (PtsIndentAfter(evaluation, x))
	{
		next.indented = true;
		next.indent = x;
	}
	return next;
}

/*
*/
TextIndex PtsLastIndentToHere(IComposeScanner* composeScanner, TextIndex from, TextIndex end)
{
	TextIndex last = -1;
	TextIndex index = from;
	while (composeScanner != nil && index < end)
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
			if (UTF32TextChar(iter[i]).GetValue() == kTextChar_IndentToHere)
			{
				last = index + i;
			}
		}
		index += length;
	}
	return last;
}

/*
*/
PtsSpan PtsTileSpan(const PtsText& text, int32 from, const PMReal& x, const PMReal& width,
					const PtsParagraphSettings& settings, const PtsLineStart& at)
{
	const PtsSpan physical = PtsSpanOf(x, width);
	if (settings.stack.empty())
	{
		return physical;
	}
	// A right-to-left paragraph's hooks see its lines mirrored (PtsEvaluateTile).
	const PtsSpan slot = settings.style.rtl ? Mirrored(physical, settings.MirrorAxis()) : physical;
	PtsLineContext ctx = PtsContextOf(settings, at, slot);
	ctx.startChar = static_cast<int>(text.GetStart() + from - settings.paragraphStart);
	const PtsSpan span = PtsLineSpan(settings.stack, slot, ItemsOf(text, from, text.Count(), settings), ctx);
	return settings.style.rtl ? Mirrored(span, settings.MirrorAxis()) : span;
}

/*
*/
PtsLineContext PtsContextOf(const PtsParagraphSettings& settings, const PtsLineStart& at, const PtsSpan& span)
{
	PtsLineContext ctx;
	ctx.span = span;
	ctx.text = settings.text.empty() ? nullptr : &settings.text;
	ctx.nextText = settings.hasNextText ? &settings.nextText : nullptr;
	ctx.frame = settings.frame;
	ctx.measure = settings.measure;
	ctx.lineIndex = at.lineIndex;
	ctx.lineState = at.lineState;
	ctx.state = settings.state;
	ctx.style = settings.style;
	ctx.levels = settings.bidi ? &settings.levels : nullptr;
	return ctx;
}

namespace
{
	/** How far a glyph of a run hangs past the line's start (start) or end,
		with Optical Margin Alignment: InDesign's own amount for it, at the
		story's size. The start is the left margin, or the right in a
		right-to-left paragraph, whose lines are mirrored.

		Always outward, as InDesign's own composers hang glyphs: the amounts'
		signs aren't documented, and they aren't all the same way (Nov 17,
		2026: letters hung out, quotation marks came back the other way and
		went in). PTS-verbose logs each glyph's amounts once, as given. */
	double HangOf(const PtsText& text, int32 run, Text::GlyphID glyph, bool start, const PtsParagraphSettings& settings)
	{
		IDrawingStyle* style = text.GetRun(run).GetDrawingStyle();
		if (style == nil || glyph == kInvalidGlyphID)
		{
			return 0.0;
		}
		const PMReal size(settings.opticalMargin);
		const bool left = start != settings.style.rtl;
		const double hang = ::ToDouble(left ? settings.edgeAlign->LeftEdgeAdjustment(style, size, glyph)
											: settings.edgeAlign->RightEdgeAdjustment(style, size, glyph));
		if (PtsLogVerbose())
		{
			static std::mutex mutex;
			static std::set<std::pair<int32, bool>> logged;
			std::lock_guard<std::mutex> lock(mutex);
			if (logged.insert(std::make_pair(static_cast<int32>(glyph), left)).second)
			{
				PtsLog("Optical margin: glyph %d, %s edge, at %g pt: %g pt as given (width %g)\n", static_cast<int>(glyph),
					   left ? "left" : "right", settings.opticalMargin, hang, ::ToDouble(text.GetRun(run).GetGlyphWidth(glyph)));
			}
		}
		return std::fabs(hang);
	}

	/** A line's span widened by how far its first and last visible glyphs
		hang past it (plan-typesetting.md, Optical Margin Alignment): the
		first's, unless a lead starts the line, and the last's, its hyphen if
		it has one. Spaces, tabs and anchored objects don't hang. Nor does
		punctuation with aki: the line head's and line end's rules place it
		(PtsTrimLineEdges), which InDesign's amounts for CJK brackets would
		undo, as the demo's OPTICAL_MARGIN_HANG has none for them. */
	PtsSpan Hung(const PtsText& text, int32 from, int32 end, const PtsSpan& span, bool lead,
				 const PtsLeadGlyph* hyphen, const PtsParagraphSettings& settings)
	{
		if (!(settings.opticalMargin > 0.0) || settings.edgeAlign == nullptr || end <= from)
		{
			return span;
		}
		const auto hangs = [&text](int32 k)
		{
			const PtsItem& item = text.GetItem(k);
			return !item.component && !item.IsInline() && item.character != kTextChar_Tab && !PtsIsBreakingSpace(item.character) &&
				   !PtsIsLineEnd(item.character) && item.character != kTextChar_Space;
		};
		const auto hangOf = [&text, &settings](int32 k, bool start)
		{
			const PtsItem& item = text.GetItem(k);
			return item.aki.cls != PtsAki::kNone ? 0.0 : HangOf(text, item.run, item.glyph, start, settings);
		};
		PtsSpan hung = span;
		if (!lead)
		{
			for (int32 k = from; k < end; k++)
			{
				if (hangs(k))
				{
					hung.x0 -= hangOf(k, true);
					break;
				}
			}
		}
		if (hyphen != nullptr)
		{
			hung.x1 += HangOf(text, text.GetItem(end - 1).run, hyphen->glyph, false, settings);
		}
		else
		{
			for (int32 k = end - 1; k >= from; k--)
			{
				if (hangs(k))
				{
					hung.x1 += hangOf(k, false);
					break;
				}
			}
		}
		return hung;
	}
}

/*
*/
PtsEvaluation PtsEvaluateTile(const PtsText& text, int32 from, int32 end, const PtsSpan& tileSpan,
							  bool16 isLastLine, const PtsParagraphSettings& settings, const PtsLineStart& at,
							  double baseline, std::vector<PtsLeadGlyph>* leadGlyphs, PtsFastLines* fast)
{
	const PtsTimer timer(kPtsTimeEvaluate);
	// A right-to-left paragraph is set in its parcel mirrored about its
	// middle, so every hook sees its lines start at the span's x0, as
	// engine.js does; PtsLineFitter mirrors the positions back.
	const PtsSpan span = settings.style.rtl ? Mirrored(tileSpan, settings.MirrorAxis()) : tileSpan;
	PtsLeadGlyph hyphen;
	const bool16 hyphenated = end > from && PtsHyphenAt(text, end, settings, &hyphen);
	std::vector<PtsSolverItem> tail;
	if (hyphenated)
	{
		PtsSolverItem item;
		item.width = hyphen.width;
		item.unit = ::ToDouble(text.GetRun(text.GetItem(end - 1).run).GetSpaceWidth());
		tail.push_back(item); // charIndex -1: no character, as engine.js's hyphen
	}
	PtsLineContext ctx = PtsContextOf(settings, at, span);
	ctx.startChar = static_cast<int>(text.GetStart() + from - settings.paragraphStart);
	ctx.isLastLine = isLastLine;

	PtsBreakCandidate candidate;
	const uint32 last = end > from ? text.GetItem(end - 1).character : 0;
	if (PtsIsLineEnd(last))
	{
		candidate.kind = isLastLine ? PtsBreakCandidate::kEnd : PtsBreakCandidate::kLineEnd;
	}
	else if (PtsIsBreakingSpace(last))
	{
		candidate.kind = PtsBreakCandidate::kSpace;
	}
	else if (hyphenated)
	{
		candidate.kind = PtsBreakCandidate::kHyphen;
		candidate.penalty = settings.hyphenation.penalty;
	}
	else if (!isLastLine && PtsDashAt(text, end))
	{
		candidate.kind = PtsBreakCandidate::kDash;
		// After a hyphen typed in the text, as a hyphenation point's (TeX's
		// \exhyphenpenalty, Adobe's Paragraph Composer's too), but never
		// forbidden; after a dash, nothing. As engine.js's dashPenalty.
		if (last == '-' || last == 0x2010)
		{
			candidate.penalty = std::min(settings.hyphenation.penalty, kPtsForbidden - 1.0);
		}
	}
	else if (!isLastLine && PtsTabBreakAt(text, end))
	{
		candidate.kind = PtsBreakCandidate::kTab;
	}
	else if (!isLastLine && PtsWordBreakAt(text, end, settings))
	{
		candidate.kind = PtsBreakCandidate::kChar;
	}
	else
	{
		candidate.kind = isLastLine ? PtsBreakCandidate::kEnd : PtsBreakCandidate::kInside;
	}
	candidate.charIndex = static_cast<int>(text.GetStart() + end - settings.paragraphStart);
	candidate.end = candidate.charIndex; // one item per character

	// Text a modifier sets at the line's start, in the paragraph's first font.
	std::vector<PtsSolverItem> lead;
	PtsLead defined;
	if (settings.shape && PtsLeadOf(settings.stack, ctx, defined))
	{
		const std::vector<PtsLeadGlyph> glyphs = settings.shape(defined.text);
		for (const PtsLeadGlyph& glyph : glyphs)
		{
			PtsSolverItem item;
			item.width = glyph.width;
			lead.push_back(item);
		}
		if (leadGlyphs != nullptr)
		{
			*leadGlyphs = glyphs;
		}
	}
	// With Optical Margin Alignment, the line's own span: wider by how far
	// its first and last glyphs hang past it. Hooks still see the slot's in ctx.span.
	const PtsSpan lineSpan = Hung(text, from, end, span, !lead.empty() || defined.space > 0.0,
								  hyphenated ? &hyphen : nullptr, settings);
	// Measured from the paragraph's totals, if it can be, without a lead,
	// and without an Indent to Here, whose position is needed (PtsIndentAfter).
	bool16 here = kFalse;
	for (int32 k = from; fast != nullptr && k < end && !here; k++)
	{
		here = text.GetItem(k).character == kTextChar_IndentToHere;
	}
	// Punctuation's aki at the line's edges (R.5): a line that trims any is
	// built, as the fast path's totals have the punctuation whole.
	std::vector<PtsSolverItem> items;
	bool trimmed = false;
	if (settings.cjkText)
	{
		items = ItemsOf(text, from, end, settings);
		items.insert(items.end(), tail.begin(), tail.end());
		trimmed = !lead.empty() || defined.space > 0.0 ? false
			: PtsTrimLineEdges(items, hyphenated, text.GetStart() + from == settings.paragraphStart, lineSpan,
							   settings.GetJustification(), settings.stack, ctx);
	}
	PtsEvaluation measured;
	if (fast != nullptr && !here && lead.empty() && !(defined.space > 0.0) && !trimmed &&
		fast->Measure(from, end, tail, ctx, candidate, baseline, measured, &lineSpan))
	{
		return measured;
	}
	if (!settings.cjkText)
	{
		items = ItemsOf(text, from, end, settings);
		items.insert(items.end(), tail.begin(), tail.end());
	}
	PtsSolverLine line = PtsMakeLine(items, lineSpan, settings.GetJustification(), lead, defined.space);
	line.baseline = baseline;
	return PtsEvaluateLine(settings.stack, line, ctx, &candidate);
}

/*
*/
std::unique_ptr<PtsFastLines> PtsFastLinesOf(const PtsText& text, const PtsParagraphSettings& settings)
{
	if (!PtsFastLines::Applies(settings.stack))
	{
		return nullptr;
	}
	const PtsTimer timer(kPtsTimeTotals);
	const PtsLineContext ctx = PtsContextOf(settings, PtsLineStart(), PtsSpan());
	return std::unique_ptr<PtsFastLines>(
		new PtsFastLines(settings.stack, ItemsOf(text, 0, text.Count(), settings), settings.GetJustification(), ctx));
}

/*
*/
bool16 PtsCanCompose(IComposeScanner* composeScanner, TextIndex start, TextIndex end, bool16 isVertical,
					 bool16* worldReady)
{
	const PtsTimer timer(kPtsTimeCanCompose);
	static bool logged = false;
	if (!logged)
	{
		logged = true;
		PtsLog("HarfBuzz from InDesign's WRServices: %s (logged once)\n",
			   PtsCanShape() ? "found; Arabic, Hebrew and right-to-left paragraphs are set by PTS" :
							   "not found; they go to the World-Ready Paragraph Composer");
	}
	if (worldReady != nullptr)
	{
		*worldReady = kFalse;
	}
	if (composeScanner == nil)
	{
		return kFalse;
	}
	if (isVertical)
	{
		PtsLog("Paragraph at %d is vertical: Adobe Paragraph Composer\n", start);
		return kFalse;
	}
	// Right to left needs HarfBuzz (plan-scripts.md, section 6).
	IDrawingStyle* drawingStyle = composeScanner->GetCompleteStyleAt(start);
	InterfacePtr<ICompositionStyle> compositionStyle(drawingStyle, UseDefaultIID());
	const bool16 rightToLeft = compositionStyle != nil && compositionStyle->GetParagraphDirection() == ICompositionStyle::kParagraphDirRTL;
	if (worldReady != nullptr)
	{
		*worldReady = rightToLeft; // which Adobe composer, if PTS doesn't set it
	}
	if (rightToLeft && !PtsCanShape())
	{
		PtsLog("Paragraph at %d is right to left: World-Ready Paragraph Composer\n", start);
		if (worldReady != nullptr)
		{
			*worldReady = kTrue;
		}
		return kFalse;
	}
	TextIndex index = start;
	bool16 cjk = kFalse;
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
			if (IsNoteReference(character))
			{
				continue; // set as its number; InDesign lays out the note
			}
			if (worldReady != nullptr && IsShapedCharacter(character))
			{
				*worldReady = kTrue;
			}
			cjk = cjk || PtsIsCjk(character);
			if (!IsSupportedCharacter(character))
			{
				const bool16 needsWorldReady = NeedsWorldReady(character);
				PtsLog("Paragraph at %d has U+%04X at %d: %s\n", start, character, index + i,
					   needsWorldReady ? "World-Ready Paragraph Composer" : "Adobe Paragraph Composer");
				if (worldReady != nullptr)
				{
					*worldReady = needsWorldReady;
				}
				return kFalse;
			}
		}
		index += length;
	}
	// Ruby, warichu and kenten, which a Japanese InDesign sets and PTS
	// doesn't (plan-scripts.md, R.8): the Japanese composers' work.
	for (TextIndex at = start; cjk && at < end;)
	{
		int32 left = 0;
		IDrawingStyle* style = composeScanner->GetCompleteStyleAt(at, &left);
		InterfacePtr<IRubyStyle> ruby(style, UseDefaultIID());
		InterfacePtr<IWarichuStyle> warichu(style, UseDefaultIID());
		InterfacePtr<IKentenStyle> kenten(style, UseDefaultIID());
		const char* what = ruby != nil && ruby->GetRubyFlag() ? "ruby"
			: warichu != nil && warichu->GetWarichuFlag() ? "warichu"
			: kenten != nil && kenten->GetKentenKind() != IKentenStyle::Kenten_None ? "kenten" : nullptr;
		if (what != nullptr)
		{
			PtsLog("Paragraph at %d has %s at %d: Adobe Paragraph Composer\n", start, what, at);
			return kFalse;
		}
		if (style == nil || left <= 0)
		{
			break;
		}
		at += left;
	}
	// Bullets and numbering: the marker is an adornment Adobe's composers add
	// and a third-party one can't make (indesign-quirks.md). After the scan,
	// so worldReady still picks the composer the text needs.
	InterfacePtr<IBNDrawingStyle> list(drawingStyle, UseDefaultIID());
	if (list != nil && list->IsBulletOrNumberingApplied())
	{
		PtsLog("Paragraph at %d has bullets or numbering: %s\n", start,
			   worldReady != nullptr && *worldReady ? "World-Ready Paragraph Composer" : "Adobe Paragraph Composer");
		return kFalse;
	}
	return kTrue;
}

// End, PtsText.cpp.
