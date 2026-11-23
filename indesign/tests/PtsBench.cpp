//========================================================================================
//
//  Timings of the engine's composers with each modifier, scripted and C++,
//  on a paragraph of plain text. Not a test: run with indesign/tests/bench.sh.
//
//========================================================================================

#include <chrono>
#include <cstdio>
#include <memory>
#include <string>

#include "PtsEngine.h"
#include "PtsFast.h"
#include "PtsScript.h"

namespace
{
	const char* kText =
		"Typography is the art and technique of arranging type to make written language legible, readable and "
		"appealing when displayed. The arrangement of type involves selecting typefaces, point sizes, line lengths, "
		"line spacing, and letter spacing, and adjusting the space between pairs of letters. The term typography is "
		"also applied to the style, arrangement, and appearance of the letters, numbers, and symbols created by the "
		"process. Type design is a closely related craft, sometimes considered part of typography; most typographers "
		"do not design typefaces, and some type designers do not consider themselves typographers.";

	// Items from text: letters 6 wide, spaces 3, each item's char its index in the text.
	std::vector<PtsSolverItem> Items(const std::u16string& text)
	{
		std::vector<PtsSolverItem> items;
		for (size_t k = 0; k < text.size(); k++)
		{
			PtsSolverItem item;
			item.isSpace = text[k] == u' ';
			item.width = item.isSpace ? 3.0 : 6.0;
			item.charIndex = static_cast<int>(k);
			items.push_back(item);
		}
		return items;
	}

	/** Counts of what the composers asked for. */
	struct Counts
	{
		int evaluations = 0;
		int spans = 0;
	};

	/** Lines from the paragraph's totals, made again for each compose, as the plug-in does; none if null. */
	typedef std::unique_ptr<PtsFastLines> Fast;

	PtsParagraph Paragraph(const std::shared_ptr<const std::u16string>& text, const PtsModifierStack& stack, double width,
						   Counts& counts, Fast* fast = nullptr)
	{
		const std::vector<PtsSolverItem> items = Items(*text);
		const int count = static_cast<int>(items.size());
		PtsWordSpacing wordSpacing;
		wordSpacing.min = 0.8;
		wordSpacing.desired = 1.0;
		wordSpacing.max = 1.33;
		// The style hooks see, as InDesign gives it: with a size, so all of it.
		PtsTextStyle style;
		style.fontSize = 10.0;
		style.autoLeading = true;
		style.wordSpacing = wordSpacing;
		PtsParagraph paragraph;
		paragraph.count = count;
		paragraph.sharesAcrossLines = PtsSharesAcrossLines(stack);
		paragraph.ends = [items, count](int from)
		{
			std::vector<int> ends;
			for (int k = from; k < count - 1; k++)
			{
				if (items[k].isSpace && !items[k + 1].isSpace)
				{
					ends.push_back(k + 1);
				}
			}
			ends.push_back(count);
			return ends;
		};
		paragraph.naturalWidth = [items](int from, int end)
		{
			double width = 0.0;
			for (int k = from; k < end; k++)
			{
				width += items[k].width;
			}
			return width;
		};
		paragraph.span = [items, stack, width, text, style, &counts](int from, int slot, const PtsLineStart& at)
		{
			counts.spans++;
			PtsLineContext ctx;
			ctx.style = style;
			ctx.span.x1 = width;
			ctx.text = text.get();
			ctx.lineIndex = at.lineIndex;
			ctx.lineState = at.lineState;
			const std::vector<PtsSolverItem> remaining(items.begin() + from, items.end());
			return PtsLineSpan(stack, ctx.span, remaining, ctx);
		};
		paragraph.evaluate = [items, stack, count, text, wordSpacing, style, &counts, fast](int from, int end, int slot, const PtsSpan& span,
																							const PtsLineStart& at)
		{
			counts.evaluations++;
			PtsLineContext ctx;
			ctx.style = style;
			ctx.span = span;
			ctx.isLastLine = end == count;
			ctx.text = text.get();
			ctx.lineIndex = at.lineIndex;
			ctx.lineState = at.lineState;
			PtsBreakCandidate candidate;
			candidate.kind = end == count ? PtsBreakCandidate::kEnd : PtsBreakCandidate::kSpace;
			candidate.end = end;
			candidate.charIndex = end;
			PtsEvaluation measured;
			if (fast != nullptr && *fast != nullptr && (*fast)->Measure(from, end, {}, ctx, candidate, 0.0, measured))
			{
				return measured;
			}
			const std::vector<PtsSolverItem> line(items.begin() + from, items.begin() + end);
			return PtsEvaluateLine(stack, PtsMakeLine(line, span, wordSpacing), ctx, &candidate);
		};
		paragraph.finish = [stack](const PtsEvaluation& evaluation) { return PtsFinishLine(stack, evaluation); };
		paragraph.next = [](int slot, int end) { return slot + 1; };
		paragraph.maySkip = [](int slot) { return false; };
		paragraph.overflow = [paragraph](int from, const PtsSpan& span) { return paragraph.ends(from)[0]; };
		return paragraph;
	}

	/** The single-line composer's lines, as PtsLineBreaker's ChooseBreak sets them: evaluated as PtsBestLine asks. */
	int SingleLines(const PtsParagraph& paragraph)
	{
		PtsLineStart at;
		int lines = 0;
		for (int from = 0, slot = 0; from < paragraph.count; slot++, lines++)
		{
			const std::vector<int> ends = paragraph.ends(from);
			const PtsSpan span = paragraph.span(from, slot, at);
			std::vector<std::unique_ptr<PtsEvaluation>> evaluations(ends.size());
			const auto evaluate = [&](int n) -> const PtsEvaluation&
			{
				if (evaluations[n] == nullptr)
				{
					evaluations[n].reset(new PtsEvaluation(paragraph.evaluate(from, ends[n], slot, span, at)));
				}
				return *evaluations[n];
			};
			const int best = PtsBestLine(static_cast<int>(ends.size()), [&](int n) { return paragraph.naturalWidth(from, ends[n]); },
										 span.x1 - span.x0, evaluate);
			const int end = best < 0 ? paragraph.overflow(from, span) : ends[best];
			at.lineState = best < 0 ? paragraph.finish(paragraph.evaluate(from, end, slot, span, at)) : paragraph.finish(evaluate(best));
			at.lineIndex++;
			from = end;
		}
		return lines;
	}

	template <typename F>
	double Milliseconds(int runs, F f)
	{
		const auto start = std::chrono::steady_clock::now();
		for (int i = 0; i < runs; i++)
		{
			f();
		}
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / runs;
	}

	std::string gOnly;

	void Bench(const std::string& name, const PtsModifierStack& stack, int runs)
	{
		// "=name" for that stack alone.
		if (!gOnly.empty() && gOnly[0] == '=' ? name != gOnly.substr(1) : name.find(gOnly) == std::string::npos)
		{
			return;
		}
		const std::shared_ptr<const std::u16string> text = std::make_shared<std::u16string>(kText, kText + std::strlen(kText));
		Counts single;
		Counts total;
		Counts measured;
		Fast fast;
		const PtsParagraph forSingle = Paragraph(text, stack, 250.0, single);
		const PtsParagraph forTotal = Paragraph(text, stack, 250.0, total);
		const PtsParagraph forFast = Paragraph(text, stack, 250.0, measured, &fast);
		int lines = 0;
		const double singleMs = Milliseconds(runs, [&] { lines = SingleLines(forSingle); });
		const double totalMs = Milliseconds(runs, [&] { PtsBreakParagraph(forTotal); });
		// The paragraph composer with lines from totals: making them, then composing.
		PtsJustification justification;
		justification.wordSpacing.min = 0.8;
		justification.wordSpacing.max = 1.33;
		const std::vector<PtsSolverItem> items = Items(*text);
		PtsLineContext paragraphCtx;
		paragraphCtx.text = text.get();
		paragraphCtx.style.fontSize = 10.0;
		paragraphCtx.style.autoLeading = true;
		paragraphCtx.style.wordSpacing = justification.wordSpacing;
		const bool applies = PtsFastLines::Applies(stack);
		int fromTotals = 0;
		std::vector<PtsBreak> fastBreaks;
		const double fastMs = Milliseconds(runs, [&]
		{
			fast.reset(applies ? new PtsFastLines(stack, items, justification, paragraphCtx) : nullptr);
			fastBreaks = PtsBreakParagraph(forFast);
			fromTotals = fast != nullptr ? fast->measured : 0;
		});
		// After the paragraph: its lines set again, then placeLine and paragraphEnd, as PtsParagraphComposed does.
		const std::vector<PtsBreak> breaks = PtsBreakParagraph(forTotal);
		const double endMs = Milliseconds(runs, [&]
		{
			std::vector<PtsEvaluation> set;
			PtsLineStart at;
			int from = 0;
			for (const PtsBreak& line : breaks)
			{
				set.push_back(forTotal.evaluate(from, line.end, line.slot, line.span, at));
				at.lineState = forTotal.finish(set.back());
				at.lineIndex++;
				from = line.end;
			}
			PtsFinishParagraph(stack, set, PtsState());
		});
		std::printf("%-26s %3d lines   single-line %8.3f ms (%4d evaluations)   paragraph %8.3f ms (%5d evaluations)   end %7.3f ms\n",
					name.c_str(), lines, singleMs, single.evaluations / runs, totalMs, total.evaluations / runs, endMs);
		std::printf("%-26s spans: %d single-line, %d paragraph\n", "", single.spans / runs, total.spans / runs);
		bool same = fastBreaks.size() == breaks.size();
		for (size_t n = 0; same && n < breaks.size(); n++)
		{
			same = fastBreaks[n].end == breaks[n].end;
		}
		std::printf("%-26s from totals: paragraph %8.3f ms (%5d measured), %.1f× faster, %s\n", "", fastMs, fromTotals,
					fastMs > 0 ? totalMs / fastMs : 0.0, applies ? (same ? "same breaks" : "BREAKS DIFFER") : "needs lines built");
	}
}

int main(int argc, char** argv)
{
	if (argc < 2)
	{
		std::printf("usage: PtsBench <modifiers folder> [runs] [only stacks named with this]\n");
		return 2;
	}
	const int runs = argc > 2 ? std::atoi(argv[2]) : 5;
	// Only the stacks whose names have this in them, if given.
	gOnly = argc > 3 ? argv[3] : "";
	std::string error;
	const std::shared_ptr<PtsScriptHost> host = PtsScriptHost::Load(
		argv[1], [](const std::string& message) { std::printf("  %s\n", message.c_str()); }, error);
	if (host == nullptr)
	{
		std::printf("load: %s\n", error.c_str());
		return 1;
	}
	std::printf("%zu characters, 250 wide, %d runs each\n", std::strlen(kText), runs);
	Bench("left (none)", {}, runs);
	Bench("justify, C++", {PtsFindModifier("justify")}, runs);
	Bench("semi-justify, C++", {PtsFindModifier("semi-justify")}, runs);
	for (const std::string& id : host->GetIDs())
	{
		std::shared_ptr<const PtsModifier> modifier = host->Find(id, "", error);
		if (modifier == nullptr)
		{
			std::printf("%-26s %s\n", id.c_str(), error.c_str());
			continue;
		}
		Bench(id, {modifier}, runs);
	}
	std::shared_ptr<const PtsModifier> semi = host->Find("semi-justify", "", error);
	std::shared_ptr<const PtsModifier> relativeIndent = host->Find("relative-indent", "", error);
	Bench("semi-justify + relative-indent", {semi, relativeIndent}, runs);
	return 0;
}

// End, PtsBench.cpp.
