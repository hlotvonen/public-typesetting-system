//========================================================================================
//
//  PTS's composers: the single-line composer and the paragraph composer.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

// Interface includes:
#include "IBNDrawingStyle.h"
#include "ICompositionStyle.h"
#include "IComposeScanner.h"
#include "ICompositionUtils.h"
#include "IDrawingStyle.h"
#include "IHyphenationStyle.h"
#include "IWaxIterator.h"
#include "IItemStrand.h"
#include "IK2ServiceProvider.h"
#include "IK2ServiceRegistry.h"
#include "IParagraphComposer.h"
#include "ITextAdornmentData.h"
#include "ITextModel.h"
#include "IWaxCollection.h"
#include "IWaxGlyphs.h"
#include "IWaxGlyphsME.h"
#include "IWaxHitTest.h"
#include "IWaxLine.h"
#include "IWaxLineSubLog.h"
#include "IWaxRun.h"

// General includes:
#include "CPMUnknown.h"
#include "StringUtils.h"
#include "TCID.h"
#include "TEInputOutputMapping.h"
#include "TextChar.h"
#include "TextID.h"
#include "Utils.h"

// Project includes:
#include "PtsID.h"
#include "PtsLineBreaker.h"
#include "PtsLineFitter.h"
#include "PtsLog.h"
#include "PtsParagraphSettings.h"
#include "PtsReplay.h"
#include "PtsText.h"
#include "PtsUnicode.h"

namespace
{
	/** While ~/Library/Logs/PTS-adobe-probe exists, every paragraph goes to
		the Adobe Paragraph Composer, or the World-Ready one if it needs it, and
		what it does is logged: test T1's question of how it starts a paragraph
		mid-row, and test S1's of how it holds right-to-left lines (each
		rebuilt line's runs and glyphs).
	*/
	const char* kAdobeProbeFlag = "PTS-adobe-probe";

	/** While ~/Library/Logs/PTS-cursor-probe exists, the lines' runs read
		back (PtsLogWaxRuns) log where InDesign puts the cursor for each
		offset and the line's character-to-glyph log: test S2. Off with only
		PTS-verbose, as a click crashed InDesign once it was added. */
	const char* kCursorProbeFlag = "PTS-cursor-probe";

	/** While ~/Library/Logs/PTS-list-probe exists, each paragraph with
		bullets or numbering logs its list settings as it is composed, and
		each of its lines as it is rebuilt: tiles, runs and the adornments
		on them (InDesign draws the marker as one, kBNTextAdornmentBoss), and
		the line's bullet offset. Whichever composer sets it: PTS, or with
		PTS-adobe-probe too, Adobe's. For bullets and numbering in the
		plug-in (plan-parity.md 3.4). */
	const char* kListProbeFlag = "PTS-list-probe";

	/** While ~/Library/Logs/PTS-footnote-probe exists, each paragraph with a
		footnote reference, which goes to the Adobe composers, logs what they
		are given and do: as it is composed, the helper's owned items, each
		reference's footnote and number, and the parcel's growable bottom
		before and after; as each line holding a reference is rebuilt, its
		tiles, whether it says it has an owned item, and its runs, glyphs and
		adornments. For footnotes in PTS (plan-parity.md 2.1). */
	const char* kFootnoteProbeFlag = "PTS-footnote-probe";

	/** While ~/Library/Logs/PTS-break-probe exists, each paragraph logs its
		lines once composed, whichever composer set them (with
		PTS-adobe-probe, Adobe's): each line's text, whether it ends in a
		hyphen, its natural width (its characters' widths, kerned and
		tracked, at desired spacing, trailing spaces left out) and its
		tile's width; and the paragraph's hyphenation settings. To compare
		where PTS and Adobe's composers break the same paragraph. */
	const char* kBreakProbeFlag = "PTS-break-probe";


	/** Logs a wax line's position, tiles and text spans. */
	void LogWaxLine(const char* label, const IWaxLine* waxLine, TextIndex paragraphStart, TextIndex paragraphEnd)
	{
		if (waxLine == nil)
		{
			PtsLog("%s: none\n", label);
			return;
		}
		PtsLog("%s: text %d + %d, paragraph [%d, %d), y %.2f, height %.2f, %d tiles:",
			   label, waxLine->TextOrigin(), waxLine->GetTextSpan(), paragraphStart, paragraphEnd,
			   ::ToDouble(waxLine->GetYPosition()), ::ToDouble(waxLine->GetLineHeight()), waxLine->GetNumberOfTiles());
		for (int32 i = 0; i < waxLine->GetNumberOfTiles(); i++)
		{
			PtsLog(" [x %.2f, width %.2f, span %d]", ::ToDouble(waxLine->GetXPosition(i)),
				   ::ToDouble(waxLine->GetTargetWidth(i)), waxLine->GetTextSpanInTile(i));
		}
		PtsLog("\n");
	}

	/** Appends printf-style text to out. */
	void Append(std::string& out, const char* format, ...)
	{
		char buffer[256];
		va_list arguments;
		va_start(arguments, format);
		const int length = std::vsnprintf(buffer, sizeof(buffer), format, arguments);
		va_end(arguments);
		if (length > 0)
		{
			out.append(buffer, std::min(static_cast<size_t>(length), sizeof(buffer) - 1));
		}
	}

	/** Appends a wax run's adornments, by class, drawing pass and data
		class. */
	void AppendAdornments(const IWaxRun* run, std::string& out)
	{
		int32 count = 0;
		const ClassID* ids = nil;
		const Text::DrawPriority* priorities = nil;
		const ITextAdornmentData** data = nil;
		run->GetAdornments(&count, &ids, &priorities, &data);
		for (int32 a = 0; a < count; a++)
		{
			const ClassID dataClass = data != nil && data[a] != nil ? ::GetClass(data[a]) : kInvalidClass;
			Append(out, "    adornment class 0x%X%s, pass %d, data class 0x%X\n", ids != nil ? ids[a].Get() : 0,
				   ids != nil && ids[a] == kBNTextAdornmentBoss ? " (bullets and numbering)" : "",
				   priorities != nil ? static_cast<int32>(priorities[a].GetPass()) : -1, dataClass.Get());
		}
	}

	/** The list settings of the paragraph at paragraphStart, if it has
		bullets or numbering: logged with label when log is kTrue.
		@return kTrue if it has them. */
	bool16 ListParagraph(IComposeScanner* composeScanner, TextIndex paragraphStart, const char* label, bool16 log)
	{
		if (composeScanner == nil)
		{
			return kFalse;
		}
		IDrawingStyle* drawingStyle = composeScanner->GetCompleteStyleAt(paragraphStart); // not ours to release
		InterfacePtr<IBNDrawingStyle> list(drawingStyle, UseDefaultIID());
		if (list == nil || !list->IsBulletOrNumberingApplied())
		{
			return kFalse;
		}
		if (log)
		{
			InterfacePtr<ICompositionStyle> composition(drawingStyle, UseDefaultIID());
			const int32 type = list->GetListType();
			PtsLog("List probe, %s: paragraph at %d, %s list; bullet type %d, value U+%04X, alignment %d; "
				   "numbering style 0x%X, separator U+%04X, starts at %d, alignment %d; indents left %.2f, first line %.2f\n",
				   label, paragraphStart, type == ITextAttrListType::kBulletedList ? "bulleted" :
				   type == ITextAttrListType::kNumberedList ? "numbered" : "no",
				   static_cast<int32>(list->GetBulletCharacterType()), list->GetBulletCharacterValue(),
				   static_cast<int32>(list->GetBulletAlignment()), list->GetNumberingStyle().Get(),
				   list->GetNumberingSeparator(), list->GetNumberStartAt(), static_cast<int32>(list->GetNumberingAlignment()),
				   composition != nil ? ::ToDouble(composition->IndentLeftBody()) : -1.0,
				   composition != nil ? ::ToDouble(composition->IndentLeftFirst()) : -1.0);
		}
		return kTrue;
	}

	/** Logs a list paragraph's wax line as rebuilt: its bullet offset, each
		run's class, text, x and width, and the adornments on each run, by
		class, drawing pass and data class (the marker's is
		kBNTextAdornmentBoss). */
	void LogListLine(const IWaxLine* waxLine)
	{
		if (waxLine == nil)
		{
			return;
		}
		std::string out;
		Append(out, "  Bullet offset %.2f\n", ::ToDouble(waxLine->GetBulletNumberOffset()));
		InterfacePtr<IWaxCollection> collection(waxLine, UseDefaultIID());
		for (int32 r = 0; collection != nil && r < collection->Count(); r++)
		{
			InterfacePtr<IWaxRun> run(collection->QueryRun(r));
			if (run == nil)
			{
				continue;
			}
			Append(out, "  Run %d: class 0x%X, text %d + %d, x %.2f, width %.2f\n", r, ::GetClass(run).Get(), run->TextOrigin(),
				   run->GetCharCount(), ::ToDouble(run->GetXPosition()), ::ToDouble(run->GetWidth()));
			AppendAdornments(run, out);
		}
		PtsLog("%s", out.c_str());
	}

	/** The footnote and endnote references (kTextChar_FootnoteMarker,
		kTextChar_EndnoteMarker) in [start, end),
		by text index. */
	std::vector<TextIndex> FootnotesIn(IComposeScanner* composeScanner, TextIndex start, TextIndex end)
	{
		std::vector<TextIndex> at;
		TextIndex index = start;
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
				const uint32 character = UTF32TextChar(iter[i]).GetValue();
				if (character == kTextChar_FootnoteMarker || character == kTextChar_EndnoteMarker)
				{
					at.push_back(index + i);
				}
			}
			index += length;
		}
		return at;
	}

	/** Appends each footnote reference's text index, its kFootnoteReferenceBoss
		in the owned item strand, and its number as InDesign calculates it
		(ICompositionUtils::GetCalculatedTextString). */
	void AppendFootnotes(IComposeScanner* composeScanner, const std::vector<TextIndex>& at, std::string& out)
	{
		InterfacePtr<ITextModel> textModel(composeScanner, UseDefaultIID());
		InterfacePtr<IItemStrand> strand(textModel != nil ?
			static_cast<IItemStrand*>(textModel->QueryStrand(kOwnedItemStrandBoss, IItemStrand::kDefaultIID)) : nil);
		for (const TextIndex index : at)
		{
			const UID footnote = strand != nil ? strand->GetOwnedUID(index, kFootnoteReferenceBoss) : kInvalidUID;
			const UID endnote = strand != nil && footnote == kInvalidUID ? strand->GetOwnedUID(index, kEndnoteAnchorBoss) : kInvalidUID;
			const bool16 isEndnote = endnote != kInvalidUID;
			WideString number;
			std::string utf8;
			const ErrorCode error = textModel != nil ?
				Utils<ICompositionUtils>()->GetCalculatedTextString(textModel, index,
																	UTF32TextChar(isEndnote ? kTextChar_EndnoteMarker : kTextChar_FootnoteMarker),
																	composeScanner->GetCompleteStyleAt(index), &number) : kFailure;
			StringUtils::ConvertWideStringToUTF8(number, utf8);
			Append(out, " [at %d, %s UID %d, number \"%s\"%s]", index, isEndnote ? "endnote" : "footnote",
				   (isEndnote ? endnote : footnote).Get(), utf8.c_str(), error == kSuccess ? "" : " (failed)");
		}
	}
}

namespace
{
	/** Appends a character as UTF-8. */
	void AppendUtf8(std::string& out, uint32 c)
	{
		if (c < 0x80)
		{
			out += static_cast<char>(c);
		}
		else if (c < 0x800)
		{
			out += static_cast<char>(0xC0 | (c >> 6));
			out += static_cast<char>(0x80 | (c & 0x3F));
		}
		else if (c < 0x10000)
		{
			out += static_cast<char>(0xE0 | (c >> 12));
			out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
			out += static_cast<char>(0x80 | (c & 0x3F));
		}
		else
		{
			out += static_cast<char>(0xF0 | (c >> 18));
			out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
			out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
			out += static_cast<char>(0x80 | (c & 0x3F));
		}
	}

	/** The characters from start to end. */
	std::vector<uint32> CharactersOf(IComposeScanner* composeScanner, TextIndex start, TextIndex end)
	{
		std::vector<uint32> characters;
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
				characters.push_back(UTF32TextChar(iter[i]).GetValue());
			}
			index += length;
		}
		return characters;
	}

	/** PTS-break-probe: a paragraph's lines, as set (kBreakProbeFlag). */
	void LogBreaks(IComposeScanner* composeScanner, const PtsTextServices& services, TextIndex paragraphStart,
				   TextIndex paragraphEnd, const char* by)
	{
		const std::vector<uint32> text = CharactersOf(composeScanner, paragraphStart, paragraphEnd + 1);
		const auto at = [&text, paragraphStart](TextIndex index) -> uint32
		{
			const TextIndex k = index - paragraphStart;
			return k >= 0 && k < static_cast<TextIndex>(text.size()) ? text[k] : 0;
		};
		std::string out;
		Append(out, "Break probe, %s: paragraph [%d, %d)", by, paragraphStart, paragraphEnd);
		IDrawingStyle* style = composeScanner->GetCompleteStyleAt(paragraphStart);
		InterfacePtr<IHyphenationStyle> hyphenation(style, UseDefaultIID());
		if (hyphenation != nil)
		{
			Append(out, ", hyphenation method %d, words %d+, %d before, %d after, limit %d, zone %.2f, factor %.4f, capitalized %d, last word %d",
				   static_cast<int>(hyphenation->GetHyphenationMethod()), hyphenation->ShortestWord(), hyphenation->MinCharsBefore(),
				   hyphenation->MinCharsAfter(), hyphenation->GetLadderLimit(), ::ToDouble(hyphenation->HyphenationZone()),
				   hyphenation->GetHyphenationPenaltyFactor(), hyphenation->HyphenateCapitalized(),
				   !hyphenation->PreventLastWordHyphen());
		}
		InterfacePtr<ICompositionStyle> composition(style, UseDefaultIID());
		if (composition != nil)
		{
			Append(out, ", indents %.2f %.2f first %.2f", ::ToDouble(composition->IndentLeftBody()),
				   ::ToDouble(composition->IndentRightBody()), ::ToDouble(composition->IndentLeftFirst()));
		}
		out += "\n";
		std::unique_ptr<const IWaxIterator> iterator(PtsNewWaxIterator(composeScanner));
		int lines = 0;
		TextIndex reached = paragraphStart;
		std::vector<int32> ends;
		std::vector<double> columns; // each line's width, which differs where the paragraph goes on in another frame
		for (const IWaxLine* waxLine = iterator != nullptr ? iterator->GetFirstWaxLine(paragraphStart) : nil;
			 waxLine != nil && waxLine->TextOrigin() < paragraphEnd; waxLine = iterator->GetNextWaxLine())
		{
			const TextIndex origin = waxLine->TextOrigin();
			const int32 span = waxLine->GetTextSpan();
			reached = origin + span;
			ends.push_back(static_cast<int32>(reached - paragraphStart));
			PMReal width = 0.0;
			for (int32 i = 0; i < waxLine->GetNumberOfTiles(); i++)
			{
				width += waxLine->GetTargetWidth(i);
			}
			columns.push_back(::ToDouble(width));
			// Natural width, as PTS measures the text.
			PtsText line;
			PMReal natural = 0.0;
			if (line.Read(composeScanner, services, origin, origin + span, -1.0))
			{
				PMReal sum = 0.0;
				for (int32 k = 0; k < line.Count(); k++)
				{
					sum += line.GetItem(k).width;
					if (!PtsIsTrailingSpace(line.GetItem(k).character))
					{
						natural = sum;
					}
				}
			}
			const uint32 last = at(origin + span - 1);
			const uint32 next = at(origin + span);
			const bool hyphen = PtsIsLetter(static_cast<char32_t>(last)) && PtsIsLetter(static_cast<char32_t>(next));
			Append(out, "  %d: %.2f of %.2f, \"", ++lines, ::ToDouble(natural), ::ToDouble(width));
			for (TextIndex index = origin; index < origin + span; index++)
			{
				const uint32 c = at(index);
				if (c != kTextChar_CR)
				{
					AppendUtf8(out, c == kTextChar_SoftCR ? 0x21B5 : c);
				}
			}
			out += hyphen ? "-\"\n" : "\"\n";
		}
		if (reached < paragraphEnd)
		{
			// The single-line composer, a line at a time: logged once it's all there.
			if (PtsLogVerbose())
			{
				PtsLog("Break probe, %s: paragraph [%d, %d): its lines reach %d so far\n", by, paragraphStart, paragraphEnd, reached);
			}
			return;
		}
		PtsLog("%s", out.c_str());

		// The paragraph as data, to set it again outside InDesign
		// (tests/break-probe.mjs): its text, each character's width as PTS
		// measures it, the hyphenation points (the index after each) with the
		// hyphen's width there, the column's width, the font size, where
		// the lines end and each line's width.
		PtsParagraphSettings settings;
		PtsText all;
		if (!PtsGetParagraphSettings(composeScanner, services, paragraphStart, paragraphStart, paragraphEnd, PtsFrame(), settings) ||
			!all.Read(composeScanner, services, paragraphStart, paragraphEnd, -1.0, &settings))
		{
			PtsLog("Break probe data: none, the paragraph couldn't be read\n");
			return;
		}
		std::string data;
		Append(data, "Break probe data: {\"by\":\"%s\",\"start\":%d,\"column\":%.3f,\"text\":\"", by, paragraphStart,
			   ::ToDouble(iterator != nullptr && iterator->GetFirstWaxLine(paragraphStart) != nil ?
						  iterator->GetFirstWaxLine(paragraphStart)->GetTargetWidth(0) : PMReal(0.0)));
		for (TextIndex index = paragraphStart; index < paragraphEnd; index++)
		{
			const uint32 c = at(index);
			if (c == '"' || c == '\\')
			{
				data += '\\';
				data += static_cast<char>(c);
			}
			else if (c < 0x20)
			{
				Append(data, "\\u%04x", c);
			}
			else
			{
				AppendUtf8(data, c);
			}
		}
		data += "\",\"widths\":[";
		for (int32 k = 0; k < all.Count(); k++)
		{
			Append(data, k == 0 ? "%.3f" : ",%.3f", ::ToDouble(all.GetItem(k).width));
		}
		data += "],\"hyphens\":[";
		for (size_t n = 0; n < settings.hyphens.size(); n++)
		{
			PtsLeadGlyph hyphen;
			PtsHyphenAt(all, settings.hyphens[n], settings, &hyphen);
			Append(data, n == 0 ? "[%d,%.3f]" : ",[%d,%.3f]", settings.hyphens[n], hyphen.width);
		}
		Append(data, "],\"size\":%.3f,\"zone\":%.3f,\"limit\":%d,\"penalty\":%.3f,\"lines\":[", settings.style.fontSize,
			   settings.hyphenation.zone, settings.hyphenation.limit, settings.hyphenation.penalty);
		for (size_t n = 0; n < ends.size(); n++)
		{
			Append(data, n == 0 ? "%d" : ",%d", ends[n]);
		}
		data += "],\"columns\":[";
		for (size_t n = 0; n < columns.size(); n++)
		{
			Append(data, n == 0 ? "%.3f" : ",%.3f", columns[n]);
		}
		data += "]}\n";
		PtsLog("%s", data.c_str());
	}

	/** Appends where InDesign puts the cursor for each offset in a wax run
		or line (IWaxHitTest::GetLocationOf), x only: test S2. */
	void AppendCaretXs(const IPMUnknown* wax, int32 count, std::string& out)
	{
		InterfacePtr<IWaxHitTest> hitTest(wax, UseDefaultIID());
		if (hitTest == nil)
		{
			out += " (no IWaxHitTest)";
			return;
		}
		for (int32 k = 0; k <= count; k++)
		{
			PMPoint point;
			if (hitTest->GetLocationOf(k, &point, 0))
			{
				Append(out, " %d@%.2f", k, ::ToDouble(point.X()));
			}
			else
			{
				Append(out, " %d@-", k);
			}
		}
	}

	/** Appends the line's character-to-glyph log, as the World-Ready
		Composer leaves it (IWaxLineSubLog), and where the cursor goes for each
		of its offsets. Only TEInputOutputMapping's calls that every kind of
		log has. */
	void LogLineLog(const IWaxLine* waxLine, std::string& out)
	{
		Append(out, "  Line text %d + %d, HarfBuzz %d, cursor x:", waxLine->TextOrigin(), waxLine->GetTextSpan(),
			   waxLine->IsHarfBuzzParagraphShapingEngine() ? 1 : 0);
		AppendCaretXs(waxLine, waxLine->GetTextSpan(), out);
		out += "\n";
		InterfacePtr<IWaxLineSubLog> subLog(waxLine, UseDefaultIID());
		if (subLog == nil)
		{
			out += "  No IWaxLineSubLog\n";
			return;
		}
		TEInputOutputMapping& log = subLog->GetLog();
		Append(out, "  Line log: reversed order %d, type %d, %d in, %d out, %d subs, %d UTF mappings\n",
			   subLog->GetReversedOrder(), log.GetMappingType(), log.GetInputCount(), log.GetOutputCount(),
			   log.GetSubsSize(), log.UTFMappingSize());
		out += "    char > glyph (inner, reversed), cluster:";
		for (int32 c = 0; c < log.GetInputCount(); c++)
		{
			int32 inner = 0;
			int32 glyph = -1;
			bool16 reversed = kFalse;
			log.InputToOutput(c, inner, glyph, reversed);
			int32 clusterStart = -1;
			unsigned char clusterCount = 0;
			log.GetCluster(c, clusterStart, clusterCount);
			Append(out, " %d>%d (%d, %d) %d+%d", c, glyph, inner, reversed, clusterStart, clusterCount);
		}
		out += "\n    glyph > char (inner):";
		for (int32 g = 0; g < log.GetOutputCount(); g++)
		{
			int32 inner = 0;
			int32 c = -1;
			log.OutputToInput(g, inner, c);
			Append(out, " %d>%d (%d)", g, c, inner);
		}
		out += "\n    subs:";
		for (int32 n = 0; n < std::min<int32>(log.GetSubsSize(), 400); n++)
		{
			Append(out, " %u", static_cast<unsigned>(log.GetSubs(n)));
		}
		out += "\n";
	}
}

/* Written in one go: the log file is opened for each PtsLog call.
*/
void PtsLogWaxRuns(const IWaxLine* waxLine)
{
	InterfacePtr<IWaxCollection> collection(waxLine, UseDefaultIID());
	if (collection == nil)
	{
		return;
	}
	const bool16 cursorProbe = PtsLogFlag(kCursorProbeFlag);
	std::string out;
	for (int32 r = 0; r < collection->Count(); r++)
	{
		InterfacePtr<IWaxRun> run(collection->QueryRun(r));
		if (run == nil)
		{
			continue;
		}
		InterfacePtr<IWaxGlyphs> glyphs(run, UseDefaultIID());
		InterfacePtr<IWaxGlyphsME> me(run, UseDefaultIID());
		Append(out, "  Run %d: class 0x%X, text %d + %d, x %.2f, y %.2f, width %.2f, %d glyphs%s%s\n", r,
			   ::GetClass(run).Get(), run->TextOrigin(), run->GetCharCount(), ::ToDouble(run->GetXPosition()),
			   ::ToDouble(run->GetYPosition()), ::ToDouble(run->GetWidth()), glyphs != nil ? glyphs->GetGlyphCount() : -1,
			   glyphs != nil && glyphs->IsMapped() ? ", mapped" : "", me != nil ? ", ME" : "");
		AppendAdornments(run, out);
		if (cursorProbe)
		{
			out += "    cursor x:";
			AppendCaretXs(run, run->GetCharCount(), out);
			out += "\n";
		}
		if (glyphs == nil)
		{
			continue;
		}
		out += "    glyphs:";
		for (int32 g = 0; g < glyphs->GetGlyphCount(); g++)
		{
			Append(out, " %d/%.2f", glyphs->GetGlyphAt(g), ::ToDouble(glyphs->GetWidthAt(g)));
			if (glyphs->GetXOffsetAt(g) != 0.0f)
			{
				Append(out, "@%.2f", glyphs->GetXOffsetAt(g));
			}
		}
		out += "\n    chars to glyphs:";
		for (int32 c = 0; c < glyphs->GetCharCount(); c++)
		{
			int32 rangeStart = -1;
			int32 rangeLength = 0;
			glyphs->MapCharsToGlyphs(c, 1, &rangeStart, &rangeLength);
			Append(out, " %d>%d+%d", c, rangeStart, rangeLength);
		}
		out += "\n";
		if (me == nil)
		{
			continue;
		}
		out += "    ME offsets (x, y, left):";
		for (int32 g = 0; g < glyphs->GetGlyphCount(); g++)
		{
			Append(out, " (%.2f, %.2f, %.2f)", me->GetXOffsetAt(g), me->GetYOffsetAt(g), me->GetLeftOffsetAt(g));
		}
		Append(out, "\n    ME line offsets: glyph %d, text %d, tab leader %d\n", me->GetLineGlyphOffset(),
			   me->GetLineTextOffset(), me->GetIsTabLeaderRun());
	}
	if (cursorProbe)
	{
		LogLineLog(waxLine, out);
	}
	PtsLog("%s", out.c_str());
}

/** A PTS composer, an IParagraphComposer. Lines are broken by
	PtsLineBreaker, one at a time or a paragraph at once, and their glyph
	runs made by PtsLineFitter.

	A paragraph PTS can't set yet (see PtsCanCompose) goes to the Adobe
	Paragraph Composer (kParagraphComposerBoss), or the Adobe World-Ready
	Paragraph Composer (kOptycaParagraphComposerBoss) if it is right to left
	or in another script, and so does a line PTS fails to compose or rebuild.

	@see IParagraphComposer
	@see PtsLineBreaker
	@see PtsLineFitter
*/
class PtsComposer : public CPMUnknown<IParagraphComposer>
{
public:
	/**	Constructor.
		@param boss interface ptr from boss object on which this interface is aggregated.
		@param paragraph IN kTrue for the paragraph composer, kFalse for the single-line composer.
	*/
	PtsComposer(IPMUnknown* boss, bool16 paragraph) : CPMUnknown<IParagraphComposer>(boss), fParagraph(paragraph)
	{
	}

	/** Build IWaxLines using the specified helper.
		@param helper IN provides information to drive recomposition
		@return kTrue if the composer applied at least one line into the helper,
			kFalse otherwise.
	*/
	virtual bool16 Recompose(IParagraphComposer::RecomposeHelper* helper);

	/** Regenerate composed text data from the minimal data stored on disk.
		@param helper IN provides information to drive the rebuild.
		@return kTrue if the composer rebuilt the line, kFalse otherwise.
	*/
	virtual bool16 RebuildLineToFit(IParagraphComposer::RebuildHelper* helper);

	/** Regenerate composed text data with overrides.
		@param helper IN provides information to drive the rebuild.
		@param overrides IN attribute overrides to apply.
		@param clearOverrides IN kTrue if overrides need to be cleared and not applied.
		@return kTrue if the composer rebuilt the line, kFalse otherwise.
	*/
	virtual bool16 RebuildLineWithOverrides(IParagraphComposer::RebuildHelper* helper, const AttributeBossList* overrides, bool16 clearOverrides = kFalse);

private:
	/** @return the Adobe Paragraph Composer, or with worldReady the Adobe
		World-Ready Paragraph Composer (caller releases), or nil if it cannot be found.
	*/
	IParagraphComposer* QueryAdobeParagraphComposer(bool16 worldReady = kFalse) const;

	const bool16 fParagraph;
};

/** The Public Single-line Composer. */
class PtsSingleLineComposer : public PtsComposer
{
public:
	PtsSingleLineComposer(IPMUnknown* boss) : PtsComposer(boss, kFalse)
	{
	}
};

/** The Public Paragraph Composer. */
class PtsParagraphComposer : public PtsComposer
{
public:
	PtsParagraphComposer(IPMUnknown* boss) : PtsComposer(boss, kTrue)
	{
	}
};

/* CREATE_PMINTERFACE
 Binds the C++ implementation class onto its
 ImplementationID making the C++ code callable by the
 application.
*/
CREATE_PMINTERFACE(PtsSingleLineComposer, kPtsSingleLineComposerImpl)
CREATE_PMINTERFACE(PtsParagraphComposer, kPtsParagraphComposerImpl)

/*
*/
bool16 PtsComposer::Recompose(IParagraphComposer::RecomposeHelper* helper)
{
	const PtsTimer timer(kPtsTimeRecompose);
	bool16 result = kFalse;
	std::vector<TextIndex> footnotes; // PTS-footnote-probe's
	ParcelKey footnoteKey;
	TextIndex breakStart = 0; // PTS-break-probe's
	TextIndex breakEnd = 0;
	const char* by = "";
	do
	{
		if (helper == nil)
		{
			ASSERT(helper);
			break;
		}

		const bool16 probe = PtsLogFlag(kAdobeProbeFlag);
		breakStart = helper->GetParagraphStart();
		breakEnd = breakStart + helper->GetParagraphSpan();
		by = probe ? "Adobe" : fParagraph ? "PTS paragraph" : "PTS single-line";
		bool16 worldReady = kFalse;
		const bool16 canCompose = PtsCanCompose(helper->GetComposeScanner(), helper->GetParagraphStart(), helper->GetParagraphStart() + helper->GetParagraphSpan(),
												helper->GetIsVertical(), &worldReady);
		if (PtsLogFlag(kListProbeFlag))
		{
			ListParagraph(helper->GetComposeScanner(), helper->GetParagraphStart(),
						  !probe && canCompose ? "Recompose by PTS" : "Recompose by Adobe", kTrue);
		}
		// A paragraph with footnote references (PTS-footnote-probe): logged
		// before it is composed, and after (below the loop).
		if (PtsLogFlag(kFootnoteProbeFlag))
		{
			footnotes = FootnotesIn(helper->GetComposeScanner(), helper->GetParagraphStart(),
									helper->GetParagraphStart() + helper->GetParagraphSpan());
			footnoteKey = helper->GetStartingParcelKey();
		}
		if (!footnotes.empty())
		{
			std::string out;
			Append(out, "Footnote probe, Recompose by %s: paragraph [%d, %d), from %d at y %.2f, parcel growable bottom %.2f; owned items:",
				   !probe && canCompose ? "PTS" : worldReady ? "World-Ready" : "Adobe", helper->GetParagraphStart(),
				   helper->GetParagraphStart() + helper->GetParagraphSpan(), helper->GetStartingTextIndex(),
				   ::ToDouble(helper->GetStartingYPosition()), ::ToDouble(helper->GetParcelGrowableContentBottom(footnoteKey)));
			for (OwnedItemDataList::const_iterator item = helper->GetOwnedItemBeginIter(); item != helper->GetOwnedItemEndIter(); ++item)
			{
				Append(out, " [at %d, UID %d, class 0x%X]", item->fAt, item->fUID.Get(), item->fClassID.Get());
			}
			out += "; references:";
			AppendFootnotes(helper->GetComposeScanner(), footnotes, out);
			PtsLog("%s\n", out.c_str());
		}
		if (!canCompose && !probe)
		{
			by = worldReady ? "World-Ready" : "Adobe";
		}
		if (!probe && canCompose)
		{
			PtsLineBreaker lineBreaker;
			const TextIndex start = helper->GetStartingTextIndex();
			if (fParagraph)
			{
				result = lineBreaker.RecomposeParagraph(helper);
				if (result || helper->GetStartingTextIndex() != start)
				{
					break; // composed, or backed up to the paragraph's start
				}
			}
			else
			{
				result = lineBreaker.Recompose(helper);
				if (result)
				{
					break;
				}
			}
			PtsLog("Recompose at %d failed: Adobe Paragraph Composer\n", start);
			by = "Adobe, PTS having failed";
		}

		InterfacePtr<IParagraphComposer> adobeComposer(this->QueryAdobeParagraphComposer(worldReady));
		if (adobeComposer == nil)
		{
			break;
		}

		// The helper's paragraph has moved on by the time the call returns.
		const TextIndex start = helper->GetStartingTextIndex();
		const PMReal startY = helper->GetStartingYPosition();
		const TextIndex paragraphStart = helper->GetParagraphStart();
		const TextIndex paragraphEnd = paragraphStart + helper->GetParagraphSpan();
		if (probe)
		{
			LogWaxLine("Probe Recompose, previous line", helper->GetPreviousWaxLine(), paragraphStart, paragraphEnd);
		}
		result = adobeComposer->Recompose(helper);
		if (probe)
		{
			PtsLog("Probe Recompose (%s): from %d at y %.2f, paragraph [%d, %d): result %d\n",
				   worldReady ? "World-Ready" : "Adobe", start, ::ToDouble(startY), paragraphStart, paragraphEnd, result);
		}

	} while (false);
	// The paragraph's lines once it's all composed (PTS-break-probe).
	if (result && helper != nil && breakEnd > breakStart && PtsLogFlag(kBreakProbeFlag))
	{
		LogBreaks(helper->GetComposeScanner(), PtsServicesOf(helper), breakStart, breakEnd, by);
	}
	if (!footnotes.empty())
	{
		PtsLog("Footnote probe, Recompose done: result %d, now at %d, y %.2f, first parcel's growable bottom %.2f\n", result,
			   helper->GetStartingTextIndex(), ::ToDouble(helper->GetStartingYPosition()),
			   ::ToDouble(helper->GetParcelGrowableContentBottom(footnoteKey)));
	}
	return result;
}

/*
*/
bool16 PtsComposer::RebuildLineToFit(IParagraphComposer::RebuildHelper* helper)
{
	const PtsTimer timer(kPtsTimeRebuild);
	bool16 result = kFalse;
	do
	{
		if (helper == nil)
		{
			ASSERT(helper);
			break;
		}

		const bool16 probe = PtsLogFlag(kAdobeProbeFlag);
		if (probe)
		{
			LogWaxLine("Probe RebuildLineToFit", helper->GetWaxLine(), helper->GetParagraphStart(),
					   helper->GetParagraphStart() + helper->GetParagraphSpan());
		}
		bool16 worldReady = kFalse;
		const bool16 canCompose = PtsCanCompose(helper->GetComposeScanner(), helper->GetParagraphStart(), helper->GetParagraphStart() + helper->GetParagraphSpan(),
												helper->GetIsVertical(), &worldReady);
		// A list paragraph's line, logged once rebuilt (PTS-list-probe).
		const bool16 listProbe = PtsLogFlag(kListProbeFlag) &&
								 ListParagraph(helper->GetComposeScanner(), helper->GetParagraphStart(), "", kFalse);
		const auto logList = [&](const char* by)
		{
			if (listProbe && result)
			{
				LogWaxLine(by, helper->GetWaxLine(), helper->GetParagraphStart(),
						   helper->GetParagraphStart() + helper->GetParagraphSpan());
				LogListLine(helper->GetWaxLine());
			}
		};
		// A line holding a footnote reference, logged once rebuilt (PTS-footnote-probe).
		const IWaxLine* line = helper->GetWaxLine();
		const std::vector<TextIndex> footnotes = PtsLogFlag(kFootnoteProbeFlag) && line != nil ?
			FootnotesIn(helper->GetComposeScanner(), line->TextOrigin(), line->TextOrigin() + line->GetTextSpan()) : std::vector<TextIndex>();
		const auto logFootnotes = [&](const char* by)
		{
			if (footnotes.empty() || !result)
			{
				return;
			}
			const IWaxLine* rebuilt = helper->GetWaxLine();
			LogWaxLine(by, rebuilt, helper->GetParagraphStart(), helper->GetParagraphStart() + helper->GetParagraphSpan());
			std::string out;
			Append(out, "  Has owned item %d, runs invalidated %d; references:", rebuilt->GetHasOwnedItem(),
				   rebuilt->GetRunsWereInvalidated());
			AppendFootnotes(helper->GetComposeScanner(), footnotes, out);
			PtsLog("%s\n", out.c_str());
			PtsLogWaxRuns(rebuilt);
		};
		if (!probe && canCompose)
		{
			PtsLineFitter lineFitter;
			result = lineFitter.RebuildLineToFit(helper);
			if (result)
			{
				logList("List probe, line rebuilt by PTS");
				logFootnotes("Footnote probe, line rebuilt by PTS");
				break;
			}
			PtsLog("RebuildLineToFit at %d failed: Adobe Paragraph Composer\n", helper->GetTextIndex());
		}

		InterfacePtr<IParagraphComposer> adobeComposer(this->QueryAdobeParagraphComposer(worldReady));
		if (adobeComposer == nil)
		{
			break;
		}

		result = adobeComposer->RebuildLineToFit(helper);
		logList("List probe, line rebuilt by Adobe");
		logFootnotes(worldReady ? "Footnote probe, line rebuilt by World-Ready" : "Footnote probe, line rebuilt by Adobe");
		if (probe && result && worldReady)
		{
			PtsLogWaxRuns(helper->GetWaxLine()); // only for test S1's paragraphs
		}

	} while (false);
	return result;
}

/*
*/
bool16 PtsComposer::RebuildLineWithOverrides(IParagraphComposer::RebuildHelper* helper, const AttributeBossList* overrides, bool16 clearOverrides)
{
	bool16 result = kFalse;
	do
	{
		if (helper == nil)
		{
			ASSERT(helper);
			break;
		}

		bool16 worldReady = kFalse;
		if (!PtsLogFlag(kAdobeProbeFlag) && PtsCanCompose(helper->GetComposeScanner(), helper->GetParagraphStart(), helper->GetParagraphStart() + helper->GetParagraphSpan(),
														  helper->GetIsVertical(), &worldReady))
		{
			// Not supported for PTS's own lines yet. The interface allows
			// returning kFalse and doing nothing.
			break;
		}

		InterfacePtr<IParagraphComposer> adobeComposer(this->QueryAdobeParagraphComposer(worldReady));
		if (adobeComposer == nil)
		{
			break;
		}

		result = adobeComposer->RebuildLineWithOverrides(helper, overrides, clearOverrides);

	} while (false);
	return result;
}

/*
*/
IParagraphComposer* PtsComposer::QueryAdobeParagraphComposer(bool16 worldReady) const
{
	InterfacePtr<IK2ServiceRegistry> registry(GetExecutionContextSession(), UseDefaultIID());
	if (registry == nil)
	{
		ASSERT(registry);
		return nil;
	}

	InterfacePtr<IK2ServiceProvider> provider(registry->QueryServiceProviderByClassID(kTextEngineService,
		worldReady ? kOptycaParagraphComposerBoss : kParagraphComposerBoss));
	if (provider == nil)
	{
		ASSERT(provider);
		return nil;
	}

	InterfacePtr<IParagraphComposer> adobeComposer(provider, UseDefaultIID());
	return adobeComposer.forget();
}

// End, PtsParagraphComposer.cpp.
