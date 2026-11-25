//========================================================================================
//
//  Makes the glyph runs of a line PTS composed.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <vector>

// Interface includes:
#include "IComposeScanner.h"
#include "IDrawingStyle.h"
#include "IFontInstance.h"
#include "IInlineGraphic.h"
#include "IPMFont.h"
#include "IWaxCollection.h"
#include "IWaxGlyphs.h"
#include "IWaxGlyphsME.h"
#include "IWaxIterator.h"
#include "IWaxLine.h"
#include "IWaxLineSubLog.h"
#include "IWaxRenderData.h"
#include "IWaxRun.h"

// General includes:
#include "CreateObject.h"
#include "TEInputOutputMapping.h"
#include "TextID.h"

// Project includes:
#include "PtsFontHeadline.h"
#include "PtsID.h"
#include "PtsLineFitter.h"
#include "PtsLog.h"
#include "PtsParagraphSettings.h"
#include "PtsReplay.h"
#include "PtsText.h"
#include "PtsWaxLog.h"

namespace
{
	/** The narrowest trailing white space is squeezed to, as in the SDK's single-line composer. */
	const PMReal kMinTrailingSpaceWidth(1.0);

	/** Test switches, files in ~/Library/Logs (see indesign/README.md). With
		PTS-test-gaps, every second word space is kTestGapExtra wider: test T4.
		With PTS-test-runs, the first word of each tile is drawn kTestRunScale
		times its size, and a variable font at its first axis's maximum: test T2.
	*/
	const char* kTestGapsFlag = "PTS-test-gaps";
	const char* kTestRunsFlag = "PTS-test-runs";
	const PMReal kTestGapExtra(6.0);
	const PMReal kTestRunScale(1.5);

	/** For test T4: widens every second word space, except trailing ones. */
	void WidenTestGaps(PtsText& text)
	{
		int32 last = text.Count();
		while (last > 0 && PtsIsTrailingSpace(text.GetItem(last - 1).character))
		{
			last--;
		}
		int32 gap = 0;
		for (int32 i = 1; i < last; i++)
		{
			if (PtsIsBreakingSpace(text.GetItem(i).character) && !PtsIsBreakingSpace(text.GetItem(i - 1).character))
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
	void FitTrailingSpaces(PtsText& text, const PMReal& width)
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
		while (first > 0 && PtsIsTrailingSpace(text.GetItem(first - 1).character))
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
	void LogLine(TextIndex index, int32 tile, const PMReal& width, const PtsEvaluation& evaluation,
				 const PtsParagraphSettings& settings)
	{
		const PtsSolution& solution = evaluation.solution;
		double spaces = 0.0;
		double setSpaces = 0.0;
		for (size_t e = 0; e < evaluation.line.expansions.size() && e < solution.widths.size(); e++)
		{
			const PtsExpansion& expansion = evaluation.line.expansions[e];
			if (expansion.kind == PtsExpansion::kSpace && settings.wordSpacing.desired > 0.0)
			{
				spaces += expansion.natural / settings.wordSpacing.desired;
				setSpaces += solution.widths[e];
			}
		}
		const char* pins = !solution.kept.empty() ? "pinned" : (!solution.dropped.empty() ? "pins dropped" : "no pins");
		std::string stack;
		for (const std::shared_ptr<const PtsModifier>& modifier : settings.stack)
		{
			stack += (stack.empty() ? "" : "+") + std::string(modifier->GetID());
		}
		PtsLog("Line at %d, tile %d: %s, line %d, baseline %.2f, lead %d, width %.2f, natural %.2f, %s, align %.2f, starts at %.2f, "
			   "word spaces %.0f%%, cost %.1f%s; state %s, line state %s\n",
			   index, tile, stack.c_str(), evaluation.ctx.lineIndex, evaluation.line.baseline, evaluation.line.lead,
			   ::ToDouble(width), evaluation.line.naturalWidth, pins,
			   evaluation.line.align, solution.xs.empty() ? 0.0 : solution.xs[0],
			   spaces > 0.0 ? 100.0 * setSpaces / spaces : 0.0, solution.cost.total,
			   solution.feasible ? "" : ", overflows",
			   evaluation.ctx.state.empty() ? "{}" : evaluation.ctx.state.c_str(),
			   evaluation.ctx.lineState.empty() ? "{}" : evaluation.ctx.lineState.c_str());
	}

	/** Gives each item the scale glyph scaling set it at, and the baseline
		shift placeLine gave it. */
	void ScaleAndShift(PtsText& text, const PtsEvaluation& evaluation, const PtsGlyphScaling& glyphScaling, int32 leadCount)
	{
		const PtsSolution& solution = evaluation.solution;
		const int32 count = text.Count();
		// Each glyph expansion's glyph at its scale, from the width it had before.
		const std::vector<PtsExpansion>& expansions = evaluation.line.expansions;
		for (size_t e = 0; e < expansions.size(); e++)
		{
			const int32 k = expansions[e].after + 1 - leadCount;
			if (expansions[e].kind == PtsExpansion::kGlyph && 0 <= k && k < count)
			{
				text.GetItem(k).scale = PtsGlyphScale(solution, e, ::ToDouble(text.GetItem(k).width), glyphScaling);
			}
		}
		// Baseline shifts from placeLine, by the solver's item: the lead's, the items', the hyphen's.
		const std::vector<double>& shifts = evaluation.shifts;
		for (int32 i = 0; i < count && leadCount + i < static_cast<int32>(shifts.size()); i++)
		{
			text.GetItem(i).shift = shifts[leadCount + i];
		}
	}

	/** Gives each item the advance the solver set it at: the distance to the
		next item's x, and the baseline shift placeLine gave it. The last
		keeps its own width. A lead's glyphs come
		first, the last of them taking the lead's space too.
		@param lead IN-OUT the lead's glyphs, given their advances.
		@return the first item's x, the lead's if there is one, in the parcel's coordinates.
	*/
	PMReal PlaceItems(PtsText& text, const PtsEvaluation& evaluation, const PtsGlyphScaling& glyphScaling,
					  std::vector<PtsLeadGlyph>& lead, bool16 hyphenated)
	{
		const PtsSolution& solution = evaluation.solution;
		const int32 count = text.Count();
		const int32 leadCount = static_cast<int32>(lead.size());
		if (count == 0 || static_cast<int32>(solution.xs.size()) != leadCount + count + (hyphenated ? 1 : 0))
		{
			return 0.0;
		}
		ScaleAndShift(text, evaluation, glyphScaling, leadCount);
		for (int32 k = 0; k < leadCount; k++)
		{
			lead[k].width = solution.xs[k + 1] - solution.xs[k];
		}
		// The last item keeps its own width, unless the hyphen follows it.
		for (int32 i = 0; i + 1 < count + (hyphenated ? 1 : 0); i++)
		{
			text.GetItem(i).width = solution.xs[leadCount + i + 1] - solution.xs[leadCount + i];
		}
		return solution.xs[0];
	}

	/** A leader's glyphs across a tab from start to end, in the tab's run,
		repeated where they fit whole, on a grid from origin so leaders on
		lines one under another line up: each glyph and its x, left to right. */
	std::vector<std::pair<Text::GlyphID, double>> LeaderGlyphs(const PtsRun& run, const std::u32string& leader, double start,
															   double end, double origin)
	{
		std::vector<std::pair<Text::GlyphID, double>> glyphs;
		std::vector<std::pair<Text::GlyphID, double>> unit;
		double unitWidth = 0.0;
		for (char32_t c : leader)
		{
			const Text::GlyphID glyph = run.GetFontInstance()->GetGlyphID(UTF32TextChar(c));
			unit.emplace_back(glyph, unitWidth);
			unitWidth += ::ToDouble(run.GetGlyphWidth(glyph));
		}
		if (!(unitWidth > 0.0))
		{
			return glyphs;
		}
		const int kMaxLeaderGlyphs = 4000;
		for (double at = origin + std::ceil((start - origin) / unitWidth - 1e-9) * unitWidth;
			 at + unitWidth <= end + 1e-6 && static_cast<int>(glyphs.size()) < kMaxLeaderGlyphs; at += unitWidth)
		{
			for (const std::pair<Text::GlyphID, double>& glyph : unit)
			{
				glyphs.emplace_back(glyph.first, at + glyph.second);
			}
		}
		return glyphs;
	}

	/** Gives each tab whose stop has a leader (PtsSolverLine::leaders) its
		leader's glyphs (LeaderGlyphs), on a grid from the tabs' origin, the
		frame's edge. After PlaceItems: a tab's width is where the line put
		it. A line placed visually has them from PlaceVisually instead.
		@param leadCount IN how many glyphs the line's lead has. */
	void SetLeaders(PtsText& text, const PtsEvaluation& evaluation, const PtsParagraphSettings& settings, int32 leadCount)
	{
		const std::vector<double>& xs = evaluation.solution.xs;
		for (const std::pair<int, std::u32string>& tab : evaluation.line.leaders)
		{
			const int32 i = tab.first - leadCount;
			if (i < 0 || i >= text.Count() || tab.first >= static_cast<int>(xs.size()) || settings.tabs == nullptr)
			{
				continue;
			}
			PtsItem& item = text.GetItem(i);
			const double start = xs[tab.first];
			for (const std::pair<Text::GlyphID, double>& glyph :
				 LeaderGlyphs(text.GetRun(item.run), tab.second, start, start + ::ToDouble(item.width), settings.tabs->origin))
			{
				item.leader.emplace_back(glyph.first, glyph.second - start);
			}
		}
	}

	/** A new text run for the items from from, which share a drawing style,
		at x, drawn at their size and horizontal scale, with no glyphs yet.
		@return the run, AddRef'd; nil if it could not be made. */
	IWaxRun* CreateTextRun(const PtsText& text, int32 from, const PMReal& x, const PMReal& testScale, double tatweelScale = 1.0)
	{
		const PtsRun& run = text.GetRun(text.GetItem(from).run);
		IDrawingStyle* drawingStyle = run.GetDrawingStyle();
		InterfacePtr<IWaxRun> waxRun(static_cast<IWaxRun*>(::CreateObject(kWaxTextRunBoss, IID_IWAXRUN)));
		if (waxRun == nil)
		{
			return nil;
		}
		waxRun->SetXPosition(x);
		// Up by its baseline shift (y grows down).
		waxRun->SetYPosition(drawingStyle->GetEffectiveBaseline() - text.GetItem(from).shift);

		InterfacePtr<IWaxRenderData> waxRenderData(waxRun, IID_IWAXRENDERDATA);
		if (waxRenderData == nil)
		{
			return nil;
		}
		drawingStyle->FillOutRenderData(waxRenderData, kFalse /*horizontal*/);
		if (run.GetScale() != 1.0)
		{
			// Drawn at the size a modifier gave it (styleRuns), as test T2 draws a run.
			PMMatrix fontMatrix = waxRenderData->GetFontMatrix();
			fontMatrix.Scale(run.GetScale(), run.GetScale());
			waxRenderData->SetFontMatrix(fontMatrix);
		}
		if (text.GetItem(from).scale != 1.0 || tatweelScale != 1.0)
		{
			// Glyph scaling's, or a narrow kashida's tatweel's (AddKashida).
			PMMatrix fontMatrix = waxRenderData->GetFontMatrix();
			fontMatrix.Scale(text.GetItem(from).scale * tatweelScale, 1.0);
			waxRenderData->SetFontMatrix(fontMatrix);
		}
		if (testScale != 1.0)
		{
			DrawTestRun(waxRenderData, drawingStyle, testScale);
		}
		drawingStyle->AddAdornments(waxRun);
		return waxRun.forget();
	}

	/** Adds a tab with a leader as a run of its own at x: the leader's
		glyphs at no width, each at its place, then the tab's own glyph, its
		width, all mapped to the tab, as a lead's glyphs are to a character.
		@return kFalse if the run could not be made. */
	bool16 AddLeaderRun(IWaxCollection* waxCollection, const PtsText& text, int32 tab, const PMReal& x)
	{
		InterfacePtr<IWaxRun> waxRun(CreateTextRun(text, tab, x, 1.0));
		InterfacePtr<IWaxGlyphs> waxGlyphs(waxRun, IID_IWAXGLYPHS);
		if (waxGlyphs == nil)
		{
			return kFalse;
		}
		const PtsItem& item = text.GetItem(tab);
		waxGlyphs->AddMappingWidth(item.width);
		for (const std::pair<Text::GlyphID, double>& glyph : item.leader)
		{
			waxGlyphs->AddGlyph(glyph.first, 0.0f, static_cast<float>(glyph.second));
		}
		waxGlyphs->AddGlyph(item.glyph, ::ToFloat(item.width));
		waxGlyphs->AddMappingRange(0, 0, static_cast<int32>(item.leader.size()) + 1);
		waxCollection->AddRun(waxRun);
		return kTrue;
	}

	/** Adds a footnote reference's run at x: its number's glyphs, in the
		reference's style, all mapped to the reference, as a tab's leader glyphs
		are to the tab; their advances scaled to the item's width as set.
		@return kFalse if the run could not be made. */
	bool16 AddFootnoteRun(IWaxCollection* waxCollection, const PtsText& text, int32 at, const PMReal& x)
	{
		InterfacePtr<IWaxRun> waxRun(CreateTextRun(text, at, x, 1.0));
		InterfacePtr<IWaxGlyphs> waxGlyphs(waxRun, IID_IWAXGLYPHS);
		if (waxGlyphs == nil)
		{
			return kFalse;
		}
		const PtsItem& item = text.GetItem(at);
		PMReal natural = 0.0;
		for (const std::pair<Text::GlyphID, PMReal>& glyph : item.footnote)
		{
			natural += glyph.second;
		}
		const PMReal scale = natural > 0.0 ? item.width / natural : PMReal(1.0);
		const int32 count = static_cast<int32>(item.footnote.size());
		if (count > 1)
		{
			waxGlyphs->AddMappingWidth(item.width);
		}
		for (const std::pair<Text::GlyphID, PMReal>& glyph : item.footnote)
		{
			waxGlyphs->AddGlyph(glyph.first, ::ToFloat(glyph.second * scale));
		}
		if (count > 1)
		{
			waxGlyphs->AddMappingRange(0, 0, count);
		}
		waxCollection->AddRun(waxRun);
		return kTrue;
	}

	/** Adds a run for items from to end, which share a drawing style, at x.
		@param testScale IN not 1 to draw the run for test T2, at that scale.
		@param hyphen IN if not null, the hyphen a line ending at item from
			takes, drawn after it at no width and mapped to it, as a lead's
			glyphs are to the line's first character.
		@return kFalse if the run could not be made. Drawn at the items'
			horizontal scale, glyph scaling's, which the run's share.
	*/
	bool16 AddRun(IWaxCollection* waxCollection, const PtsText& text, int32 from, int32 end, const PMReal& x,
				  const PMReal& testScale, const std::vector<PtsLeadGlyph>& lead = {}, const PtsLeadGlyph* hyphen = nullptr)
	{
		InterfacePtr<IWaxRun> waxRun(CreateTextRun(text, from, x, testScale));
		InterfacePtr<IWaxGlyphs> waxGlyphs(waxRun, IID_IWAXGLYPHS);
		if (waxGlyphs == nil)
		{
			return kFalse;
		}
		if (hyphen != nullptr)
		{
			const PMReal width = text.GetItem(from).width * testScale;
			waxGlyphs->AddMappingWidth(width);
			waxGlyphs->AddGlyph(text.GetItem(from).glyph, ::ToFloat(width));
			waxGlyphs->AddGlyph(hyphen->glyph, 0.0f);
			waxGlyphs->AddMappingRange(0, 0, 2);
			waxCollection->AddRun(waxRun);
			return kTrue;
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
			for (const PtsLeadGlyph& glyph : lead)
			{
				leadWidth += glyph.width;
			}
			const PMReal width = text.GetItem(from).width * testScale;
			waxGlyphs->AddMappingWidth(width);
			double offset = -leadWidth;
			for (const PtsLeadGlyph& glyph : lead)
			{
				waxGlyphs->AddGlyph(glyph.glyph, 0.0f, static_cast<float>(offset));
				offset += glyph.width;
			}
			waxGlyphs->AddGlyph(text.GetItem(from).glyph, ::ToFloat(width));
			waxGlyphs->AddMappingRange(0, 0, static_cast<int32>(lead.size()) + 1);
			// Logged for test T7: does InDesign take the mapping as given?
			{
				PtsLog("Lead run: %d characters, %d glyphs, mapped %d, width %.2f\n", waxGlyphs->GetCharCount(),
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

	/** A new anchored object's run, as AddInlineRun makes it.
		@return the run, AddRef'd; nil if it could not be made. */
	IWaxRun* CreateInlineRun(const PtsItem& item, IDrawingStyle* drawingStyle, const PMReal& x)
	{
		InterfacePtr<IWaxRun> waxRun(static_cast<IWaxRun*>(::CreateObject(kWaxILGRunBoss, IID_IWAXRUN)));
		InterfacePtr<IInlineGraphic> inlineGraphic(waxRun, UseDefaultIID());
		InterfacePtr<IWaxGlyphs> waxGlyphs(waxRun, IID_IWAXGLYPHS);
		if (waxRun == nil || inlineGraphic == nil || waxGlyphs == nil)
		{
			return nil;
		}
		waxRun->SetXPosition(x);
		waxRun->SetYPosition(drawingStyle->GetEffectiveBaseline() - item.shift);
		drawingStyle->AddAdornments(waxRun);
		inlineGraphic->SetGraphic(item.inlineRef);
		waxGlyphs->AddGlyph(kInvalidGlyphID, ::ToFloat(item.width));
		return waxRun.forget();
	}

	/** Adds an anchored object's run (kWaxILGRunBoss) at x, as the SDK's
		single-line composer's SLCInlineGraphicGlyphNode does: one glyph, of
		no glyph ID, as wide as the object's item.
		@return kFalse if the run could not be made. */
	bool16 AddInlineRun(IWaxCollection* waxCollection, const PtsItem& item, IDrawingStyle* drawingStyle, const PMReal& x)
	{
		InterfacePtr<IWaxRun> waxRun(CreateInlineRun(item, drawingStyle, x));
		if (waxRun == nil)
		{
			return kFalse;
		}
		waxCollection->AddRun(waxRun);
		return kTrue;
	}

	/** kTrue if a glyph may go in the run of the one at from: at its scale,
		or a space, which glyph scaling leaves as it is. */
	bool16 SameScale(const PtsItem& item, const PtsItem& from)
	{
		return std::abs(::ToDouble(item.scale - from.scale)) < 1e-4 || (PtsIsTrailingSpace(item.character) && item.scale == 1.0);
	}

	/** Adds the runs of one tile: a run wherever the drawing style, the
		glyphs' scale or their baseline shift changes. A lead's glyphs take
		the shift of the character they're mapped to, a hyphen that of the
		character before it.
		@param x IN the tile's left edge, relative to the line's.
		@param testRuns IN kTrue to draw the tile's first word for test T2.
		@return kFalse if a run could not be made.
	*/
	bool16 AddRuns(IWaxCollection* waxCollection, const PtsText& text, PMReal x, bool16 testRuns,
				   const std::vector<PtsLeadGlyph>& lead, const PtsLeadGlyph* hyphen)
	{
		const PtsTimer timer(kPtsTimeRuns);
		// For test T2, the first word is a run of its own.
		int32 testEnd = 0;
		if (testRuns)
		{
			while (testEnd < text.Count() && !PtsIsTrailingSpace(text.GetItem(testEnd).character))
			{
				testEnd++;
			}
		}
		int32 from = 0;
		if (!lead.empty() && text.Count() > 0 && text.GetItem(0).IsInline())
		{
			// A lead's glyphs are mapped to the line's first character, which an
			// anchored object's run can't take: its room is kept, undrawn.
			for (const PtsLeadGlyph& glyph : lead)
			{
				x += glyph.width;
			}
		}
		else if (!lead.empty() && text.Count() > 0)
		{
			// The lead and the first character, in a run of their own, at the character.
			const PMReal testScale = 0 < testEnd ? kTestRunScale : PMReal(1.0);
			for (const PtsLeadGlyph& glyph : lead)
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
		// With a hyphen, the last item is a run of its own, with the hyphen.
		const int32 last = hyphen != nullptr && from < text.Count() ? text.Count() - 1 : text.Count();
		while (from < last)
		{
			if (text.GetItem(from).IsInline())
			{
				if (!AddInlineRun(waxCollection, text.GetItem(from), text.GetRun(text.GetItem(from).run).GetDrawingStyle(), x))
				{
					return kFalse;
				}
				x += text.GetItem(from).width;
				from++;
				continue;
			}
			if (!text.GetItem(from).leader.empty())
			{
				if (!AddLeaderRun(waxCollection, text, from, x))
				{
					return kFalse;
				}
				x += text.GetItem(from).width;
				from++;
				continue;
			}
			if (text.GetItem(from).IsFootnote())
			{
				if (!AddFootnoteRun(waxCollection, text, from, x))
				{
					return kFalse;
				}
				x += text.GetItem(from).width;
				from++;
				continue;
			}
			const PMReal testScale = from < testEnd ? kTestRunScale : PMReal(1.0);
			int32 end = from;
			PMReal width = 0.0;
			while (end < last && !text.GetItem(end).IsInline() && text.GetItem(end).leader.empty() && !text.GetItem(end).IsFootnote() &&
				   text.GetItem(end).run == text.GetItem(from).run &&
				   (end < testEnd) == (from < testEnd) && SameScale(text.GetItem(end), text.GetItem(from)) &&
				   text.GetItem(end).shift == text.GetItem(from).shift)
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
		if (last < text.Count() && !AddRun(waxCollection, text, last, last + 1, x, last < testEnd ? kTestRunScale : PMReal(1.0), {}, hyphen))
		{
			return kFalse;
		}
		return kTrue;
	}

	/** A glyph of a line placed in visual order: where it is drawn, in the
		parcel's coordinates. Its advance is to the next glyph's x (AddVisualRuns). */
	struct PlacedGlyph
	{
		Text::GlyphID glyph;
		double x;
		/** HarfBuzz's offsets, a mark's on its letter, y up (IWaxGlyphsME). */
		double dx = 0.0;
		double dy = 0.0;
		/** Its character's widest own glyph, which stands for it in a line
			with a log (AddVisualRuns). */
		bool main = false;
	};

	/** An item of a line placed in visual order: where its extent starts on
		the page and its width there (with the space after it, on whichever
		side that ended up), its level, where its own glyphs start and how
		wide they are, and its glyphs left to right. */
	struct PlacedItem
	{
		int32 item;
		double x;
		double width;
		int level;
		double glyphX;
		double glyphWidth;
		std::vector<PlacedGlyph> glyphs;
		/** Not 1: it holds only a kashida's tatweel, drawn narrower, in a run
			of its own at this horizontal scale (AddKashida). */
		double tatweelScale = 1.0;
		/** Beside a headline join the line stretched: its run draws the
			headline across it (kPtsHeadlineAdornmentBoss). */
		bool headline = false;
		/** A character of no width in a script with a headline (a syllable's
			component, a joiner): its glyph, an invisible space, is set at the
			end of its extent and takes none of it, so a join's gap after it
			goes to the glyph before, and the headline's drawing tells it from
			a word space (AddVisualRuns). */
		bool hidden = false;
	};

	/** The tatweels that fill a kashida's gap from x to x + w: as many as it
		takes, at their own width, overlapping evenly, as typed tatweels join
		(engine.js's tatweelCopies); one, centred, in a narrower gap. */
	void AddTatweels(std::vector<PlacedGlyph>& glyphs, Text::GlyphID tatweel, double tatweelWidth, double x, double w)
	{
		const int count = std::max(1, static_cast<int>(std::ceil(w / tatweelWidth - 1e-6)));
		for (int j = 0; j < count; j++)
		{
			const double at = count == 1 ? x + (w - tatweelWidth) / 2.0 : x + j * (w - tatweelWidth) / (count - 1);
			glyphs.push_back(PlacedGlyph{tatweel, at, 0.0, 0.0});
		}
	}

	/** Fills a kashida's gap, from x to x + w, with the tatweel of the item
		owner, the letter before the join: copies at its own width
		(AddTatweels); or, narrower than one, one tatweel drawn narrower, as
		engine.js does. InDesign scales a run, not a glyph, so the owner then
		becomes a run of its own at that horizontal scale, holding only the
		tatweel, and its letter's glyphs go to a neighbour's (the letter before
		it, else the one after the gap), drawn where they were: its width, so
		the cursor's places, stay. Otherwise a whole tatweel overhangs the
		letters on both sides, into their curves (Adobe Arabic's, 0.195 em). */
	void AddKashida(std::vector<PlacedItem>& placed, const std::vector<int>& placedAt, const PtsText& text, int32 owner,
					Text::GlyphID tatweel, double tatweelWidth, double x, double w)
	{
		PlacedItem& item = placed[placedAt[owner]];
		if (w >= tatweelWidth - 1e-6)
		{
			AddTatweels(item.glyphs, tatweel, tatweelWidth, x, w);
			return;
		}
		const auto neighbour = [&](int32 i) -> PlacedItem*
		{
			if (i < 0 || i >= static_cast<int32>(placedAt.size()) || i == owner || placedAt[i] < 0)
			{
				return nullptr;
			}
			PlacedItem& other = placed[placedAt[i]];
			const PtsItem& textItem = text.GetItem(i);
			return !textItem.IsInline() && textItem.run == text.GetItem(owner).run && other.level == item.level &&
				other.tatweelScale == 1.0 ? &other : nullptr;
		};
		PlacedItem* adopter = neighbour(owner - 1);
		if (adopter == nullptr)
		{
			adopter = neighbour(owner + 1);
		}
		if (adopter == nullptr)
		{
			AddTatweels(item.glyphs, tatweel, tatweelWidth, x, w); // centred
			return;
		}
		for (PlacedGlyph glyph : item.glyphs)
		{
			glyph.main = false;
			adopter->glyphs.push_back(glyph);
		}
		// Only its body narrows: the ink past either side of its advance,
		// which the font draws to reach into the letters it joins, stays as
		// wide, as engine.js's narrowTatweel (IBM Plex Sans Arabic's reaches
		// 20 units into the letter to its left, filling a notch cut there).
		// The run scales a glyph about its origin, so that moves to keep the
		// left ink where it would be unnarrowed.
		double scale = w / tatweelWidth;
		double at = x;
		double left = 0.0;
		double right = 0.0;
		if (text.GetRun(text.GetItem(owner).run).GetGlyphInk(tatweel, left, right))
		{
			const double reach = w - left + (right - tatweelWidth); // the ink's width once narrowed
			if (reach > 0.0)
			{
				scale = std::min(reach / (right - left), 1.0);
				at = x + left * (1.0 - scale);
			}
		}
		item.glyphs.assign(1, PlacedGlyph{tatweel, at, 0.0, 0.0, true});
		item.tatweelScale = scale;
	}

	/** Places a line's items as they read on the page, for a paragraph with
		right-to-left text (plan-scripts.md, P.5): its solution's positions,
		in the order it was solved in, mirrored back in a right-to-left
		paragraph (PtsEvaluateTile), and, if it wasn't solved in visual
		order, each run of a higher level reflected (rule L2). In the order
		it was solved in, an item's glyphs start at its x and the space after
		it follows; each item's glyphs are carried through the reflections
		and mirroring with it, so wherever that space ends up, they're where
		they belong. Trailing spaces go last, at the right, squeezed into
		what's left of the tile, as the World-Ready Composer puts them (S1).
		A kashida is tatweels between the glyphs of the letters it joins.
		@param tileX IN the tile's x, physical.
		@return the text's items left to right; empty if the solution doesn't match.
	*/
	std::vector<PlacedItem> PlaceVisually(PtsText& text, const PtsEvaluation& evaluation, const PtsParagraphSettings& settings,
										  const std::vector<PtsLeadGlyph>& lead, const PtsLeadGlyph* hyphen,
										  double tileX, double tileWidth)
	{
		const PtsSolution& solution = evaluation.solution;
		const PtsSolverLine& line = evaluation.line;
		const int leadCount = static_cast<int>(lead.size());
		const int count = text.Count();
		const int n = leadCount + count + (hyphen != nullptr ? 1 : 0);
		if (count == 0 || static_cast<int>(solution.xs.size()) != n || static_cast<int>(line.items.size()) != n)
		{
			return {};
		}
		ScaleAndShift(text, evaluation, settings.glyphScaling, leadCount);
		const int base = settings.levels.level;
		const std::vector<int> level = PtsLineLevels(line, settings.levels);
		std::vector<int> order = PtsVisualOrder(level, base);
		if (order.empty())
		{
			for (int k = 0; k < n; k++)
			{
				order.push_back(k);
			}
		}
		// Each item's extent: to the next in the order it was solved in. Its
		// glyphs: from its x, as wide as it is, at its scale.
		std::vector<int> solved(n);
		for (int k = 0; k < n; k++)
		{
			solved[k] = solution.visual ? order[k] : k;
		}
		std::vector<double> x(solution.xs);
		std::vector<double> width(n);
		std::vector<double> glyphX(solution.xs);
		std::vector<double> glyphWidth(n);
		for (int v = 0; v < n; v++)
		{
			const int k = solved[v];
			width[k] = v + 1 < n ? solution.xs[solved[v + 1]] - solution.xs[k] : line.items[k].width;
			const int32 i = k - leadCount;
			glyphWidth[k] = line.items[k].width * (0 <= i && i < count ? ::ToDouble(text.GetItem(i).scale) : 1.0);
		}
		if (!solution.visual)
		{
			// Rule L2: from the highest level down, each run at it or higher reflected.
			const int highest = *std::max_element(level.begin(), level.end());
			for (int at = highest; at > base; at--)
			{
				for (int k = 0; k < n; k++)
				{
					if (level[k] < at)
					{
						continue;
					}
					int end = k;
					while (end + 1 < n && level[end + 1] >= at)
					{
						end++;
					}
					const double a = x[k];
					const double b = x[end] + width[end];
					for (int j = k; j <= end; j++)
					{
						x[j] = a + b - x[j] - width[j];
						glyphX[j] = a + b - glyphX[j] - glyphWidth[j];
					}
					k = end;
				}
			}
		}
		const bool rtl = settings.style.rtl;
		if (rtl)
		{
			const double axis = settings.MirrorAxis();
			for (int k = 0; k < n; k++)
			{
				x[k] = axis - x[k] - width[k];
				glyphX[k] = axis - glyphX[k] - glyphWidth[k];
			}
			std::reverse(order.begin(), order.end());
		}

		// Trailing spaces, from the end: last.
		int visibleEnd = count;
		while (visibleEnd > 0 && PtsIsTrailingSpace(text.GetItem(visibleEnd - 1).character))
		{
			visibleEnd--;
		}
		std::vector<PlacedItem> placed;
		std::vector<int> placedAt(count, -1);
		double right = tileX;
		for (int k : order)
		{
			const int32 i = k - leadCount;
			if (i < 0 || i >= visibleEnd)
			{
				continue; // a lead's or hyphen's glyph, or a trailing space
			}
			placedAt[i] = static_cast<int>(placed.size());
			placed.push_back(PlacedItem{i, x[k], width[k], level[k], glyphX[k], glyphWidth[k], {}});
			right = std::max(right, x[k] + width[k]);
		}
		double trailing = 0.0;
		for (int32 i = visibleEnd; i < count; i++)
		{
			trailing += width[leadCount + i];
		}
		const double room = std::max(tileX + tileWidth - right, ::ToDouble(kMinTrailingSpaceWidth));
		const double squeeze = trailing > room ? room / trailing : 1.0;
		// Inside the tile, as the World-Ready Composer has them (S1), over
		// the text's end if they must be: past it, a click at the line's
		// right edge can hit a story's end, after its last character, which
		// crashed InDesign.
		right = std::max(tileX, std::min(right, tileX + tileWidth - trailing * squeeze));
		// In the paragraph's direction, so they make one run.
		for (int32 j = visibleEnd; j < count; j++)
		{
			const int32 i = base % 2 == 1 ? count - 1 - (j - visibleEnd) : j;
			const double w = width[leadCount + i] * squeeze;
			placedAt[i] = static_cast<int>(placed.size());
			placed.push_back(PlacedItem{i, right, w, base, right, w, {}});
			right += w;
		}

		// Each item's own glyphs, from where they start, at its scale.
		for (PlacedItem& item : placed)
		{
			const PtsItem& textItem = text.GetItem(item.item);
			const double scale = ::ToDouble(textItem.scale);
			if (textItem.IsFootnote())
			{
				// A footnote reference's number, left to right whatever its
				// level, as wide as it's set; its first glyph stands for it.
				double natural = 0.0;
				for (const std::pair<Text::GlyphID, PMReal>& glyph : textItem.footnote)
				{
					natural += ::ToDouble(glyph.second);
				}
				const double fit = natural > 0.0 ? item.glyphWidth / natural : 1.0;
				double at = item.glyphX;
				for (const std::pair<Text::GlyphID, PMReal>& glyph : textItem.footnote)
				{
					item.glyphs.push_back(PlacedGlyph{glyph.first, at, 0.0, 0.0, item.glyphs.empty()});
					at += ::ToDouble(glyph.second) * fit;
				}
				continue;
			}
			if (textItem.glyphs.empty())
			{
				item.hidden = textItem.headline && textItem.width == 0.0 && !textItem.IsInline() && item.level % 2 == 0;
				const double at = item.hidden ? item.x + item.width : item.glyphX;
				item.glyphs.push_back(PlacedGlyph{textItem.glyph, at, 0.0, 0.0, true});
				continue;
			}
			// An opening bracket or middle dot whose aki before was dropped at
			// the line's edge has its ink moved back (PtsSolverItem::inkShift).
			const double shift = line.items[leadCount + item.item].inkShift;
			double at = item.glyphX + (rtl ? -shift : shift);
			size_t widest = 0;
			for (size_t g = 0; g < textItem.glyphs.size(); g++)
			{
				const PtsGlyph& glyph = textItem.glyphs[g];
				item.glyphs.push_back(PlacedGlyph{glyph.glyph, at, ::ToDouble(glyph.dx) * scale, ::ToDouble(glyph.dy)});
				at += ::ToDouble(glyph.advance) * scale;
				if (glyph.advance > textItem.glyphs[widest].advance)
				{
					widest = g;
				}
			}
			item.glyphs[item.glyphs.size() - textItem.glyphs.size() + widest].main = true;
		}
		// A tab's leader, after its own glyph, across where it's placed, on
		// a grid from the frame's left edge, as a line's left to right is
		// (SetLeaders): its tab ruler is from there in either direction.
		for (const std::pair<int, std::u32string>& tab : line.leaders)
		{
			const int32 i = tab.first - leadCount;
			if (i < 0 || i >= count || placedAt[i] < 0)
			{
				continue;
			}
			PlacedItem& item = placed[placedAt[i]];
			for (const std::pair<Text::GlyphID, double>& glyph :
				 LeaderGlyphs(text.GetRun(text.GetItem(i).run), tab.second, item.glyphX, item.glyphX + item.glyphWidth, settings.frame.x))
			{
				item.glyphs.push_back(PlacedGlyph{glyph.first, glyph.second, 0.0, 0.0});
			}
		}
		// Words a kashida breaks the ligature of (unligate), set across where
		// the word and its kashida are as if a tatweel were typed there
		// (engine.js's unligateWord): the glyphs left of its place from the
		// word's left, the rest to its right end, each on its own letter, and
		// tatweels between.
		for (size_t e = 0; e < line.expansions.size() && e < solution.widths.size(); e++)
		{
			const PtsExpansion& expansion = line.expansions[e];
			const int32 b = expansion.after + 1 - leadCount;
			if (expansion.kind != PtsExpansion::kKashida || !expansion.unligate || b < 1 || b >= count ||
				text.GetItem(b).unligated == nullptr)
			{
				continue;
			}
			const PtsUnligated& unligated = *text.GetItem(b).unligated;
			const int32 first = static_cast<int32>(settings.paragraphStart + unligated.start - text.GetStart());
			const int32 end = static_cast<int32>(settings.paragraphStart + unligated.end - text.GetStart());
			bool placedAll = first >= 0 && end <= count && first < end;
			double left = std::numeric_limits<double>::infinity();
			double right = -std::numeric_limits<double>::infinity();
			for (int32 i = first; placedAll && i < end; i++)
			{
				if (placedAt[i] < 0)
				{
					placedAll = false;
					break;
				}
				const PlacedItem& item = placed[placedAt[i]];
				left = std::min(left, item.glyphX);
				right = std::max(right, item.glyphX + item.glyphWidth);
			}
			if (!placedAll)
			{
				continue;
			}
			const double scale = ::ToDouble(text.GetItem(first).scale);
			double total = 0.0;
			double leftWidth = 0.0;
			for (int g = 0; g < static_cast<int>(unligated.glyphs.size()); g++)
			{
				total += unligated.glyphs[g].advance * scale;
				leftWidth += g < unligated.split ? unligated.glyphs[g].advance * scale : 0.0;
			}
			const double gap = std::max(right - left - total, 0.0);
			for (int32 i = first; i < end; i++)
			{
				placed[placedAt[i]].glyphs.clear();
			}
			double at = left;
			std::vector<size_t> widest(end - first, 0);
			std::vector<double> widestAdvance(end - first, -1.0);
			for (int g = 0; g < static_cast<int>(unligated.glyphs.size()); g++)
			{
				const PtsShapedGlyph& glyph = unligated.glyphs[g];
				if (g == unligated.split)
				{
					at += gap;
				}
				int32 i = static_cast<int32>(settings.paragraphStart + glyph.cluster - text.GetStart());
				i = std::min(std::max(i, first), end - 1);
				std::vector<PlacedGlyph>& glyphs = placed[placedAt[i]].glyphs;
				if (glyph.advance > widestAdvance[i - first])
				{
					widest[i - first] = glyphs.size();
					widestAdvance[i - first] = glyph.advance;
				}
				glyphs.push_back(PlacedGlyph{static_cast<Text::GlyphID>(glyph.glyph), at, glyph.dx * scale, glyph.dy});
				at += glyph.advance * scale;
			}
			// Each letter's widest glyph stands for it; one left with none
			// (still in a cluster) is an invisible space, as a component is.
			for (int32 i = first; i < end; i++)
			{
				PlacedItem& item = placed[placedAt[i]];
				if (item.glyphs.empty())
				{
					item.glyphs.push_back(PlacedGlyph{text.GetRun(text.GetItem(i).run).GetSpaceGlyph(), item.glyphX, 0.0, 0.0, true});
					continue;
				}
				item.glyphs[widest[i - first]].main = true;
			}
			const PtsRun& run = text.GetRun(text.GetItem(b - 1).run);
			const Text::GlyphID tatweel = run.GetFontInstance()->GetGlyphID(UTF32TextChar(0x0640));
			const double tatweelWidth = tatweel != kInvalidGlyphID && tatweel != 0 ? ::ToDouble(run.GetGlyphWidth(tatweel)) : 0.0;
			if (gap >= 0.05 && tatweelWidth > 0.0 && placedAt[b - 1] >= 0)
			{
				AddKashida(placed, placedAt, text, b - 1, tatweel, tatweelWidth, left + leftWidth, gap);
			}
		}
		// Kashidas: tatweels between the glyphs of the two letters a kashida
		// joins, wherever the space the solver gave it ended up.
		for (size_t e = 0; e < line.expansions.size() && e < solution.widths.size(); e++)
		{
			const int32 i = line.expansions[e].after - leadCount;
			if (line.expansions[e].kind != PtsExpansion::kKashida || line.expansions[e].unligate || solution.widths[e] < 0.05 || i < 0 ||
				i + 1 >= count || placedAt[i] < 0 || placedAt[i + 1] < 0)
			{
				continue;
			}
			PlacedItem& before = placed[placedAt[i]];
			const PlacedItem& after = placed[placedAt[i + 1]];
			const PlacedItem& left = before.glyphX <= after.glyphX ? before : after;
			const PlacedItem& rightItem = before.glyphX <= after.glyphX ? after : before;
			const double from = left.glyphX + left.glyphWidth;
			const double gap = rightItem.glyphX - from;
			const PtsRun& run = text.GetRun(text.GetItem(before.item).run);
			const Text::GlyphID tatweel = run.GetFontInstance()->GetGlyphID(UTF32TextChar(0x0640));
			const double tatweelWidth = tatweel != kInvalidGlyphID && tatweel != 0 ? ::ToDouble(run.GetGlyphWidth(tatweel)) : 0.0;
			if (gap >= 0.05 && tatweelWidth > 0.0) // with none in the font, the gap stays
			{
				AddKashida(placed, placedAt, text, i, tatweel, tatweelWidth, from, gap);
			}
		}
		// Headline joins the line stretched: their runs draw the headline
		// across them, as the demo's bars (insertHeadlines).
		for (size_t e = 0; e < line.expansions.size() && e < solution.widths.size(); e++)
		{
			const int32 b = line.expansions[e].after + 1 - leadCount;
			if (line.expansions[e].kind == PtsExpansion::kHeadline && solution.widths[e] > 0.01 && b >= 1 && b < count)
			{
				for (int32 i : {b - 1, b})
				{
					if (placedAt[i] >= 0)
					{
						placed[placedAt[i]].headline = true;
					}
				}
			}
		}
		// A lead's glyphs go with the first character, a hyphen with the last.
		if (placedAt[0] >= 0)
		{
			for (int k = 0; k < leadCount; k++)
			{
				placed[placedAt[0]].glyphs.push_back(PlacedGlyph{lead[k].glyph, glyphX[k], 0.0, 0.0});
			}
		}
		if (hyphen != nullptr && placedAt[count - 1] >= 0)
		{
			placed[placedAt[count - 1]].glyphs.push_back(PlacedGlyph{hyphen->glyph, glyphX[n - 1], 0.0, 0.0});
		}
		for (PlacedItem& item : placed)
		{
			std::stable_sort(item.glyphs.begin(), item.glyphs.end(),
							 [](const PlacedGlyph& a, const PlacedGlyph& b) { return a.x < b.x - 1e-6; });
		}
		return placed;
	}

	/** While ~/Library/Logs/PTS-no-wax-log exists, lines in both
		directions get no log (below): InDesign then puts the cursor in them
		as if they were left to right. */
	const char* kNoWaxLogFlag = "PTS-no-wax-log";

	/** While ~/Library/Logs/PTS-wax-log-unmarked exists, lines with a log
		aren't marked as HarfBuzz's (WriteLineLog), to compare. */
	const char* kNoHarfBuzzMarkFlag = "PTS-wax-log-unmarked";

	/** TEInputOutputMapping's type for a substitution log. The World-Ready
		Composer's lines have HarfBuzz's, 0; other lines the empty default, 2
		(S2). */
	const int kSubstitutionLogType = 1;
	const int kDefaultLogType = 2;

	/** Switches a line's log to an empty substitution log, which PTS can
		write (PtsMakeWaxLog), if InDesign lets it: the log InDesign puts the
		cursor and selects by in a line in both directions (plan-scripts.md, S2).
		@return kTrue if it did; the line's runs then take line offsets. */
	bool16 PrepareLineLog(const IWaxLine* waxLine)
	{
		if (PtsLogFlag(kNoWaxLogFlag))
		{
			return kFalse;
		}
		InterfacePtr<IWaxLineSubLog> subLog(const_cast<IWaxLine*>(waxLine), UseDefaultIID());
		if (subLog == nil)
		{
			static bool logged = false;
			if (!logged)
			{
				logged = true;
				PtsLog("Wax lines have no IWaxLineSubLog: no logs, so the cursor goes left to right in right-to-left lines (logged once)\n");
			}
			return kFalse;
		}
		subLog->SetLogType(kSubstitutionLogType);
		TEInputOutputMapping& log = subLog->GetLog();
		log.Reset();
		log.Resize(3);
		const int type = log.GetMappingType();
		const int32 size = log.GetSubsSize();
		log.Reset();
		if (type != kSubstitutionLogType || size != 3)
		{
			subLog->SetLogType(kDefaultLogType);
			static bool logged = false;
			if (!logged)
			{
				logged = true;
				PtsLog("A line's log set to type %d is type %d, holding %d of 3 records: no logs, so the cursor goes left to right "
					   "in right-to-left lines (logged once)\n", kSubstitutionLogType, type, size);
			}
			return kFalse;
		}
		return kTrue;
	}

	/** Empties a line's log if it is a substitution log, which only PTS
		gives its lines: one left from before the line was rebuilt. */
	void ClearLineLog(const IWaxLine* waxLine)
	{
		InterfacePtr<IWaxLineSubLog> subLog(const_cast<IWaxLine*>(waxLine), UseDefaultIID());
		if (subLog != nil && subLog->GetLog().GetMappingType() == kSubstitutionLogType)
		{
			subLog->GetLog().Reset();
			subLog->SetLogType(kDefaultLogType);
			subLog->SetReversedOrder(kFalse);
			const_cast<IWaxLine*>(waxLine)->SetHarfBuzzParagraphShapingEngine(false);
		}
	}

	/** Writes the log of a line with these runs, in the order it has them,
		into its substitution log (PrepareLineLog). */
	bool16 WriteLineLog(const IWaxLine* waxLine, const std::vector<PtsLogRun>& runs, bool16 rightToLeft)
	{
		PtsWaxLog made;
		InterfacePtr<IWaxLineSubLog> subLog(const_cast<IWaxLine*>(waxLine), UseDefaultIID());
		if (subLog == nil || !PtsMakeWaxLog(runs, made))
		{
			return kFalse;
		}
		TEInputOutputMapping& log = subLog->GetLog();
		log.Reset();
		const int32 subs = static_cast<int32>(made.subs.size());
		const int32 clusters = static_cast<int32>(made.clusters.size());
		log.Resize(subs);
		log.ResizeClusters(clusters);
		if (log.GetSubsSize() != subs || log.GetClustersSize() != clusters)
		{
			log.Reset();
			return kFalse;
		}
		for (int32 n = 0; n < subs; n++)
		{
			log.GetSubs(n) = made.subs[n];
		}
		for (int32 n = 0; n < clusters; n++)
		{
			log.Clusters(n) = made.clusters[n];
		}
		log.SetInputCount(made.inputCount);
		log.SetOutputCount(made.outputCount);
		subLog->SetReversedOrder(rightToLeft);
		// As the World-Ready Composer's lines are marked. Unmarked, InDesign
		// finds the glyph the log gives in the run that has the character of
		// that index, as if every run had a glyph for each character, so the
		// cursor goes astray after a character with several glyphs (S2).
		if (!PtsLogFlag(kNoHarfBuzzMarkFlag))
		{
			const_cast<IWaxLine*>(waxLine)->SetHarfBuzzParagraphShapingEngine(true);
		}
		return kTrue;
	}

	/** A run of a line set in visual order, made but not yet in the line. */
	struct MadeRun
	{
		/** Its first character's index in the line. */
		int32 firstChar;
		/** Its x, from the line's. */
		double x;
		IWaxRun* run;
		/** Its glyphs' mark offsets and left offsets, for IWaxGlyphsME. */
		std::vector<float> dxs;
		std::vector<float> dys;
		std::vector<float> lefts;
		bool hasOffsets;
		PtsLogRun log;
		int32 glyphs;
		/** The glyphs its log counts, at its start: one per character with a log. */
		int32 logGlyphs;
	};

	/** While ~/Library/Logs/PTS-wax-log-all-glyphs exists, a line with a
		log has each character's glyphs together, as one without, and its
		log counts them all, to compare. */
	const char* kAllGlyphsFlag = "PTS-wax-log-all-glyphs";

	/** While ~/Library/Logs/PTS-wax-log-text-order exists, a line with a
		log has its runs in text order, as one without, to compare. */
	const char* kTextOrderFlag = "PTS-wax-log-text-order";

	/** While ~/Library/Logs/PTS-wax-log-unrotated exists, a line with a
		log has its runs left to right from its leftmost, to compare. */
	const char* kUnrotatedFlag = "PTS-wax-log-unrotated";

	/** Turns a line's runs, left to right, to start with the one whose left
		edge is where the cursor goes before the line's first character, and
		go on to the right, then from the leftmost. InDesign puts that cursor
		at the first run's left edge, whatever the log says, and the others
		through the log, at the left edge of the glyph after a right-to-left
		character's: the next run's first, so each run but the last must be
		followed by the one at its right (S2). Left as it is if the turn would
		leave another character with no place: a right-to-left run's
		rightmost, last. */
	void RotateToFirstCharacter(std::vector<MadeRun>& runs)
	{
		if (runs.size() < 2)
		{
			return;
		}
		size_t first = 0; // the run holding the line's first character
		for (size_t r = 1; r < runs.size(); r++)
		{
			if (runs[r].firstChar < runs[first].firstChar)
			{
				first = r;
			}
		}
		// Right to left, the character is at its run's right edge: the cursor
		// goes at the next run's left; left to right, at its own run's.
		size_t start = runs[first].log.reversed ? first + 1 : first;
		if (start == 0 || start >= runs.size())
		{
			return;
		}
		const MadeRun& last = runs[start - 1];
		if (last.log.reversed && start - 1 != first)
		{
			return;
		}
		std::rotate(runs.begin(), runs.begin() + start, runs.end());
	}

	/** Adds a line's runs (AddVisualRuns), and releases them. With a log
		(PrepareLineLog), left to right, as the World-Ready Composer's, but
		turned to start where the line's first character's cursor goes
		(RotateToFirstCharacter): each run then takes its first glyph and character in the line, which
		InDesign reads the log by. Without, in text order: InDesign takes a
		run's text origin from the characters of the runs before it in the
		line (S2), and its x is its own.
		@param logRuns OUT the runs for the line's log, in text order, each with its place in the line. */
	void AddLineRuns(IWaxCollection* waxCollection, std::vector<MadeRun>& runs, bool16 withLog, std::vector<PtsLogRun>& logRuns)
	{
		const bool16 leftToRight = withLog && !PtsLogFlag(kTextOrderFlag);
		std::stable_sort(runs.begin(), runs.end(), [leftToRight](const MadeRun& a, const MadeRun& b)
		{
			return leftToRight ? a.x < b.x : a.firstChar < b.firstChar;
		});
		if (leftToRight && !PtsLogFlag(kUnrotatedFlag))
		{
			RotateToFirstCharacter(runs);
		}
		int32 glyphOffset = 0;
		for (size_t r = 0; r < runs.size(); r++)
		{
			MadeRun& run = runs[r];
			InterfacePtr<IWaxGlyphsME> waxGlyphsME(run.run, UseDefaultIID());
			if (waxGlyphsME != nil && run.glyphs > 0 && (withLog || run.hasOffsets))
			{
				// Marks' offsets. The third array is the glyphs' left
				// offsets, not their widths: 0, as in the World-Ready
				// Composer's runs (S1). The run's first glyph and character
				// in the line only with a log: InDesign maps characters to
				// glyphs by them, through the line's log, not by the run's
				// mapping (S2). Without, -1, as the Adobe Paragraph
				// Composer's runs have.
				waxGlyphsME->AddGlyphMEData(run.glyphs, &run.dxs[0], &run.dys[0], &run.lefts[0],
											withLog ? glyphOffset : -1, withLog ? run.firstChar : -1);
			}
			waxCollection->AddRun(run.run);
			run.run->Release();
			run.log.order = static_cast<int>(r);
			glyphOffset += run.logGlyphs;
		}
		std::stable_sort(runs.begin(), runs.end(), [](const MadeRun& a, const MadeRun& b) { return a.firstChar < b.firstChar; });
		for (const MadeRun& run : runs)
		{
			logRuns.push_back(run.log);
		}
		runs.clear();
	}

	/** Releases runs made but not added. */
	void ReleaseRuns(std::vector<MadeRun>& runs)
	{
		for (MadeRun& run : runs)
		{
			run.run->Release();
		}
		runs.clear();
	}

	/** Makes the runs of a line placed in visual order (PlaceVisually), left
		to right: a run wherever the drawing style, level, scale or baseline
		shift changes, or the next item isn't the next character in the run's
		direction. As the World-Ready Composer's (S1): each run's glyphs left
		to right, each character mapped to its glyphs, in a right-to-left run
		the last character to the first glyphs, marks' offsets in
		IWaxGlyphsME. Added to the line once all its tiles' are made (AddLineRuns).
		@param lineX IN the wax line's x, which run positions are from.
		@param textOffset IN the tile's first character's index in the line.
		@param oneEach IN whether each character stands for itself with one
			glyph, for a line with a log (PrepareLineLog): InDesign reads a
			substitution log's glyph indexes as characters (S2). Each
			character's widest glyph then goes first, in order, its advance
			to the next character, and its others after all of them, of no
			width, moved back to where they belong.
		@param runs IN-OUT the line's runs, to which the tile's are added.
		@return kFalse if a run could not be made.
	*/
	bool16 AddVisualRuns(const PtsText& text, const std::vector<PlacedItem>& placed, double lineX, int32 textOffset,
						 bool16 oneEach, std::vector<MadeRun>& runs)
	{
		const PtsTimer timer(kPtsTimeRuns);
		const bool16 verbose = PtsLogVerbose();
		std::string log;
		size_t from = 0;
		while (from < placed.size())
		{
			const PlacedItem& start = placed[from];
			const PtsItem& startItem = text.GetItem(start.item);
			if (startItem.IsInline())
			{
				IWaxRun* inlineRun = CreateInlineRun(startItem, text.GetRun(startItem.run).GetDrawingStyle(), start.x - lineX);
				if (inlineRun == nil)
				{
					return kFalse;
				}
				MadeRun made{textOffset + start.item, start.x - lineX, inlineRun, {}, {}, {}, false, PtsLogRun(), 1, 1};
				made.log.glyphCounts.push_back(1);
				runs.push_back(made);
				from++;
				continue;
			}
			const int32 step = start.level % 2 == 1 ? -1 : 1;
			size_t end = from + 1;
			while (end < placed.size())
			{
				const PlacedItem& next = placed[end];
				const PtsItem& item = text.GetItem(next.item);
				// A footnote reference is a run of its own, as in AddRuns.
				if (item.IsInline() || item.IsFootnote() || startItem.IsFootnote() || item.run != startItem.run || next.level != start.level ||
					next.item != placed[end - 1].item + step || !SameScale(item, startItem) || item.shift != startItem.shift ||
					next.tatweelScale != start.tatweelScale)
				{
					break;
				}
				end++;
			}
			IWaxRun* waxRun = CreateTextRun(text, start.item, start.x - lineX, 1.0, start.tatweelScale);
			if (waxRun == nil)
			{
				return kFalse;
			}
			if (std::any_of(placed.begin() + from, placed.begin() + end, [](const PlacedItem& item) { return item.headline; }))
			{
				waxRun->AddAdornment(kPtsHeadlineAdornmentBoss, kPtsHeadlinePriority, nil);
			}
			const int32 firstChar = std::min(placed[from].item, placed[end - 1].item);
			runs.push_back(MadeRun{textOffset + firstChar, start.x - lineX, waxRun, {}, {}, {}, false, PtsLogRun(), 0, 0});
			MadeRun& made = runs.back();
			InterfacePtr<IWaxGlyphs> waxGlyphs(waxRun, IID_IWAXGLYPHS);
			if (waxGlyphs == nil)
			{
				return kFalse;
			}
			// Characters in logical order: from the run's first.
			const int32 chars = static_cast<int32>(end - from);
			std::vector<PMReal> charWidth(chars);
			std::vector<std::pair<int32, int32>> charGlyphs(chars); // first glyph, count
			std::vector<float> widths;
			std::vector<float>& dxs = made.dxs;
			std::vector<float>& dys = made.dys;
			std::vector<float>& lefts = made.lefts;
			int32 glyphCount = 0;
			for (size_t v = from; v < end; v++)
			{
				const PlacedItem& item = placed[v];
				const int32 c = item.item - firstChar;
				charWidth[c] = item.width;
				const int32 count = oneEach ? 1 : static_cast<int32>(item.glyphs.size());
				charGlyphs[c] = std::make_pair(glyphCount, count);
				glyphCount += count;
			}
			// Each character's width first, which makes the run mapped, then
			// the glyphs, then which glyphs each character has: as the lead's run.
			for (int32 c = 0; c < chars; c++)
			{
				waxGlyphs->AddMappingWidth(charWidth[c]);
			}
			// Each glyph's advance is to the next one's x, the last's to the
			// run's end, so the glyphs land where they were placed; one before
			// the pen (a lead's) takes an x offset.
			std::vector<const PlacedGlyph*> runGlyphs;
			std::vector<double> nexts; // where each glyph's advance takes the pen
			const double runEnd = placed[end - 1].x + placed[end - 1].width;
			if (oneEach)
			{
				// Each character's main glyph, to the next character's start;
				// then the others, at the run's end, of no width.
				std::vector<const PlacedGlyph*> others;
				for (size_t v = from; v < end; v++)
				{
					const std::vector<PlacedGlyph>& glyphs = placed[v].glyphs;
					size_t main = 0;
					for (size_t g = 0; g < glyphs.size(); g++)
					{
						if (glyphs[g].main)
						{
							main = g;
							break;
						}
					}
					runGlyphs.push_back(&glyphs[main]);
					// To the next character that isn't hidden, so a hidden one's
					// glyph takes no width (PlacedItem::hidden).
					size_t next = v + 1;
					while (next < end && placed[next].hidden)
					{
						next++;
					}
					nexts.push_back(next < end ? placed[next].x : runEnd);
					for (size_t g = 0; g < glyphs.size(); g++)
					{
						if (g != main)
						{
							others.push_back(&glyphs[g]);
						}
					}
				}
				for (const PlacedGlyph* glyph : others)
				{
					runGlyphs.push_back(glyph);
					nexts.push_back(runEnd);
				}
			}
			else
			{
				for (size_t v = from; v < end; v++)
				{
					for (const PlacedGlyph& glyph : placed[v].glyphs)
					{
						runGlyphs.push_back(&glyph);
					}
				}
				for (size_t g = 0; g < runGlyphs.size(); g++)
				{
					nexts.push_back(g + 1 < runGlyphs.size() ? runGlyphs[g + 1]->x : runEnd);
				}
			}
			double pen = start.x;
			for (size_t g = 0; g < runGlyphs.size(); g++)
			{
				const PlacedGlyph& glyph = *runGlyphs[g];
				const double advance = std::max(0.0, nexts[g] - pen);
				waxGlyphs->AddGlyph(glyph.glyph, static_cast<float>(advance), static_cast<float>(glyph.x - pen));
				widths.push_back(static_cast<float>(advance));
				dxs.push_back(static_cast<float>(glyph.dx));
				dys.push_back(static_cast<float>(-glyph.dy)); // down, as InDesign's (S2)
				lefts.push_back(0.0f);
				pen += advance;
			}
			for (int32 c = 0; c < chars; c++)
			{
				waxGlyphs->AddMappingRange(c, charGlyphs[c].first, charGlyphs[c].second);
				made.log.glyphCounts.push_back(charGlyphs[c].second);
			}
			made.log.reversed = start.level % 2 == 1;
			made.glyphs = static_cast<int32>(widths.size());
			made.logGlyphs = glyphCount;
			made.hasOffsets = std::any_of(dxs.begin(), dxs.end(), [](float d) { return d != 0.0f; }) ||
				std::any_of(dys.begin(), dys.end(), [](float d) { return d != 0.0f; });
			if (verbose)
			{
				char line[160];
				std::snprintf(line, sizeof(line), "  run x %.2f, level %d, characters %d+%d, glyphs %d, width %.2f\n",
							  start.x - lineX, start.level, textOffset + firstChar, chars,
							  static_cast<int32>(widths.size()), pen - start.x);
				log += line;
			}
			from = end;
		}
		if (verbose)
		{
			PtsLog("Visual runs, tile at line character %d:\n%s", textOffset, log.c_str());
		}
		return kTrue;
	}
}

/*
*/
bool16 PtsLineFitter::RebuildLineToFit(IParagraphComposer::RebuildHelper* helper)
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

		PtsTextServices services = PtsServicesOf(helper);
		// Towards and Away from Spine: flush to a side by the wax line's own
		// page, though its paragraph started on another.
		services.spineSide = [helper]() { return PtsSpineSideOf(helper->GetDataBase(), helper->GetParcelFrameUID()); };

		const bool16 testGaps = PtsLogFlag(kTestGapsFlag);
		const bool16 testRuns = PtsLogFlag(kTestRunsFlag);

		const TextIndex paragraphEnd = helper->GetParagraphStart() + helper->GetParagraphSpan();
		PtsParagraphSettings settings;
		if (!PtsGetParagraphSettings(composeScanner, services, helper->GetTextIndex(), helper->GetParagraphStart(), paragraphEnd,
									 PtsFrameOf(helper->GetParcelContentBounds()), settings))
		{
			break;
		}

		// The first tile's line index and line state, from the lines before it.
		PtsLineStart at;
		if (!settings.stack.empty() || !settings.hyphens.empty())
		{
			std::unique_ptr<const IWaxIterator> iterator(PtsNewWaxIterator(composeScanner));
			if (!PtsFindLineStart(iterator.get(), composeScanner, services, helper->GetParagraphStart(),
								  helper->GetTextIndex(), settings, at))
			{
				PtsLog("PtsLineFitter: no lines before %d to start from\n", helper->GetTextIndex());
			}
		}

		// Run positions are relative to the line's, the first tile's.
		const PMReal lineX = waxLine->GetXPosition(0);
		TextIndex index = helper->GetTextIndex();
		// A line in both directions gets a log; one that had one, from
		// before an edit, loses it.
		const bool16 withLog = !settings.levels.levels.empty() && PrepareLineLog(waxLine);
		if (settings.levels.levels.empty())
		{
			ClearLineLog(waxLine);
		}
		std::vector<PtsLogRun> logRuns;
		std::vector<MadeRun> madeRuns;
		bool16 runsMade = kTrue;
		for (int32 i = 0; i < numberOfTiles && runsMade; i++)
		{
			const int32 span = waxLine->GetTextSpanInTile(i);
			if (span <= 0)
			{
				continue;
			}
			PtsText text;
			if (!text.Read(composeScanner, services, index, index + span, -1.0, &settings) || text.Count() != span)
			{
				PtsLog("PtsLineFitter: could not read %d characters at %d\n", span, index);
				runsMade = kFalse;
				break;
			}
			// Set as line breaking set it, then place the items where the solver put them.
			const PMReal width = waxLine->GetTargetWidth(i);
			const PMReal x = waxLine->GetXPosition(i);
			std::vector<PtsLeadGlyph> lead;
			PtsEvaluation evaluation = PtsEvaluateTile(text, 0, span, PtsSpanOf(x, width), index + span >= paragraphEnd, settings, at,
													   ::ToDouble(waxLine->GetCompositionYPosition()), &lead);
			at = PtsNextLineStart(settings.stack, evaluation, at, PtsHyphenAt(text, span, settings));
			// For its baseline shifts; after lineEnd, which reads the line as line breaking left it.
			PtsPlaceLine(settings.stack, evaluation);
			if (!settings.stack.empty() && PtsLogVerbose())
			{
				LogLine(index, i, width, evaluation, settings);
			}
			PtsLeadGlyph hyphen;
			const bool16 hyphenated = PtsHyphenAt(text, span, settings, &hyphen);
			if (!settings.levels.levels.empty())
			{
				// Right-to-left text: placed and run as it reads on the page.
				const std::vector<PlacedItem> placed = PlaceVisually(text, evaluation, settings, lead,
																	 hyphenated ? &hyphen : nullptr, ::ToDouble(x), ::ToDouble(width));
				runsMade = !placed.empty() && AddVisualRuns(text, placed, ::ToDouble(lineX), index - helper->GetTextIndex(),
															 withLog && !PtsLogFlag(kAllGlyphsFlag), madeRuns);
				index += span;
				continue;
			}
			const PMReal startX = PlaceItems(text, evaluation, settings.glyphScaling, lead, hyphenated) - x;
			SetLeaders(text, evaluation, settings, static_cast<int32>(lead.size()));
			FitTrailingSpaces(text, width - startX);
			if (testGaps)
			{
				WidenTestGaps(text);
			}
			runsMade = AddRuns(waxCollection, text, waxLine->GetXPosition(i) - lineX + startX, testRuns, lead,
							   hyphenated ? &hyphen : nullptr);
			index += span;
		}
		if (!runsMade)
		{
			ReleaseRuns(madeRuns);
			waxCollection->RemoveAllRuns();
			break;
		}
		AddLineRuns(waxCollection, madeRuns, withLog, logRuns);
		if (withLog && !WriteLineLog(waxLine, logRuns, settings.style.rtl))
		{
			PtsLog("PtsLineFitter: could not write the log of the line at %d\n", helper->GetTextIndex());
		}
		waxCollection->ConstructionComplete();
		if (!settings.levels.levels.empty() && PtsLogVerbose())
		{
			PtsLog("PTS's runs, read back: text %d + %d, paragraph level %d\n", helper->GetTextIndex(),
				   waxLine->GetTextSpan(), settings.levels.level);
			PtsLogWaxRuns(waxLine);
		}
		result = kTrue;
	} while (false);
	return result;
}

// End, PtsLineFitter.cpp.
