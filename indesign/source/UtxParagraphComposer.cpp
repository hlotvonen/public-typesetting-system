//========================================================================================
//
//  Untext's composers: the single-line composer and the paragraph composer.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <string>

// Interface includes:
#include "IK2ServiceProvider.h"
#include "IK2ServiceRegistry.h"
#include "IParagraphComposer.h"
#include "IWaxCollection.h"
#include "IWaxGlyphs.h"
#include "IWaxGlyphsME.h"
#include "IWaxHitTest.h"
#include "IWaxLine.h"
#include "IWaxLineSubLog.h"
#include "IWaxRun.h"

// General includes:
#include "CPMUnknown.h"
#include "TCID.h"
#include "TEInputOutputMapping.h"
#include "TextID.h"

// Project includes:
#include "UtxID.h"
#include "UtxLineBreaker.h"
#include "UtxLineFitter.h"
#include "UtxLog.h"
#include "UtxText.h"

namespace
{
	/** While ~/Library/Logs/Untext-adobe-probe exists, every paragraph goes to
		the Adobe Paragraph Composer, or the World-Ready one if it needs it, and
		what it does is logged: test T1's question of how it starts a paragraph
		mid-row, and test S1's of how it holds right-to-left lines (each
		rebuilt line's runs and glyphs).
	*/
	const char* kAdobeProbeFlag = "Untext-adobe-probe";

	/** While ~/Library/Logs/Untext-cursor-probe exists, the lines' runs read
		back (UtxLogWaxRuns) log where InDesign puts the cursor for each
		offset and the line's character-to-glyph log: test S2. Off with only
		Untext-verbose, as a click crashed InDesign once it was added. */
	const char* kCursorProbeFlag = "Untext-cursor-probe";

	/** Logs a wax line's position, tiles and text spans. */
	void LogWaxLine(const char* label, const IWaxLine* waxLine, TextIndex paragraphStart, TextIndex paragraphEnd)
	{
		if (waxLine == nil)
		{
			UtxLog("%s: none\n", label);
			return;
		}
		UtxLog("%s: text %d + %d, paragraph [%d, %d), y %.2f, height %.2f, %d tiles:",
			   label, waxLine->TextOrigin(), waxLine->GetTextSpan(), paragraphStart, paragraphEnd,
			   ::ToDouble(waxLine->GetYPosition()), ::ToDouble(waxLine->GetLineHeight()), waxLine->GetNumberOfTiles());
		for (int32 i = 0; i < waxLine->GetNumberOfTiles(); i++)
		{
			UtxLog(" [x %.2f, width %.2f, span %d]", ::ToDouble(waxLine->GetXPosition(i)),
				   ::ToDouble(waxLine->GetTargetWidth(i)), waxLine->GetTextSpanInTile(i));
		}
		UtxLog("\n");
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
}

namespace
{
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

/* Written in one go: the log file is opened for each UtxLog call.
*/
void UtxLogWaxRuns(const IWaxLine* waxLine)
{
	InterfacePtr<IWaxCollection> collection(waxLine, UseDefaultIID());
	if (collection == nil)
	{
		return;
	}
	const bool16 cursorProbe = UtxLogFlag(kCursorProbeFlag);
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
	UtxLog("%s", out.c_str());
}

/** An Untext composer, an IParagraphComposer. Lines are broken by
	UtxLineBreaker, one at a time or a paragraph at once, and their glyph
	runs made by UtxLineFitter.

	A paragraph Untext can't set yet (see UtxCanCompose) goes to the Adobe
	Paragraph Composer (kParagraphComposerBoss), or the Adobe World-Ready
	Paragraph Composer (kOptycaParagraphComposerBoss) if it is right to left
	or in another script, and so does a line Untext fails to compose or rebuild.

	@see IParagraphComposer
	@see UtxLineBreaker
	@see UtxLineFitter
*/
class UtxComposer : public CPMUnknown<IParagraphComposer>
{
public:
	/**	Constructor.
		@param boss interface ptr from boss object on which this interface is aggregated.
		@param paragraph IN kTrue for the paragraph composer, kFalse for the single-line composer.
	*/
	UtxComposer(IPMUnknown* boss, bool16 paragraph) : CPMUnknown<IParagraphComposer>(boss), fParagraph(paragraph)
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

/** The Untext Single-line Composer. */
class UtxSingleLineComposer : public UtxComposer
{
public:
	UtxSingleLineComposer(IPMUnknown* boss) : UtxComposer(boss, kFalse)
	{
	}
};

/** The Untext Paragraph Composer. */
class UtxParagraphComposer : public UtxComposer
{
public:
	UtxParagraphComposer(IPMUnknown* boss) : UtxComposer(boss, kTrue)
	{
	}
};

/* CREATE_PMINTERFACE
 Binds the C++ implementation class onto its
 ImplementationID making the C++ code callable by the
 application.
*/
CREATE_PMINTERFACE(UtxSingleLineComposer, kUtxSingleLineComposerImpl)
CREATE_PMINTERFACE(UtxParagraphComposer, kUtxParagraphComposerImpl)

/*
*/
bool16 UtxComposer::Recompose(IParagraphComposer::RecomposeHelper* helper)
{
	const UtxTimer timer(kUtxTimeRecompose);
	bool16 result = kFalse;
	do
	{
		if (helper == nil)
		{
			ASSERT(helper);
			break;
		}

		const bool16 probe = UtxLogFlag(kAdobeProbeFlag);
		bool16 worldReady = kFalse;
		const bool16 canCompose = UtxCanCompose(helper->GetComposeScanner(), helper->GetParagraphStart(), helper->GetParagraphStart() + helper->GetParagraphSpan(),
												helper->GetIsVertical(), &worldReady);
		if (!probe && canCompose)
		{
			UtxLineBreaker lineBreaker;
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
			UtxLog("Recompose at %d failed: Adobe Paragraph Composer\n", start);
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
			UtxLog("Probe Recompose (%s): from %d at y %.2f, paragraph [%d, %d): result %d\n",
				   worldReady ? "World-Ready" : "Adobe", start, ::ToDouble(startY), paragraphStart, paragraphEnd, result);
		}

	} while (false);
	return result;
}

/*
*/
bool16 UtxComposer::RebuildLineToFit(IParagraphComposer::RebuildHelper* helper)
{
	const UtxTimer timer(kUtxTimeRebuild);
	bool16 result = kFalse;
	do
	{
		if (helper == nil)
		{
			ASSERT(helper);
			break;
		}

		const bool16 probe = UtxLogFlag(kAdobeProbeFlag);
		if (probe)
		{
			LogWaxLine("Probe RebuildLineToFit", helper->GetWaxLine(), helper->GetParagraphStart(),
					   helper->GetParagraphStart() + helper->GetParagraphSpan());
		}
		bool16 worldReady = kFalse;
		const bool16 canCompose = UtxCanCompose(helper->GetComposeScanner(), helper->GetParagraphStart(), helper->GetParagraphStart() + helper->GetParagraphSpan(),
												helper->GetIsVertical(), &worldReady);
		if (!probe && canCompose)
		{
			UtxLineFitter lineFitter;
			result = lineFitter.RebuildLineToFit(helper);
			if (result)
			{
				break;
			}
			UtxLog("RebuildLineToFit at %d failed: Adobe Paragraph Composer\n", helper->GetTextIndex());
		}

		InterfacePtr<IParagraphComposer> adobeComposer(this->QueryAdobeParagraphComposer(worldReady));
		if (adobeComposer == nil)
		{
			break;
		}

		result = adobeComposer->RebuildLineToFit(helper);
		if (probe && result && worldReady)
		{
			UtxLogWaxRuns(helper->GetWaxLine()); // only for test S1's paragraphs
		}

	} while (false);
	return result;
}

/*
*/
bool16 UtxComposer::RebuildLineWithOverrides(IParagraphComposer::RebuildHelper* helper, const AttributeBossList* overrides, bool16 clearOverrides)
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
		if (!UtxLogFlag(kAdobeProbeFlag) && UtxCanCompose(helper->GetComposeScanner(), helper->GetParagraphStart(), helper->GetParagraphStart() + helper->GetParagraphSpan(),
														  helper->GetIsVertical(), &worldReady))
		{
			// Not supported for Untext's own lines yet. The interface allows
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
IParagraphComposer* UtxComposer::QueryAdobeParagraphComposer(bool16 worldReady) const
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

// End, UtxParagraphComposer.cpp.
