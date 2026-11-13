//========================================================================================
//
//  A range of a paragraph's text as items, the glyphs it is set with.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <set>
#include <string>

// Interface includes:
#include "IAttrReport.h"
#include "ICompositionUtils.h"
#include "IComposeScanner.h"
#include "ICompositionStyle.h"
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
#include "FileUtils.h"
#include "OTFeature.h"
#include "Utils.h"
#include "PMRealGlyphPoint.h"
#include "TextAttrID.h"
#include "TextID.h"
#include "textiterator.h"

// Project includes:
#include "UtxFast.h"
#include "UtxLog.h"
#include "UtxShaper.h"
#include "UtxText.h"
#include "UtxUnicode.h"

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
			if (UtxLogVerbose())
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
					UtxLog("OpenType features: %s\n", named.empty() ? "none" : named.c_str());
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
	PMReal ManualKern(const UtxRun& run)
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

	/** The directional marks, embeddings, overrides and isolates. */
	bool16 IsDirectionalControl(uint32 character)
	{
		return character == 0x200E || character == 0x200F || (character >= 0x202A && character <= 0x202E) ||
			(character >= 0x2066 && character <= 0x2069);
	}

	/** Characters Untext sets with HarfBuzz (UtxText::ShapeWithHarfBuzz):
		Hebrew and Arabic, their presentation forms, and the directional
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
			IsDirectionalControl(character);
	}

	/** Characters set as an invisible space of no width. */
	bool16 IsInvisible(uint32 character)
	{
		return character == kTextChar_DiscretionaryHyphen ||
			character == kTextChar_ZeroSpaceBreak ||
			character == kTextChar_ZeroSpaceNoBreak ||
			character == 0x200C ||		// zero width non-joiner
			character == 0x200D ||		// zero width joiner
			IsDirectionalControl(character);
	}

	/** Characters only the World-Ready Composer sets: directional controls,
		and any letter or mark outside the Latin ranges IsSupportedCharacter
		has. */
	bool16 NeedsWorldReady(uint32 character)
	{
		return character >= 0x0300;
	}

	/** Characters Untext can set as one glyph each, without shaping. */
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
			return UtxCanShape();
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
bool16 UtxRun::GetShapeFont(UtxShapeRequest& request) const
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
		for (const std::string& face : UtxFacePostScriptNames(path))
		{
			faces += (faces.empty() ? "" : ", ") + face;
		}
		UtxLog("Shaping %s with HarfBuzz from %s (%d files; faces %s)\n", name.c_str(), path.empty() ? "no file" : path.c_str(),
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
PMReal UtxRun::GetGlyphWidth(Text::GlyphID glyph) const
{
	// Advances scale with the size, so a resized run is measured at its drawing style's.
	return fFontInstance->GetGlyphWidth(glyph) * fScale;
}

/*
*/
bool16 UtxRun::GetGlyphInk(Text::GlyphID glyph, double& left, double& right) const
{
	const PMRect bounds = fFontInstance->GetGlyphBBox(glyph);
	left = ::ToDouble(bounds.Left() * fScale);
	right = ::ToDouble(bounds.Right() * fScale);
	return right > left;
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
			item.joining = character >= 0x0600 && UtxIsLetter(character) && UtxIsJoiningScript(UtxScriptOf(character));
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
			if (character == kTextChar_CR || character == kTextChar_SoftCR || character == kTextChar_Tab ||
				character == kTextChar_RightAlignedTab)
			{
				// Set line ends as spaces, as InDesign does; tabs too, as wide
				// as their stops make them once a line is set (UtxSetTabs).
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
	this->MarkKashidas();
	return kTrue;
}

/*
*/
void UtxText::MarkKashidas()
{
	if (fSettings == nullptr || fSettings->kashidaWords.empty())
	{
		return;
	}
	// Item i is the paragraph's character base + i.
	const int base = static_cast<int>(fStart - fSettings->paragraphStart);
	const int count = this->Count();
	for (const UtxKashidaWord& word : fSettings->kashidaWords)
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
		UtxShapeRequest request;
		if (shaped != nullptr)
		{
			request = shaped->request;
			request.start = word.start;
			request.end = word.end;
		}
		std::map<int, UtxTatweelShape> typed;
		const auto typedAt = [&](int c) -> const UtxTatweelShape&
		{
			auto found = typed.find(c);
			if (found == typed.end())
			{
				UtxTatweelShape shape;
				if (!UtxShapeWithTatweel(request, c, shape))
				{
					shape = UtxTatweelShape();
				}
				found = typed.emplace(c, shape).first;
			}
			return found->second;
		};
		// Not inside a ligature, nor, shaped with HarfBuzz, where a tatweel
		// would change what the font made (a contextual form).
		const auto allowed = [&](int c)
		{
			const UtxItem& item = fItems[c - base];
			return !item.component && !item.IsInline() && (shaped == nullptr || typedAt(c).same);
		};
		const UtxKashidaPoint* chosen = nullptr;
		for (const UtxKashidaPoint& join : word.joins)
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
		const UtxKashidaPoint& best = word.joins.front();
		if (shaped == nullptr || chosen == &best)
		{
			continue;
		}
		const UtxTatweelShape& shape = typedAt(best.charIndex);
		if (!shape.tatweel || shape.same)
		{
			continue; // no tatweel in the font, or no ligature there to break
		}
		std::shared_ptr<UtxUnligated> unligated = std::make_shared<UtxUnligated>();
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
void UtxText::ShapeRun(IComposeScanner* composeScanner, const UtxTextServices& services, int32 first)
{
	const int32 count = this->Count();
	if (fSettings == nullptr || fSettings->scripts.empty() || fSettings->levels.levels.empty() || !UtxCanShape())
	{
		this->Shape(composeScanner, services, first, count);
		return;
	}
	// Split where the script or the level changes; Latin and text in no
	// script is shaped as before, the rest with HarfBuzz.
	const std::vector<UtxScriptRun>& scripts = fSettings->scripts;
	const std::vector<uint8_t>& levels = fSettings->levels.levels;
	const auto offset = [this](int32 i) { return static_cast<int>(fStart + i - fSettings->paragraphStart); };
	const auto scriptAt = [&scripts](int at) -> const std::string&
	{
		const auto run = std::upper_bound(scripts.begin(), scripts.end(), at,
										  [](int at, const UtxScriptRun& run) { return at < run.start; });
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
		const bool16 latin = script == "Latn" || script == "Zyyy";
		if (latin || !this->ShapeWithHarfBuzz(composeScanner, from, end, script, level % 2 == 1))
		{
			this->Shape(composeScanner, services, from, end);
		}
		from = end;
	}
}

/*
*/
bool16 UtxText::ShapeWithHarfBuzz(IComposeScanner* composeScanner, int32 first, int32 end, const std::string& script, bool rtl)
{
	const UtxRun& run = *fRuns[fItems[first].run];
	UtxShapeRequest request;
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
	const ClassID kerningMethod = GetKerningMethod(composeScanner, runStart, runEnd);
	if (kerningMethod == kPairKerningOffBoss)
	{
		request.features.push_back("kern=0");
	}
	std::vector<UtxShapedGlyph> glyphs;
	if (!UtxShape(request, glyphs))
	{
		return kFalse;
	}
	fShaped.push_back(Shaped{first, end, request});
	for (int32 i = first; i < end; i++)
	{
		fItems[i].glyphs.clear();
	}
	for (const UtxShapedGlyph& shaped : glyphs)
	{
		const int32 i = static_cast<int32>(fSettings->paragraphStart + shaped.cluster - fStart);
		if (i < first || i >= end)
		{
			continue;
		}
		UtxGlyph glyph = {static_cast<Text::GlyphID>(shaped.glyph), shaped.advance, shaped.dx, shaped.dy};
		fItems[i].glyphs.push_back(glyph);
	}
	for (int32 i = first; i < end; i++)
	{
		UtxItem& item = fItems[i];
		if (item.IsInline())
		{
			item.glyphs.clear();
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
		for (const UtxGlyph& glyph : item.glyphs)
		{
			item.width += glyph.advance;
		}
		if (UtxIsLineEnd(item.character))
		{
			item.width = run.GetSpaceWidth(); // as a space, as InDesign does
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
			if (!fItems[i].component && !UtxIsLineEnd(fItems[i].character) && !joined)
			{
				fItems[i].width += amount;
			}
		}
	}
	return kTrue;
}

/*
*/
void UtxText::Shape(IComposeScanner* composeScanner, const UtxTextServices& services,
					int32 first, int32 end)
{
	const int32 count = end - first;
	const UtxRun& run = *fRuns[fItems[first].run];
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

	// Manual kerning: the run's own kern after each of its characters, in
	// place of its kerning method's.
	const PMReal manualKern = ManualKern(run);
	if (manualKern != kAutoKernMagicNumber)
	{
		const PMReal amount = manualKern * run.GetPointSize();
		for (int32 i = first; i < end; i++)
		{
			if (!fItems[i].component && !UtxIsLineEnd(fItems[i].character))
			{
				fItems[i].width += amount;
			}
		}
		if (UtxLogVerbose())
		{
			UtxLog("Manual kerning at %d to %d: %.4f em, %.3f pt after each character\n", runStart, runEnd,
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
	if (before < 0 || first >= this->Count() || fItems[before].IsInline() || fItems[first].IsInline() ||
		!fItems[before].glyphs.empty() || !fItems[first].glyphs.empty())
	{
		return;
	}
	const UtxRun& run1 = *fRuns[fItems[before].run];
	const UtxRun& run2 = *fRuns[fItems[first].run];
	if (ManualKern(run1) != kAutoKernMagicNumber ||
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
			item.isTab = text.GetItem(i).character == kTextChar_Tab || text.GetItem(i).character == kTextChar_RightAlignedTab;
			item.tabToEnd = text.GetItem(i).character == kTextChar_RightAlignedTab;
			item.isBox = text.GetItem(i).IsInline() || item.isTab;
			item.character = static_cast<char32_t>(text.GetItem(i).character);
			item.charIndex = static_cast<int>(text.GetStart() + i - settings.paragraphStart);
			item.unit = ::ToDouble(text.GetRun(text.GetItem(i).run).GetSpaceWidth());
			item.size = ::ToDouble(text.GetRun(text.GetItem(i).run).GetPointSize());
			item.joining = text.GetItem(i).joining;
			const UtxItem& textItem = text.GetItem(i);
			item.kashida = textItem.kashida;
			item.kashidaFallback = textItem.kashidaFallback;
			item.ligatureKashida = textItem.unligated != nullptr;
			item.ligatureWidth = textItem.unligated != nullptr ? textItem.unligated->width : 0.0;
			items.push_back(item);
		}
		return items;
	}

	/** A span mirrored about axis: still from x0 to x1. */
	UtxSpan Mirrored(const UtxSpan& span, double axis)
	{
		UtxSpan mirrored;
		mirrored.x0 = axis - span.x1;
		mirrored.x1 = axis - span.x0;
		return mirrored;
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
bool16 UtxDashAt(const UtxText& text, int32 end)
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
	const UtxItem& next = text.GetItem(end);
	return !next.component && !text.GetItem(end - 1).component && UtxIsLetterOrNumber(text.GetItem(end - 2).character) &&
		   UtxIsLetterOrNumber(next.character);
}

/*
*/
bool16 UtxTabBreakAt(const UtxText& text, int32 end)
{
	if (end < 1 || end >= text.Count() || text.GetItem(end - 1).character != kTextChar_Tab)
	{
		return kFalse;
	}
	const uint32 next = text.GetItem(end).character;
	return !UtxIsTrailingSpace(next) && next != kTextChar_Tab;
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
	const UtxSpan physical = UtxSpanOf(x, width);
	if (settings.stack.empty())
	{
		return physical;
	}
	// A right-to-left paragraph's hooks see its lines mirrored (UtxEvaluateTile).
	const UtxSpan slot = settings.style.rtl ? Mirrored(physical, settings.MirrorAxis()) : physical;
	UtxLineContext ctx = UtxContextOf(settings, at, slot);
	ctx.startChar = static_cast<int>(text.GetStart() + from - settings.paragraphStart);
	const UtxSpan span = UtxLineSpan(settings.stack, slot, ItemsOf(text, from, text.Count(), settings), ctx);
	return settings.style.rtl ? Mirrored(span, settings.MirrorAxis()) : span;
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
	ctx.levels = settings.bidi ? &settings.levels : nullptr;
	return ctx;
}

/*
*/
UtxEvaluation UtxEvaluateTile(const UtxText& text, int32 from, int32 end, const UtxSpan& tileSpan,
							  bool16 isLastLine, const UtxParagraphSettings& settings, const UtxLineStart& at,
							  double baseline, std::vector<UtxLeadGlyph>* leadGlyphs, UtxFastLines* fast)
{
	const UtxTimer timer(kUtxTimeEvaluate);
	// A right-to-left paragraph is set in its parcel mirrored about its
	// middle, so every hook sees its lines start at the span's x0, as
	// engine.js does; UtxLineFitter mirrors the positions back.
	const UtxSpan span = settings.style.rtl ? Mirrored(tileSpan, settings.MirrorAxis()) : tileSpan;
	UtxLeadGlyph hyphen;
	const bool16 hyphenated = end > from && UtxHyphenAt(text, end, settings, &hyphen);
	std::vector<UtxSolverItem> tail;
	if (hyphenated)
	{
		UtxSolverItem item;
		item.width = hyphen.width;
		item.unit = ::ToDouble(text.GetRun(text.GetItem(end - 1).run).GetSpaceWidth());
		tail.push_back(item); // charIndex -1: no character, as engine.js's hyphen
	}
	UtxLineContext ctx = UtxContextOf(settings, at, span);
	ctx.startChar = static_cast<int>(text.GetStart() + from - settings.paragraphStart);
	ctx.isLastLine = isLastLine;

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
	else if (!isLastLine && UtxDashAt(text, end))
	{
		candidate.kind = UtxBreakCandidate::kDash;
	}
	else if (!isLastLine && UtxTabBreakAt(text, end))
	{
		candidate.kind = UtxBreakCandidate::kTab;
	}
	else
	{
		candidate.kind = isLastLine ? UtxBreakCandidate::kEnd : UtxBreakCandidate::kInside;
	}
	candidate.charIndex = static_cast<int>(text.GetStart() + end - settings.paragraphStart);
	candidate.end = candidate.charIndex; // one item per character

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
	// Measured from the paragraph's totals, if it can be, without a lead.
	UtxEvaluation measured;
	if (fast != nullptr && lead.empty() && !(defined.space > 0.0) &&
		fast->Measure(from, end, tail, ctx, candidate, baseline, measured))
	{
		return measured;
	}
	std::vector<UtxSolverItem> items = ItemsOf(text, from, end, settings);
	items.insert(items.end(), tail.begin(), tail.end());
	UtxSolverLine line = UtxMakeLine(items, span, settings.GetJustification(), lead, defined.space);
	line.baseline = baseline;
	return UtxEvaluateLine(settings.stack, line, ctx, &candidate);
}

/*
*/
std::unique_ptr<UtxFastLines> UtxFastLinesOf(const UtxText& text, const UtxParagraphSettings& settings)
{
	if (!UtxFastLines::Applies(settings.stack))
	{
		return nullptr;
	}
	const UtxTimer timer(kUtxTimeTotals);
	const UtxLineContext ctx = UtxContextOf(settings, UtxLineStart(), UtxSpan());
	return std::unique_ptr<UtxFastLines>(
		new UtxFastLines(settings.stack, ItemsOf(text, 0, text.Count(), settings), settings.GetJustification(), ctx));
}

/*
*/
bool16 UtxCanCompose(IComposeScanner* composeScanner, TextIndex start, TextIndex end, bool16 isVertical,
					 bool16* worldReady)
{
	const UtxTimer timer(kUtxTimeCanCompose);
	static bool logged = false;
	if (!logged)
	{
		logged = true;
		UtxLog("HarfBuzz from InDesign's WRServices: %s (logged once)\n",
			   UtxCanShape() ? "found; Arabic, Hebrew and right-to-left paragraphs are set by Untext" :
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
		UtxLog("Paragraph at %d is vertical: Adobe Paragraph Composer\n", start);
		return kFalse;
	}
	// Right to left needs HarfBuzz (plan-scripts.md, section 6).
	IDrawingStyle* drawingStyle = composeScanner->GetCompleteStyleAt(start);
	InterfacePtr<ICompositionStyle> compositionStyle(drawingStyle, UseDefaultIID());
	const bool16 rightToLeft = compositionStyle != nil && compositionStyle->GetParagraphDirection() == ICompositionStyle::kParagraphDirRTL;
	if (worldReady != nullptr)
	{
		*worldReady = rightToLeft; // which Adobe composer, if Untext doesn't set it
	}
	if (rightToLeft && !UtxCanShape())
	{
		UtxLog("Paragraph at %d is right to left: World-Ready Paragraph Composer\n", start);
		if (worldReady != nullptr)
		{
			*worldReady = kTrue;
		}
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
			if (worldReady != nullptr && IsShapedCharacter(character))
			{
				*worldReady = kTrue;
			}
			if (!IsSupportedCharacter(character))
			{
				const bool16 needsWorldReady = NeedsWorldReady(character);
				UtxLog("Paragraph at %d has U+%04X at %d: %s\n", start, character, index + i,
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
	return kTrue;
}

// End, UtxText.cpp.
