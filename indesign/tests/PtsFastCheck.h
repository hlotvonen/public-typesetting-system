//========================================================================================
//
//  The fast path (PtsFastLines) against lines built and solved
//  (PtsEvaluateLine), for the engine's and the scripts' tests: random
//  paragraphs, every line tried both ways, and the paragraph composer's
//  breaks both ways. tests/fast.test.mjs's, for the plug-in.
//
//========================================================================================

#ifndef __PtsFastCheck_h__
#define __PtsFastCheck_h__

#include <algorithm>
#include <cstdint>
#include <memory>
#include <set>
#include <string>

#include "PtsEngine.h"
#include "PtsFast.h"
#include "PtsTest.h"

namespace PtsFastCheck
{
	/** A small, repeatable random number generator. */
	class Random
	{
	public:
		explicit Random(uint32_t seed) : fState(seed * 2654435761u + 1u) {}

		/** @return a number in [0, 1). */
		double Next()
		{
			fState = fState * 1664525u + 1013904223u;
			return (fState >> 8) / 16777216.0;
		}

		double Between(double low, double high) { return low + (high - low) * this->Next(); }
		int Below(int count) { return static_cast<int>(this->Next() * count); }
		bool Chance(double p) { return this->Next() < p; }

	private:
		uint32_t fState;
	};

	/** A paragraph to set: its items, text, justification, width, where it
		may break at a hyphen, and its bidi levels if any. */
	struct Setting
	{
		std::vector<PtsSolverItem> items;
		std::shared_ptr<std::u16string> text;
		PtsJustification justification;
		double width = 200.0;
		std::set<int> hyphens;
		std::shared_ptr<PtsParagraphLevels> levels;
		std::string name;
	};

	/** A random paragraph: words of letters of random widths, some joining
		with kashida points and ligatures a modifier may break, some boxes
		and letters of no width, runs of one or two spaces, some of no width;
		random spacing settings and width; hyphens inside long words. */
	inline Setting RandomSetting(uint32_t seed, int words = 40)
	{
		Random random(seed);
		Setting setting;
		setting.name = "seed " + std::to_string(seed);
		setting.text = std::make_shared<std::u16string>();
		std::u16string& text = *setting.text;
		const bool joining = random.Chance(0.3);
		const double spaceWidth = random.Chance(0.05) ? 0.0 : random.Between(2.5, 6.0);
		for (int w = 0; w < words; w++)
		{
			if (w > 0)
			{
				const int spaces = random.Chance(0.15) ? 2 : 1;
				for (int s = 0; s < spaces; s++)
				{
					PtsSolverItem space;
					space.isSpace = true;
					space.width = spaceWidth;
					space.unit = 4.0;
					space.size = 12.0;
					space.charIndex = static_cast<int>(text.size());
					text.push_back(u' ');
					setting.items.push_back(space);
				}
			}
			const int letters = 1 + random.Below(9);
			const int kashidaAt = joining && letters > 1 ? 1 + random.Below(letters - 1) : -1;
			const bool ligature = kashidaAt > 0 && random.Chance(0.2);
			for (int l = 0; l < letters; l++)
			{
				PtsSolverItem item;
				item.width = random.Chance(0.03) ? 0.0 : random.Between(4.0, 12.0);
				item.isBox = random.Chance(0.01);
				item.unit = random.Chance(0.5) ? 4.0 : 3.5;
				item.size = 12.0;
				item.joining = joining;
				item.kashida = l == kashidaAt && !ligature;
				item.ligatureKashida = l == kashidaAt && ligature;
				item.ligatureWidth = item.ligatureKashida ? random.Between(1.0, 6.0) : 0.0;
				item.kashidaFallback = ligature && l == kashidaAt - 1;
				item.charIndex = static_cast<int>(text.size());
				const char16_t letter = static_cast<char16_t>((random.Chance(0.1) ? u'A' : u'a') + random.Below(26));
				text.push_back(letter);
				setting.items.push_back(item);
				if (letters >= 4 && l >= 1 && l <= letters - 3 && random.Chance(0.15))
				{
					setting.hyphens.insert(static_cast<int>(setting.items.size()));
				}
			}
		}
		PtsJustification& j = setting.justification;
		j.wordSpacing.min = random.Between(0.5, 1.0);
		j.wordSpacing.desired = random.Between(j.wordSpacing.min, 1.1);
		j.wordSpacing.max = random.Chance(0.1) ? j.wordSpacing.desired : random.Between(j.wordSpacing.desired, 2.0);
		if (random.Chance(0.4))
		{
			j.letterSpacing.min = random.Between(-0.1, 0.0);
			j.letterSpacing.desired = random.Chance(0.5) ? 0.0 : random.Between(j.letterSpacing.min, 0.05);
			j.letterSpacing.max = random.Between(j.letterSpacing.desired, 0.15);
		}
		if (random.Chance(0.4))
		{
			j.glyphScaling.min = random.Between(0.95, 1.0);
			j.glyphScaling.desired = random.Chance(0.5) ? 1.0 : random.Between(j.glyphScaling.min, 1.02);
			j.glyphScaling.max = random.Between(j.glyphScaling.desired, 1.05);
		}
		j.kashida.enabled = joining && random.Chance(0.7);
		j.kashida.max = random.Between(0.2, 3.0);
		setting.width = random.Between(60.0, 320.0);
		return setting;
	}

	/** The hyphen a line ending at end takes: a glyph with no character. */
	inline std::vector<PtsSolverItem> HyphenAt(const Setting& setting, int end)
	{
		if (setting.hyphens.count(end) == 0)
		{
			return {};
		}
		PtsSolverItem hyphen;
		hyphen.width = 4.5;
		hyphen.unit = setting.items[end - 1].unit;
		return {hyphen};
	}

	/** Where lines may end from from, in order: after each run of spaces, at
		each hyphen, and at the paragraph's end. */
	inline std::vector<int> EndsFrom(const Setting& setting, int from)
	{
		const int count = static_cast<int>(setting.items.size());
		std::vector<int> ends;
		for (int k = from + 1; k < count; k++)
		{
			const bool afterSpaces = setting.items[k - 1].isSpace && !setting.items[k].isSpace;
			if (afterSpaces || setting.hyphens.count(k) > 0)
			{
				ends.push_back(k);
			}
		}
		ends.push_back(count);
		return ends;
	}

	inline PtsLineContext ContextOf(const Setting& setting, const PtsSpan& span, int from, int end, const PtsLineStart& at)
	{
		PtsLineContext ctx;
		ctx.span = span;
		ctx.isLastLine = end == static_cast<int>(setting.items.size());
		ctx.text = setting.text.get();
		ctx.levels = setting.levels.get();
		ctx.lineIndex = at.lineIndex;
		ctx.lineState = at.lineState;
		ctx.startChar = from;
		ctx.style.fontSize = 12.0;
		ctx.style.wordSpacing = setting.justification.wordSpacing;
		ctx.style.letterSpacing = setting.justification.letterSpacing;
		ctx.style.glyphScaling = setting.justification.glyphScaling;
		ctx.measure = [](const std::u16string& text) { return 6.0 * text.size(); };
		return ctx;
	}

	inline PtsBreakCandidate CandidateOf(const Setting& setting, int end)
	{
		PtsBreakCandidate candidate;
		const bool hyphen = setting.hyphens.count(end) > 0;
		candidate.kind = end == static_cast<int>(setting.items.size()) ? PtsBreakCandidate::kEnd
						 : hyphen ? PtsBreakCandidate::kHyphen : PtsBreakCandidate::kSpace;
		candidate.penalty = hyphen ? 50.0 : 0.0;
		candidate.end = end;
		candidate.charIndex = end;
		return candidate;
	}

	/** The line from from to end built and evaluated, as the plug-in does without the fast path. */
	inline PtsEvaluation Built(const PtsModifierStack& stack, const Setting& setting, int from, int end, const PtsSpan& span,
							   const PtsLineStart& at, double baseline)
	{
		std::vector<PtsSolverItem> items(setting.items.begin() + from, setting.items.begin() + end);
		const std::vector<PtsSolverItem> tail = HyphenAt(setting, end);
		items.insert(items.end(), tail.begin(), tail.end());
		PtsSolverLine line = PtsMakeLine(items, span, setting.justification);
		line.baseline = baseline;
		const PtsBreakCandidate candidate = CandidateOf(setting, end);
		return PtsEvaluateLine(stack, line, ContextOf(setting, span, from, end, at), &candidate);
	}

	/** The fast path's lines for a setting. */
	inline std::unique_ptr<PtsFastLines> FastOf(const PtsModifierStack& stack, const Setting& setting)
	{
		const PtsLineContext ctx = ContextOf(setting, PtsSpan(), 0, -1, PtsLineStart());
		return std::unique_ptr<PtsFastLines>(new PtsFastLines(stack, setting.items, setting.justification, ctx));
	}

	/** Whether two evaluations agree in what the composers read of them: the
		cost to a billionth of it, the rest exactly. Says how not in why. */
	inline bool Agree(const PtsEvaluation& fast, const PtsEvaluation& built, std::string& why)
	{
		const double a = fast.solution.cost.total;
		const double b = built.solution.cost.total;
		const bool costs = a == b || std::abs(a - b) <= 1e-9 * std::max(1.0, std::max(std::abs(a), std::abs(b)));
		char text[256];
		std::snprintf(text, sizeof(text), "fits %d/%d fitness %d/%d dropped %zu/%zu cost %.12g/%.12g penalty %g/%g",
					  fast.fits, built.fits, fast.solution.fitness, built.solution.fitness, fast.solution.dropped.size(),
					  built.solution.dropped.size(), a, b, fast.penalty, built.penalty);
		why = text;
		return costs && fast.fits == built.fits && fast.solution.feasible == built.solution.feasible &&
			   fast.solution.fitness == built.solution.fitness &&
			   fast.solution.dropped.empty() == built.solution.dropped.empty() && fast.penalty == built.penalty &&
			   fast.allowed == built.allowed;
	}

	/** Tries every line of the setting from each break both ways, as the
		line with index 1 at baseline 20: those up to twice the width long.
		@return how many were measured; counts those that could only be built
			in built, if not null. Fails for each that disagrees, the first
			few said. */
	inline int Check(const PtsModifierStack& stack, const Setting& setting, const std::string& name, int* built = nullptr)
	{
		std::unique_ptr<PtsFastLines> fast = FastOf(stack, setting);
		const int count = static_cast<int>(setting.items.size());
		PtsSpan span;
		span.x0 = 10.0;
		span.x1 = 10.0 + setting.width;
		PtsLineStart at;
		at.lineIndex = 1;
		int failed = 0;
		std::vector<int> starts = {0};
		for (int k = 1; k < count; k++)
		{
			if ((setting.items[k - 1].isSpace && !setting.items[k].isSpace) || setting.hyphens.count(k) > 0)
			{
				starts.push_back(k);
			}
		}
		for (int from : starts)
		{
			double natural = 0.0;
			for (int end : EndsFrom(setting, from))
			{
				natural = 0.0;
				for (int k = from; k < end; k++)
				{
					natural += setting.items[k].width;
				}
				if (natural > 2.0 * setting.width)
				{
					break;
				}
				const std::vector<PtsSolverItem> tail = HyphenAt(setting, end);
				const PtsBreakCandidate candidate = CandidateOf(setting, end);
				PtsEvaluation measured;
				if (!fast->Measure(from, end, tail, ContextOf(setting, span, from, end, at), candidate, 20.0, measured))
				{
					continue;
				}
				const PtsEvaluation evaluation = Built(stack, setting, from, end, span, at, 20.0);
				std::string why;
				if (!Agree(measured, evaluation, why) && failed++ < 3)
				{
					PtsTest::Fail(name + ", " + setting.name + ", line " + std::to_string(from) + "–" + std::to_string(end) + ": " + why);
				}
			}
		}
		if (built != nullptr)
		{
			*built += fast->built;
		}
		return fast->measured;
	}

	/** A paragraph composer's paragraph for a setting, every slot the same
		width, lines measured by fast if not null, else built. */
	inline PtsParagraph ParagraphOf(const PtsModifierStack& stack, const Setting& setting, PtsFastLines* fast)
	{
		const int count = static_cast<int>(setting.items.size());
		PtsParagraph paragraph;
		paragraph.count = count;
		paragraph.ends = [&setting](int from) { return EndsFrom(setting, from); };
		paragraph.naturalWidth = [&setting](int from, int end)
		{
			double width = 0.0;
			for (int k = from; k < end; k++)
			{
				width += setting.items[k].width;
			}
			return width;
		};
		paragraph.span = [&setting](int from, int slot, const PtsLineStart& at)
		{
			PtsSpan span;
			span.x0 = 10.0;
			span.x1 = 10.0 + setting.width;
			return span;
		};
		paragraph.evaluate = [&setting, stack, fast](int from, int end, int slot, const PtsSpan& span, const PtsLineStart& at)
		{
			const double baseline = 12.0 * (slot + 1);
			PtsEvaluation evaluation;
			if (fast != nullptr && fast->Measure(from, end, HyphenAt(setting, end), ContextOf(setting, span, from, end, at),
												 CandidateOf(setting, end), baseline, evaluation))
			{
				return evaluation;
			}
			return Built(stack, setting, from, end, span, at, baseline);
		};
		paragraph.finish = [stack](const PtsEvaluation& evaluation) { return PtsFinishLine(stack, evaluation); };
		paragraph.isHyphen = [&setting](int end) { return setting.hyphens.count(end) > 0; };
		paragraph.next = [](int slot, int end) { return slot + 1; };
		paragraph.maySkip = [](int slot) { return false; };
		paragraph.overflow = [&setting](int from, const PtsSpan& span) { return EndsFrom(setting, from)[0]; };
		paragraph.sharesAcrossLines = PtsSharesAcrossLines(stack);
		return paragraph;
	}

	/** Composes the setting with the paragraph composer both ways.
		@return true if the breaks are the same; fails if not. */
	inline bool SameBreaks(const PtsModifierStack& stack, const Setting& setting, const std::string& name)
	{
		std::unique_ptr<PtsFastLines> fast = FastOf(stack, setting);
		const std::vector<PtsBreak> built = PtsBreakParagraph(ParagraphOf(stack, setting, nullptr));
		const std::vector<PtsBreak> measured = PtsBreakParagraph(ParagraphOf(stack, setting, fast.get()));
		bool same = built.size() == measured.size();
		for (size_t n = 0; same && n < built.size(); n++)
		{
			same = built[n].end == measured[n].end;
		}
		if (!same)
		{
			PtsTest::Fail(name + ", " + setting.name + ": breaks differ");
		}
		return same;
	}
}

#endif // __PtsFastCheck_h__
// End, PtsFastCheck.h.
