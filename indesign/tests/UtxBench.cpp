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

#include "UtxEngine.h"
#include "UtxFast.h"
#include "UtxScript.h"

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
	std::vector<UtxSolverItem> Items(const std::u16string& text)
	{
		std::vector<UtxSolverItem> items;
		for (size_t k = 0; k < text.size(); k++)
		{
			UtxSolverItem item;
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
	typedef std::unique_ptr<UtxFastLines> Fast;

	UtxParagraph Paragraph(const std::shared_ptr<const std::u16string>& text, const UtxModifierStack& stack, double width,
						   Counts& counts, Fast* fast = nullptr)
	{
		const std::vector<UtxSolverItem> items = Items(*text);
		const int count = static_cast<int>(items.size());
		UtxWordSpacing wordSpacing;
		wordSpacing.min = 0.8;
		wordSpacing.desired = 1.0;
		wordSpacing.max = 1.33;
		UtxParagraph paragraph;
		paragraph.count = count;
		paragraph.sharesAcrossLines = UtxSharesAcrossLines(stack);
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
		paragraph.span = [items, stack, width, text, &counts](int from, int slot, const UtxLineStart& at)
		{
			counts.spans++;
			UtxLineContext ctx;
			ctx.span.x1 = width;
			ctx.text = text.get();
			ctx.lineIndex = at.lineIndex;
			ctx.lineState = at.lineState;
			const std::vector<UtxSolverItem> remaining(items.begin() + from, items.end());
			return UtxLineSpan(stack, ctx.span, remaining, ctx);
		};
		paragraph.evaluate = [items, stack, count, text, wordSpacing, &counts, fast](int from, int end, int slot, const UtxSpan& span,
																					 const UtxLineStart& at)
		{
			counts.evaluations++;
			UtxLineContext ctx;
			ctx.span = span;
			ctx.isLastLine = end == count;
			ctx.text = text.get();
			ctx.lineIndex = at.lineIndex;
			ctx.lineState = at.lineState;
			UtxBreakCandidate candidate;
			candidate.kind = end == count ? UtxBreakCandidate::kEnd : UtxBreakCandidate::kSpace;
			candidate.end = end;
			candidate.charIndex = end;
			UtxEvaluation measured;
			if (fast != nullptr && *fast != nullptr && (*fast)->Measure(from, end, {}, ctx, candidate, 0.0, measured))
			{
				return measured;
			}
			const std::vector<UtxSolverItem> line(items.begin() + from, items.begin() + end);
			return UtxEvaluateLine(stack, UtxMakeLine(line, span, wordSpacing), ctx, &candidate);
		};
		paragraph.finish = [stack](const UtxEvaluation& evaluation) { return UtxFinishLine(stack, evaluation); };
		paragraph.next = [](int slot, int end) { return slot + 1; };
		paragraph.maySkip = [](int slot) { return false; };
		paragraph.overflow = [paragraph](int from, const UtxSpan& span) { return paragraph.ends(from)[0]; };
		return paragraph;
	}

	/** The single-line composer's lines, as UtxLineBreaker's ChooseBreak sets them: evaluated as UtxBestLine asks. */
	int SingleLines(const UtxParagraph& paragraph)
	{
		UtxLineStart at;
		int lines = 0;
		for (int from = 0, slot = 0; from < paragraph.count; slot++, lines++)
		{
			const std::vector<int> ends = paragraph.ends(from);
			const UtxSpan span = paragraph.span(from, slot, at);
			std::vector<std::unique_ptr<UtxEvaluation>> evaluations(ends.size());
			const auto evaluate = [&](int n) -> const UtxEvaluation&
			{
				if (evaluations[n] == nullptr)
				{
					evaluations[n].reset(new UtxEvaluation(paragraph.evaluate(from, ends[n], slot, span, at)));
				}
				return *evaluations[n];
			};
			const int best = UtxBestLine(static_cast<int>(ends.size()), [&](int n) { return paragraph.naturalWidth(from, ends[n]); },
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

	void Bench(const std::string& name, const UtxModifierStack& stack, int runs)
	{
		if (name.find(gOnly) == std::string::npos)
		{
			return;
		}
		const std::shared_ptr<const std::u16string> text = std::make_shared<std::u16string>(kText, kText + std::strlen(kText));
		Counts single;
		Counts total;
		Counts measured;
		Fast fast;
		const UtxParagraph forSingle = Paragraph(text, stack, 250.0, single);
		const UtxParagraph forTotal = Paragraph(text, stack, 250.0, total);
		const UtxParagraph forFast = Paragraph(text, stack, 250.0, measured, &fast);
		int lines = 0;
		const double singleMs = Milliseconds(runs, [&] { lines = SingleLines(forSingle); });
		const double totalMs = Milliseconds(runs, [&] { UtxBreakParagraph(forTotal); });
		// The paragraph composer with lines from totals: making them, then composing.
		UtxJustification justification;
		justification.wordSpacing.min = 0.8;
		justification.wordSpacing.max = 1.33;
		const std::vector<UtxSolverItem> items = Items(*text);
		UtxLineContext paragraphCtx;
		paragraphCtx.text = text.get();
		const bool applies = UtxFastLines::Applies(stack);
		int fromTotals = 0;
		std::vector<UtxBreak> fastBreaks;
		const double fastMs = Milliseconds(runs, [&]
		{
			fast.reset(applies ? new UtxFastLines(stack, items, justification, paragraphCtx) : nullptr);
			fastBreaks = UtxBreakParagraph(forFast);
			fromTotals = fast != nullptr ? fast->measured : 0;
		});
		// After the paragraph: its lines set again, then placeLine and paragraphEnd, as UtxParagraphComposed does.
		const std::vector<UtxBreak> breaks = UtxBreakParagraph(forTotal);
		const double endMs = Milliseconds(runs, [&]
		{
			std::vector<UtxEvaluation> set;
			UtxLineStart at;
			int from = 0;
			for (const UtxBreak& line : breaks)
			{
				set.push_back(forTotal.evaluate(from, line.end, line.slot, line.span, at));
				at.lineState = forTotal.finish(set.back());
				at.lineIndex++;
				from = line.end;
			}
			UtxFinishParagraph(stack, set, UtxState());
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
		std::printf("usage: UtxBench <modifiers folder> [runs] [only stacks named with this]\n");
		return 2;
	}
	const int runs = argc > 2 ? std::atoi(argv[2]) : 5;
	// Only the stacks whose names have this in them, if given.
	gOnly = argc > 3 ? argv[3] : "";
	std::string error;
	const std::shared_ptr<UtxScriptHost> host = UtxScriptHost::Load(
		argv[1], [](const std::string& message) { std::printf("  %s\n", message.c_str()); }, error);
	if (host == nullptr)
	{
		std::printf("load: %s\n", error.c_str());
		return 1;
	}
	std::printf("%zu characters, 250 wide, %d runs each\n", std::strlen(kText), runs);
	Bench("left (none)", {}, runs);
	Bench("justify, C++", {UtxFindModifier("justify")}, runs);
	Bench("semi-justify, C++", {UtxFindModifier("semi-justify")}, runs);
	for (const std::string& id : host->GetIDs())
	{
		std::shared_ptr<const UtxModifier> modifier = host->Find(id, "", error);
		if (modifier == nullptr)
		{
			std::printf("%-26s %s\n", id.c_str(), error.c_str());
			continue;
		}
		Bench(id, {modifier}, runs);
	}
	std::shared_ptr<const UtxModifier> semi = host->Find("semi-justify", "", error);
	std::shared_ptr<const UtxModifier> continueX = host->Find("continue-x", "", error);
	Bench("semi-justify + continue-x", {semi, continueX}, runs);
	return 0;
}

// End, UtxBench.cpp.
