//========================================================================================
//
//  Untext's composers: the single-line composer and the paragraph composer.
//
//========================================================================================

#include "VCPlugInHeaders.h"

// Interface includes:
#include "IK2ServiceProvider.h"
#include "IK2ServiceRegistry.h"
#include "IParagraphComposer.h"
#include "IWaxLine.h"

// General includes:
#include "CPMUnknown.h"
#include "TCID.h"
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
		the Adobe Paragraph Composer and what it does is logged: test T1's
		question of how it starts a paragraph mid-row.
	*/
	const char* kAdobeProbeFlag = "Untext-adobe-probe";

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
}

/** An Untext composer, an IParagraphComposer. Lines are broken by
	UtxLineBreaker, one at a time or a paragraph at once, and their glyph
	runs made by UtxLineFitter.

	A paragraph Untext can't set yet (see UtxCanCompose) goes to the Adobe
	Paragraph Composer (kParagraphComposerBoss), and so does a line Untext
	fails to compose or rebuild.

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
	/** @return the Adobe Paragraph Composer (caller releases), or nil if it cannot be found.
	*/
	IParagraphComposer* QueryAdobeParagraphComposer() const;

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
		if (!probe && UtxCanCompose(helper->GetComposeScanner(), helper->GetParagraphStart(), helper->GetParagraphStart() + helper->GetParagraphSpan(), helper->GetIsVertical()))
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

		InterfacePtr<IParagraphComposer> adobeComposer(this->QueryAdobeParagraphComposer());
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
			UtxLog("Probe Recompose: from %d at y %.2f, paragraph [%d, %d): result %d\n",
				   start, ::ToDouble(startY), paragraphStart, paragraphEnd, result);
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
		if (!probe && UtxCanCompose(helper->GetComposeScanner(), helper->GetParagraphStart(), helper->GetParagraphStart() + helper->GetParagraphSpan(), helper->GetIsVertical()))
		{
			UtxLineFitter lineFitter;
			result = lineFitter.RebuildLineToFit(helper);
			if (result)
			{
				break;
			}
			UtxLog("RebuildLineToFit at %d failed: Adobe Paragraph Composer\n", helper->GetTextIndex());
		}

		InterfacePtr<IParagraphComposer> adobeComposer(this->QueryAdobeParagraphComposer());
		if (adobeComposer == nil)
		{
			break;
		}

		result = adobeComposer->RebuildLineToFit(helper);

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

		if (!UtxLogFlag(kAdobeProbeFlag) && UtxCanCompose(helper->GetComposeScanner(), helper->GetParagraphStart(), helper->GetParagraphStart() + helper->GetParagraphSpan(), helper->GetIsVertical()))
		{
			// Not supported for Untext's own lines yet. The interface allows
			// returning kFalse and doing nothing.
			break;
		}

		InterfacePtr<IParagraphComposer> adobeComposer(this->QueryAdobeParagraphComposer());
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
IParagraphComposer* UtxComposer::QueryAdobeParagraphComposer() const
{
	InterfacePtr<IK2ServiceRegistry> registry(GetExecutionContextSession(), UseDefaultIID());
	if (registry == nil)
	{
		ASSERT(registry);
		return nil;
	}

	InterfacePtr<IK2ServiceProvider> provider(registry->QueryServiceProviderByClassID(kTextEngineService, kParagraphComposerBoss));
	if (provider == nil)
	{
		ASSERT(provider);
		return nil;
	}

	InterfacePtr<IParagraphComposer> adobeComposer(provider, UseDefaultIID());
	return adobeComposer.forget();
}

// End, UtxParagraphComposer.cpp.
