//========================================================================================
//
//  Makes the glyph runs of a line Untext composed.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <memory>
#include <string>
#include <vector>

// Interface includes:
#include "IComposeScanner.h"
#include "IDrawingStyle.h"
#include "IPMFont.h"
#include "IWaxCollection.h"
#include "IWaxGlyphs.h"
#include "IWaxIterator.h"
#include "IWaxLine.h"
#include "IWaxRenderData.h"
#include "IWaxRun.h"

// General includes:
#include "CreateObject.h"
#include "TextID.h"

// Project includes:
#include "UtxLineFitter.h"
#include "UtxLog.h"
#include "UtxParagraphSettings.h"
#include "UtxReplay.h"
#include "UtxText.h"

namespace
{
	/** The narrowest trailing white space is squeezed to, as in the SDK's single-line composer. */
	const PMReal kMinTrailingSpaceWidth(1.0);

	/** Test switches, files in ~/Library/Logs (see indesign/README.md). With
		Untext-test-gaps, every second word space is kTestGapExtra wider: test T4.
		With Untext-test-runs, the first word of each tile is drawn kTestRunScale
		times its size, and a variable font at its first axis's maximum: test T2.
	*/
	const char* kTestGapsFlag = "Untext-test-gaps";
	const char* kTestRunsFlag = "Untext-test-runs";
	const PMReal kTestGapExtra(6.0);
	const PMReal kTestRunScale(1.5);

	/** For test T4: widens every second word space, except trailing ones. */
	void WidenTestGaps(UtxText& text)
	{
		int32 last = text.Count();
		while (last > 0 && UtxIsTrailingSpace(text.GetItem(last - 1).character))
		{
			last--;
		}
		int32 gap = 0;
		for (int32 i = 1; i < last; i++)
		{
			if (UtxIsBreakingSpace(text.GetItem(i).character) && !UtxIsBreakingSpace(text.GetItem(i - 1).character))
			{
				if (gap % 2 == 1)
				{
					text.GetItem(i).width += kTestGapExtra;
				}
				gap++;
			}
		}
	}

	/** For test T2: draws a run at scale times its size and, in a variable
		font, at its first axis's maximum.
	*/
	void DrawTestRun(IWaxRenderData* waxRenderData, IDrawingStyle* drawingStyle, const PMReal& scale)
	{
		PMMatrix fontMatrix = waxRenderData->GetFontMatrix();
		fontMatrix.Scale(scale, scale);
		waxRenderData->SetFontMatrix(fontMatrix);

		InterfacePtr<IPMFont> font(drawingStyle->QueryFont());
		int32 numAxes = 0;
		const Fixed* axes = waxRenderData->GetDesignAxes(&numAxes);
		if (font == nil || !font->IsVariableFont() || axes == nil || numAxes <= 0)
		{
			return;
		}
		std::vector<Fixed> newAxes(axes, axes + numAxes);
		Fixed minimum = 0;
		Fixed maximum = 0;
		font->GetNthDesignAxisLimits(0, &minimum, &maximum);
		newAxes[0] = maximum;
		waxRenderData->SetDesignAxes(numAxes, &newAxes[0]);
	}

	/** Squeezes the trailing spaces and line end, which may run past the tile,
		so the items fit its width.
	*/
	void FitTrailingSpaces(UtxText& text, const PMReal& width)
	{
		PMReal total = 0.0;
		for (int32 i = 0; i < text.Count(); i++)
		{
			total += text.GetItem(i).width;
		}
		if (total <= width)
		{
			return;
		}
		int32 first = text.Count();
		PMReal trailing = 0.0;
		while (first > 0 && UtxIsTrailingSpace(text.GetItem(first - 1).character))
		{
			first--;
			trailing += text.GetItem(first).width;
		}
		if (trailing <= 0.0)
		{
			return;
		}
		PMReal fitTo = width - (total - trailing);
		if (fitTo < kMinTrailingSpaceWidth)
		{
			fitTo = kMinTrailingSpaceWidth;
		}
		const PMReal scale = fitTo / trailing;
		for (int32 i = first; i < text.Count(); i++)
		{
			text.GetItem(i).width *= scale;
		}
	}

	/** Logs how a line with modifiers was set: its width and natural width,
		whether its pins held, and its word spacing, as a share of the space
		width (100% is the font's space).
	*/
	void LogLine(TextIndex index, int32 tile, const PMReal& width, const UtxEvaluation& evaluation,
				 const UtxParagraphSettings& settings)
	{
		const UtxSolution& solution = evaluation.solution;
		double spaces = 0.0;
		double setSpaces = 0.0;
		for (size_t e = 0; e < evaluation.line.expansions.size() && e < solution.widths.size(); e++)
		{
			const UtxExpansion& expansion = evaluation.line.expansions[e];
			if (expansion.kind == UtxExpansion::kSpace && settings.wordSpacing.desired > 0.0)
			{
				spaces += expansion.natural / settings.wordSpacing.desired;
				setSpaces += solution.widths[e];
			}
		}
		const char* pins = !solution.kept.empty() ? "pinned" : (!solution.dropped.empty() ? "pins dropped" : "no pins");
		std::string stack;
		for (const std::shared_ptr<const UtxModifier>& modifier : settings.stack)
		{
			stack += (stack.empty() ? "" : "+") + std::string(modifier->GetID());
		}
		UtxLog("Line at %d, tile %d: %s, line %d, baseline %.2f, lead %d, width %.2f, natural %.2f, %s, align %.2f, starts at %.2f, "
			   "word spaces %.0f%%, cost %.1f%s; state %s, line state %s\n",
			   index, tile, stack.c_str(), evaluation.ctx.lineIndex, evaluation.line.baseline, evaluation.line.lead,
			   ::ToDouble(width), evaluation.line.naturalWidth, pins,
			   evaluation.line.align, solution.xs.empty() ? 0.0 : solution.xs[0],
			   spaces > 0.0 ? 100.0 * setSpaces / spaces : 0.0, solution.cost.total,
			   solution.feasible ? "" : ", overflows",
			   evaluation.ctx.state.empty() ? "{}" : evaluation.ctx.state.c_str(),
			   evaluation.ctx.lineState.empty() ? "{}" : evaluation.ctx.lineState.c_str());
	}

	/** Gives each item the advance the solver set it at: the distance to the
		next item's x. The last keeps its own width. A lead's glyphs come
		first, the last of them taking the lead's space too.
		@param lead IN-OUT the lead's glyphs, given their advances.
		@return the first item's x, the lead's if there is one, in the parcel's coordinates.
	*/
	PMReal PlaceItems(UtxText& text, const UtxSolution& solution, std::vector<UtxLeadGlyph>& lead)
	{
		const int32 count = text.Count();
		const int32 leadCount = static_cast<int32>(lead.size());
		if (count == 0 || static_cast<int32>(solution.xs.size()) != leadCount + count)
		{
			return 0.0;
		}
		for (int32 k = 0; k < leadCount; k++)
		{
			lead[k].width = solution.xs[k + 1] - solution.xs[k];
		}
		for (int32 i = 0; i + 1 < count; i++)
		{
			text.GetItem(i).width = solution.xs[leadCount + i + 1] - solution.xs[leadCount + i];
		}
		return solution.xs[0];
	}

	/** Adds a run for items from to end, which share a drawing style, at x.
		@param testScale IN not 1 to draw the run for test T2, at that scale.
		@return kFalse if the run could not be made.
	*/
	bool16 AddRun(IWaxCollection* waxCollection, const UtxText& text, int32 from, int32 end, const PMReal& x,
				  const PMReal& testScale, const std::vector<UtxLeadGlyph>& lead = {})
	{
		const UtxRun& run = text.GetRun(text.GetItem(from).run);
		IDrawingStyle* drawingStyle = run.GetDrawingStyle();
		InterfacePtr<IWaxRun> waxRun(static_cast<IWaxRun*>(::CreateObject(kWaxTextRunBoss, IID_IWAXRUN)));
		if (waxRun == nil)
		{
			return kFalse;
		}
		waxRun->SetXPosition(x);
		waxRun->SetYPosition(drawingStyle->GetEffectiveBaseline());

		InterfacePtr<IWaxRenderData> waxRenderData(waxRun, IID_IWAXRENDERDATA);
		if (waxRenderData == nil)
		{
			return kFalse;
		}
		drawingStyle->FillOutRenderData(waxRenderData, kFalse /*horizontal*/);
		if (run.GetScale() != 1.0)
		{
			// Drawn at the size a modifier gave it (styleRuns), as test T2 draws a run.
			PMMatrix fontMatrix = waxRenderData->GetFontMatrix();
			fontMatrix.Scale(run.GetScale(), run.GetScale());
			waxRenderData->SetFontMatrix(fontMatrix);
		}
		if (testScale != 1.0)
		{
			DrawTestRun(waxRenderData, drawingStyle, testScale);
		}
		drawingStyle->AddAdornments(waxRun);

		InterfacePtr<IWaxGlyphs> waxGlyphs(waxRun, IID_IWAXGLYPHS);
		if (waxGlyphs == nil)
		{
			return kFalse;
		}
		if (!lead.empty())
		{
			// The lead's glyphs have no characters. The run starts at its one
			// character, x; they are drawn before it, at no width and shifted
			// back by the lead's width, and mapped to it with its own glyph, as
			// a tab's leader glyphs are to the tab. So the character keeps its
			// own width, and the cursor and selection their places (test T7).
			// One run, so the rest of the line stays one glyph per character.
			double leadWidth = 0.0;
			for (const UtxLeadGlyph& glyph : lead)
			{
				leadWidth += glyph.width;
			}
			const PMReal width = text.GetItem(from).width * testScale;
			waxGlyphs->AddMappingWidth(width);
			double offset = -leadWidth;
			for (const UtxLeadGlyph& glyph : lead)
			{
				waxGlyphs->AddGlyph(glyph.glyph, 0.0f, static_cast<float>(offset));
				offset += glyph.width;
			}
			waxGlyphs->AddGlyph(text.GetItem(from).glyph, ::ToFloat(width));
			waxGlyphs->AddMappingRange(0, 0, static_cast<int32>(lead.size()) + 1);
			// Logged for test T7: does InDesign take the mapping as given?
			{
				UtxLog("Lead run: %d characters, %d glyphs, mapped %d, width %.2f\n", waxGlyphs->GetCharCount(),
					   waxGlyphs->GetGlyphCount(), waxGlyphs->IsMapped(), ::ToDouble(waxGlyphs->GetWidth()));
			}
			waxCollection->AddRun(waxRun);
			return kTrue;
		}
		for (int32 i = from; i < end; i++)
		{
			waxGlyphs->AddGlyph(text.GetItem(i).glyph, ::ToFloat(text.GetItem(i).width * testScale));
		}
		waxCollection->AddRun(waxRun);
		return kTrue;
	}

	/** Adds the runs of one tile: a run wherever the drawing style changes.
		@param x IN the tile's left edge, relative to the line's.
		@param testRuns IN kTrue to draw the tile's first word for test T2.
		@return kFalse if a run could not be made.
	*/
	bool16 AddRuns(IWaxCollection* waxCollection, const UtxText& text, PMReal x, bool16 testRuns,
				   const std::vector<UtxLeadGlyph>& lead)
	{
		const UtxTimer timer(kUtxTimeRuns);
		// For test T2, the first word is a run of its own.
		int32 testEnd = 0;
		if (testRuns)
		{
			while (testEnd < text.Count() && !UtxIsTrailingSpace(text.GetItem(testEnd).character))
			{
				testEnd++;
			}
		}
		int32 from = 0;
		if (!lead.empty() && text.Count() > 0)
		{
			// The lead and the first character, in a run of their own, at the character.
			const PMReal testScale = 0 < testEnd ? kTestRunScale : PMReal(1.0);
			for (const UtxLeadGlyph& glyph : lead)
			{
				x += glyph.width;
			}
			if (!AddRun(waxCollection, text, 0, 1, x, testScale, lead))
			{
				return kFalse;
			}
			x += text.GetItem(0).width * testScale;
			from = 1;
		}
		while (from < text.Count())
		{
			const PMReal testScale = from < testEnd ? kTestRunScale : PMReal(1.0);
			int32 end = from;
			PMReal width = 0.0;
			while (end < text.Count() && text.GetItem(end).run == text.GetItem(from).run &&
				   (end < testEnd) == (from < testEnd))
			{
				width += text.GetItem(end).width * testScale;
				end++;
			}
			if (!AddRun(waxCollection, text, from, end, x, testScale))
			{
				return kFalse;
			}
			x += width;
			from = end;
		}
		return kTrue;
	}
}

/*
*/
bool16 UtxLineFitter::RebuildLineToFit(IParagraphComposer::RebuildHelper* helper)
{
	bool16 result = kFalse;
	do
	{
		const IWaxLine* waxLine = helper->GetWaxLine();
		IComposeScanner* composeScanner = helper->GetComposeScanner();
		if (waxLine == nil || composeScanner == nil)
		{
			break;
		}
		const int32 numberOfTiles = waxLine->GetNumberOfTiles();
		if (numberOfTiles <= 0 || waxLine->GetTextSpan() <= 0)
		{
			break;
		}
		InterfacePtr<IWaxCollection> waxCollection(waxLine, UseDefaultIID());
		if (waxCollection == nil)
		{
			break;
		}
		if (waxCollection->GetWaxLine() == nil)
		{
			waxCollection->SetWaxLine(waxLine);
		}

		const UtxKernDictionaries kernDictionaries = [helper](ClassID kerningMethod)
		{
			return helper->GetPairKernDict(kerningMethod);
		};

		const bool16 testGaps = UtxLogFlag(kTestGapsFlag);
		const bool16 testRuns = UtxLogFlag(kTestRunsFlag);

		const TextIndex paragraphEnd = helper->GetParagraphStart() + helper->GetParagraphSpan();
		UtxParagraphSettings settings;
		if (!UtxGetParagraphSettings(composeScanner, kernDictionaries, helper->GetTextIndex(), helper->GetParagraphStart(), paragraphEnd,
									 UtxFrameOf(helper->GetParcelContentBounds()), settings))
		{
			break;
		}

		// The first tile's line index and line state, from the lines before it.
		UtxLineStart at;
		if (!settings.stack.empty())
		{
			std::unique_ptr<const IWaxIterator> iterator(UtxNewWaxIterator(composeScanner));
			if (!UtxFindLineStart(iterator.get(), composeScanner, kernDictionaries, helper->GetParagraphStart(),
								  helper->GetTextIndex(), settings, at))
			{
				UtxLog("UtxLineFitter: no lines before %d to start from\n", helper->GetTextIndex());
			}
		}

		// Run positions are relative to the line's, the first tile's.
		const PMReal lineX = waxLine->GetXPosition(0);
		TextIndex index = helper->GetTextIndex();
		bool16 runsMade = kTrue;
		for (int32 i = 0; i < numberOfTiles && runsMade; i++)
		{
			const int32 span = waxLine->GetTextSpanInTile(i);
			if (span <= 0)
			{
				continue;
			}
			UtxText text;
			if (!text.Read(composeScanner, kernDictionaries, index, index + span, -1.0, &settings) || text.Count() != span)
			{
				UtxLog("UtxLineFitter: could not read %d characters at %d\n", span, index);
				runsMade = kFalse;
				break;
			}
			// Set as line breaking set it, then place the items where the solver put them.
			const PMReal width = waxLine->GetTargetWidth(i);
			const PMReal x = waxLine->GetXPosition(i);
			std::vector<UtxLeadGlyph> lead;
			const UtxEvaluation evaluation = UtxEvaluateTile(text, 0, span, UtxSpanOf(x, width), index + span >= paragraphEnd, settings, at,
															 ::ToDouble(waxLine->GetCompositionYPosition()), &lead);
			at.lineState = UtxFinishLine(settings.stack, evaluation);
			at.lineIndex++;
			if (!settings.stack.empty() && UtxLogVerbose())
			{
				LogLine(index, i, width, evaluation, settings);
			}
			const PMReal startX = PlaceItems(text, evaluation.solution, lead) - x;
			FitTrailingSpaces(text, width - startX);
			if (testGaps)
			{
				WidenTestGaps(text);
			}
			runsMade = AddRuns(waxCollection, text, waxLine->GetXPosition(i) - lineX + startX, testRuns, lead);
			index += span;
		}
		if (!runsMade)
		{
			waxCollection->RemoveAllRuns();
			break;
		}
		waxCollection->ConstructionComplete();
		result = kTrue;
	} while (false);
	return result;
}

// End, UtxLineFitter.cpp.
