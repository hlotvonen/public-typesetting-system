//========================================================================================
//
//  The engine's line loop, from the demo's engine.js: lines, modifiers, the
//  single-line composer's choice of break and the paragraph composer.
//
//========================================================================================

#include "UtxEngine.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <tuple>

#include "UtxJson.h"

namespace
{
	/** The order in which justification uses its means, as in InDesign:
		kashida, word spaces, letter spacing, the width axis, then glyph
		scaling. As engine.js's PRIORITY. */
	const int kPriorityKashida = -1;
	const int kPrioritySpace = 0;
	const int kPriorityLetter = 1;
	const int kPriorityWidth = 2;
	const int kPriorityScale = 3;

	/** The paragraph composer's demerits, TeX's: \linepenalty and \adjdemerits. */
	const double kLinePenalty = 10;
	const double kAdjacentDemerits = 10000;
	/** And TeX's \doublehyphendemerits and \finalhyphendemerits. */
	const double kDoubleHyphenDemerits = 10000;
	const double kFinalHyphenDemerits = 5000;
	/** How many shorter lines the paragraph composer tries after the longest one. */
	const int kShorterLines = 6;
	/** The paragraph composer drops a node whose demerits are this much worse
		than the best at the same break: more than the paragraph's own state
		can ever win back. As engine.js. */
	const double kPruneMargin = kAdjacentDemerits + kDoubleHyphenDemerits + kFinalHyphenDemerits;
	/** And keeps at most this many nodes at each break, the best: a
		heuristic, as engine.js's MAX_NODES, which keeps a paragraph whose
		lines' state multiplies its nodes (kashida, line state) bounded. */
	const size_t kMaxNodes = 8;

	/** Sum of item widths, with each expansion at its natural width, trailing
		spaces excluded. */
	double NaturalWidth(const std::vector<UtxSolverItem>& items, const std::vector<UtxExpansion>& expansions)
	{
		int last = static_cast<int>(items.size()) - 1;
		while (last >= 0 && items[last].isSpace)
		{
			last--;
		}
		double width = 0.0;
		for (int k = 0; k <= last; k++)
		{
			width += items[k].width;
		}
		for (const UtxExpansion& e : expansions)
		{
			for (int j = 1; j <= e.count; j++)
			{
				width -= items[e.after + j].width;
			}
			width += e.natural;
		}
		return width;
	}

	/** The line's word spaces, each with limits: how far the paragraph's word
		spacing lets it shrink and stretch. */
	std::vector<UtxExpansion> WordSpaces(const std::vector<UtxSolverItem>& items, const UtxWordSpacing& wordSpacing)
	{
		std::vector<UtxExpansion> expansions = UtxFindExpansions(items, wordSpacing.desired);
		for (UtxExpansion& e : expansions)
		{
			const double space = wordSpacing.desired > 0.0 ? e.natural / wordSpacing.desired : 0.0;
			e.priority = kPrioritySpace;
			e.limits.set = true;
			e.limits.shrink = space * std::max(wordSpacing.desired - wordSpacing.min, 0.0);
			e.limits.stretch = space * std::max(wordSpacing.max - wordSpacing.desired, 0.0);
		}
		return expansions;
	}

	bool UsesLetterSpacing(const UtxLetterSpacing& letterSpacing)
	{
		return letterSpacing.min != 0.0 || letterSpacing.desired != 0.0 || letterSpacing.max != 0.0;
	}

	bool UsesGlyphScaling(const UtxGlyphScaling& glyphScaling)
	{
		return glyphScaling.min != 1.0 || glyphScaling.desired != 1.0 || glyphScaling.max != 1.0;
	}

	/** Between two letters, each in the unit of the letter before it: its
		font's space width. Not after a space, nor before one or an item of
		no width (a ligature's later characters), nor beside an anchored
		object, nor between the lead and its own space. engine.js's letterSpaces. */
	std::vector<UtxExpansion> LetterSpaces(const std::vector<UtxSolverItem>& items, const UtxLetterSpacing& letterSpacing,
										   int leadLength)
	{
		std::vector<UtxExpansion> expansions;
		for (int k = 0; k + 1 < static_cast<int>(items.size()); k++)
		{
			const UtxSolverItem& a = items[k];
			const UtxSolverItem& b = items[k + 1];
			if (a.isSpace || b.isSpace || a.isBox || b.isBox || b.width == 0.0 || k == leadLength - 1 || (a.joining && b.joining))
			{
				continue;
			}
			UtxExpansion e;
			e.after = k;
			e.count = 0;
			e.kind = UtxExpansion::kLetter;
			e.natural = letterSpacing.desired * a.unit;
			e.priority = kPriorityLetter;
			e.limits.set = true;
			e.limits.shrink = std::max(letterSpacing.desired - letterSpacing.min, 0.0) * a.unit;
			e.limits.stretch = std::max(letterSpacing.max - letterSpacing.desired, 0.0) * a.unit;
			expansions.push_back(e);
		}
		return expansions;
	}

	/** Each glyph as an expansion holding itself: a width axis part, which
		stays at its natural width until the plug-in has the width axis, then
		a glyph scaling part. engine.js's glyphExpansions. */
	std::vector<UtxExpansion> GlyphExpansions(const std::vector<UtxSolverItem>& items, const UtxGlyphScaling& glyphScaling)
	{
		std::vector<UtxExpansion> expansions;
		for (int k = 0; k < static_cast<int>(items.size()); k++)
		{
			const UtxSolverItem& item = items[k];
			if (item.isSpace || item.isBox || item.width == 0.0)
			{
				continue;
			}
			UtxExpansion e;
			e.after = k - 1;
			e.count = 1;
			e.kind = UtxExpansion::kGlyph;
			e.natural = item.width * glyphScaling.desired;
			e.priority = kPriorityWidth;
			UtxExpansionPart scale;
			scale.priority = kPriorityScale;
			e.more.push_back(scale);
			e.limits.set = true;
			UtxExpansionPart limit;
			limit.priority = kPriorityScale;
			limit.shrink = item.width * std::max(glyphScaling.desired - glyphScaling.min, 0.0);
			limit.stretch = item.width * std::max(glyphScaling.max - glyphScaling.desired, 0.0);
			e.limits.more.push_back(limit);
			expansions.push_back(e);
		}
		return expansions;
	}

	/** A kashida before each item that may take one (UtxSolverItem::kashida),
		if the item before it is on the line too: nothing at first, stretching
		up to max ems of the letter's size, before word spaces do; and one
		inside each ligature a modifier may break (ligatureKashida), which
		stretches only if one does. engine.js's kashidas. */
	std::vector<UtxExpansion> Kashidas(const std::vector<UtxSolverItem>& items, const UtxKashida& kashida, int leadLength)
	{
		std::vector<UtxExpansion> expansions;
		for (int k = leadLength + 1; k < static_cast<int>(items.size()); k++)
		{
			if ((!items[k].kashida && !items[k].ligatureKashida) || items[k].charIndex < 0)
			{
				continue;
			}
			UtxExpansion e;
			e.after = k - 1;
			e.count = 0;
			e.kind = UtxExpansion::kKashida;
			e.priority = kPriorityKashida;
			e.em = items[k].size;
			// None with the paragraph's kashida off, unless a modifier gives it one.
			e.limits.set = true;
			e.ligature = items[k].ligatureKashida && !items[k].kashida;
			e.ligatureWidth = e.ligature ? items[k].ligatureWidth : 0.0;
			e.fallback = items[k].kashidaFallback;
			e.limits.stretch = kashida.enabled && !e.ligature ? kashida.max * items[k].size : 0.0;
			expansions.push_back(e);
		}
		return expansions;
	}

	/** A space between words, as opposed to letter spacing or a glyph's own
		expansion. */
	bool IsWordSpace(const UtxExpansion& expansion)
	{
		return expansion.kind == UtxExpansion::kSpace || expansion.kind == UtxExpansion::kSentence;
	}

	/** Index of the last end whose natural width is at most width, or 0. */
	int GuessIndex(int count, const std::function<double(int)>& naturalWidth, double width)
	{
		int low = 0;
		int high = count - 1;
		int guess = 0;
		while (low <= high)
		{
			const int mid = (low + high) / 2;
			if (naturalWidth(mid) <= width)
			{
				guess = mid;
				low = mid + 1;
			}
			else
			{
				high = mid - 1;
			}
		}
		return guess;
	}

	/** Walks from the guess to the last end that fits before the fit result
		changes, assuming fit is monotonic in line length. -1 if none fits. */
	int LongestFitting(int count, const std::function<bool(int)>& fits, int guess)
	{
		if (fits(guess))
		{
			int n = guess;
			while (n + 1 < count && fits(n + 1))
			{
				n++;
			}
			return n;
		}
		for (int n = guess - 1; n >= 0; n--)
		{
			if (fits(n))
			{
				return n;
			}
		}
		return -1;
	}

	/** A line the paragraph composer considers: its end and what it costs,
		or a slot left empty. */
	struct TentativeLine
	{
		int end;
		double cost;
		double penalty;
		int fitness;
		bool skip;
		/** It ends at a hyphen. */
		bool hyphen;
		/** The next line's line state. */
		UtxState lineState;
		/** The slot it went in, and its span there. */
		int slot;
		UtxSpan span;
	};

	/** A tentative line evaluated, and the next line's line state after it,
		worked out the first time it's asked for. */
	struct EvaluatedLine
	{
		UtxEvaluation evaluation;
		bool finished = false;
		UtxState next;
	};

	/** The tentative lines from one position, evaluated once for every node
		there that may share them (UtxParagraph::sharesAcrossLines): by end,
		span, line state and whether it's the paragraph's first line. */
	typedef std::map<std::tuple<int, double, double, UtxState, bool>, std::shared_ptr<EvaluatedLine>> SharedLines;

	std::shared_ptr<EvaluatedLine> Evaluate(const UtxParagraph& paragraph, SharedLines* shared, int from, int end, int slot,
											 const UtxSpan& span, const UtxLineStart& at)
	{
		if (shared == nullptr)
		{
			std::shared_ptr<EvaluatedLine> line = std::make_shared<EvaluatedLine>();
			line->evaluation = paragraph.evaluate(from, end, slot, span, at);
			return line;
		}
		const std::tuple<int, double, double, UtxState, bool> key(end, span.x0, span.x1, at.lineState, at.lineIndex == 0);
		SharedLines::iterator found = shared->find(key);
		if (found == shared->end())
		{
			found = shared->emplace(key, Evaluate(paragraph, nullptr, from, end, slot, span, at)).first;
		}
		return found->second;
	}

	UtxState NextState(const UtxParagraph& paragraph, EvaluatedLine& line)
	{
		if (!line.finished)
		{
			line.next = paragraph.finish ? paragraph.finish(line.evaluation) : UtxState();
			line.finished = true;
		}
		return line.next;
	}

	/** The tentative lines the paragraph composer considers from one break:
		the longest that fits and up to kShorterLines shorter ones, those with
		a cost within tolerance at an allowed break. Forbidden breaks don't
		count toward them, so a modifier that forbids every break near the
		span's width (a limit on characters) gets the allowed ones before.
		If none is within tolerance, all of them, as in TeX's final pass; if
		every break is forbidden, the longest. If none fits, the slot left
		empty where it may be, else the line that overflows. A line taller than its slot's row
		was asked for is fitted again where paragraph.refit says. A line that
		dropped pins (semi-justify's ragged lines) isn't one if a longer
		allowed line costs no more: pins are dropped when longer lines are
		worse, as a one-word line can be beside one stretched far, not to cut
		a line short, with room for more words, so that fewer lines are
		ragged. engine.js's linesFrom. Lines are evaluated through shared, if
		not null. */
	std::vector<TentativeLine> LinesFrom(const UtxParagraph& paragraph, int from, int slot, const UtxLineStart& at,
										 SharedLines* shared)
	{
		// No hyphen once the lines before reach the limit.
		std::vector<int> ends = paragraph.ends(from);
		if (paragraph.isHyphen && paragraph.hyphenLimit > 0 && at.hyphens >= paragraph.hyphenLimit)
		{
			ends.erase(std::remove_if(ends.begin(), ends.end(), [&paragraph](int end) { return paragraph.isHyphen(end); }),
					   ends.end());
		}
		const int count = static_cast<int>(ends.size());
		const UtxSpan span = paragraph.span(from, slot, at);
		// Each tentative line, the slot and span it went in, and whether it
		// fits there: not if it may not go in the slot (refit). The line may
		// be shared, so that's kept here.
		struct Fitted
		{
			std::shared_ptr<EvaluatedLine> line;
			int slot;
			UtxSpan span;
			bool fits;
		};
		std::map<int, Fitted> evaluations;
		const auto fitted = [&](int n) -> Fitted&
		{
			std::map<int, Fitted>::iterator found = evaluations.find(n);
			if (found == evaluations.end())
			{
				Fitted line{Evaluate(paragraph, shared, from, ends[n], slot, span, at), slot, span, true};
				for (int retry = 0; paragraph.refit && retry < 2; retry++)
				{
					int to = line.slot;
					if (!paragraph.refit(line.slot, from, ends[n], &to))
					{
						line.fits = false;
						break;
					}
					if (to == line.slot)
					{
						break;
					}
					line.slot = to;
					line.span = paragraph.span(from, to, at);
					line.line = Evaluate(paragraph, shared, from, ends[n], to, line.span, at);
				}
				line.fits = line.fits && line.line->evaluation.fits;
				found = evaluations.emplace(n, line).first;
			}
			return found->second;
		};
		const auto evaluate = [&](int n) -> const UtxEvaluation& { return fitted(n).line->evaluation; };
		const auto fits = [&fitted](int n) { return fitted(n).fits; };
		const auto naturalWidth = [&](int n) { return paragraph.naturalWidth(from, ends[n]); };
		const int longest = count == 0 ? -1 : LongestFitting(count, fits, GuessIndex(count, naturalWidth, span.x1 - span.x0));
		if (longest < 0)
		{
			if (paragraph.maySkip(slot))
			{
				return {TentativeLine{from, 0.0, 0.0, 1, true, false, at.lineState, slot, span}};
			}
			const int end = std::max(paragraph.overflow(from, span), from + 1);
			const std::shared_ptr<EvaluatedLine> overflow = Evaluate(paragraph, shared, from, end, slot, span, at);
			return {TentativeLine{end, overflow->evaluation.solution.cost.total, 0.0, overflow->evaluation.solution.fitness, false,
								  paragraph.isHyphen && paragraph.isHyphen(end), NextState(paragraph, *overflow), slot, span}};
		}
		const auto line = [&](int n)
		{
			Fitted& f = fitted(n);
			const UtxEvaluation& e = f.line->evaluation;
			return TentativeLine{ends[n], e.solution.cost.total, e.penalty, e.solution.fitness, false,
								 paragraph.isHyphen && paragraph.isHyphen(ends[n]), NextState(paragraph, *f.line), f.slot, f.span};
		};
		std::vector<TentativeLine> accepted;
		std::vector<TentativeLine> fitting;
		for (int n = longest, allowed = 0; n >= 0 && allowed <= kShorterLines; n--)
		{
			if (!fits(n))
			{
				break;
			}
			if (!evaluate(n).allowed)
			{
				continue;
			}
			allowed++;
			const UtxSolution& solution = evaluate(n).solution;
			if (!solution.dropped.empty() &&
				std::any_of(fitting.begin(), fitting.end(),
							[&solution](const TentativeLine& longer) { return longer.cost <= solution.cost.total; }))
			{
				continue;
			}
			fitting.push_back(line(n));
			if (fitting.back().cost <= paragraph.tolerance)
			{
				accepted.push_back(fitting.back());
			}
			else if (!accepted.empty())
			{
				break; // shorter lines only get looser
			}
		}
		if (!accepted.empty())
		{
			return accepted;
		}
		return !fitting.empty() ? fitting : std::vector<TentativeLine>{line(longest)};
	}

	/** Justifies with everything the paragraph's justification settings
		allow. When all are at their maximum, word spaces stretch further
		without limit. The line is pinned at both ends; the last line isn't,
		so it follows align, flush left by default. modifiers/justify.js. */
	class Justify : public UtxModifier
	{
	public:
		/** @param lastLine IN kTrue to justify the last line too, as InDesign's Justify All Lines. */
		explicit Justify(bool lastLine = false) : fLastLine(lastLine) {}

		const char* GetID() const override { return fLastLine ? "justify-all" : "justify"; }

		void Glue(UtxExpansion& space, const UtxLineContext& ctx) const override
		{
			UtxApplyLimits(space);
			if (IsWordSpace(space))
			{
				space.overstretch = true;
			}
		}

		void Pins(const UtxLightLine& line, const UtxLineContext& ctx, std::vector<UtxPinGroup>& groups) const override
		{
			UtxPinGroup pins;
			if (!ctx.isLastLine || fLastLine)
			{
				UtxPin start;
				start.at = UtxPin::kStart;
				start.x = line.span.x0;
				UtxPin end;
				end.at = UtxPin::kEnd;
				end.x = line.span.x1;
				pins.push_back(start);
				pins.push_back(end);
			}
			groups.push_back(pins);
		}

	private:
		const bool fLastLine;
	};

	/** Semi-justification. Word spaces may shrink and stretch within the
		paragraph's justification settings. A line is justified only if that's
		enough; otherwise its pins are dropped and it stays ragged at the
		desired spacing. The last line is never stretched, only shrunk if it
		has to be. modifiers/semi-justify.js. */
	class SemiJustify : public UtxModifier
	{
	public:
		const char* GetID() const override { return "semi-justify"; }

		void Glue(UtxExpansion& space, const UtxLineContext& ctx) const override
		{
			UtxApplyLimits(space, true, !ctx.isLastLine);
		}

		void Pins(const UtxLightLine& line, const UtxLineContext& ctx, std::vector<UtxPinGroup>& groups) const override
		{
			Justify().Pins(line, ctx, groups);
		}
	};

	/** Centers lines no pin holds. modifiers/center.js. */
	class Center : public UtxModifier
	{
	public:
		const char* GetID() const override { return "center"; }

		bool HasPins() const override { return false; }

		bool Align(const UtxLightLine& line, const UtxLineContext& ctx, double* align) const override
		{
			*align = 0.5;
			return true;
		}
	};

	/** Sets lines no pin holds flush right. Only for InDesign's alignment
		(UtxAlignmentStack): the demo has no such modifier. */
	class FlushRight : public UtxModifier
	{
	public:
		const char* GetID() const override { return "flush-right"; }

		bool HasPins() const override { return false; }

		bool Align(const UtxLightLine& line, const UtxLineContext& ctx, double* align) const override
		{
			*align = 1.0;
			return true;
		}
	};
}

std::shared_ptr<const UtxModifier> UtxFindModifier(const std::string& id)
{
	static const std::vector<std::shared_ptr<const UtxModifier>> modifiers = {
		std::make_shared<Center>(),
		std::make_shared<Justify>(),
		std::make_shared<SemiJustify>(),
	};
	for (const std::shared_ptr<const UtxModifier>& modifier : modifiers)
	{
		if (id == modifier->GetID())
		{
			return modifier;
		}
	}
	return nullptr;
}

UtxModifierStack UtxAlignmentStack(UtxAlignment alignment)
{
	static const std::shared_ptr<const UtxModifier> justify = std::make_shared<Justify>();
	static const std::shared_ptr<const UtxModifier> justifyAll = std::make_shared<Justify>(true);
	static const std::shared_ptr<const UtxModifier> center = std::make_shared<Center>();
	static const std::shared_ptr<const UtxModifier> flushRight = std::make_shared<FlushRight>();
	switch (alignment)
	{
	case kUtxAlignCenter:
		return {center};
	case kUtxAlignRight:
		return {flushRight};
	case kUtxAlignJustifyLeft:
		return {justify};
	case kUtxAlignJustifyCenter:
		return {justify, center};
	case kUtxAlignJustifyRight:
		return {justify, flushRight};
	case kUtxAlignJustifyAll:
		return {justifyAll};
	case kUtxAlignLeft:
		break;
	}
	return {};
}

void UtxApplyLimits(UtxExpansion& expansion, bool shrink, bool stretch)
{
	const UtxExpansionLimits& limits = expansion.limits;
	if (!limits.set)
	{
		return;
	}
	if (shrink)
	{
		expansion.shrink = limits.shrink;
	}
	if (stretch)
	{
		expansion.stretch = limits.stretch;
	}
	if (!limits.more.empty())
	{
		std::vector<UtxExpansionPart> more;
		for (size_t n = 0; n < limits.more.size(); n++)
		{
			UtxExpansionPart part;
			part.priority = limits.more[n].priority;
			part.shrink = shrink ? limits.more[n].shrink : (n < expansion.more.size() ? expansion.more[n].shrink : 0.0);
			part.stretch = stretch ? limits.more[n].stretch : (n < expansion.more.size() ? expansion.more[n].stretch : 0.0);
			more.push_back(part);
		}
		expansion.more = more;
	}
}

UtxSolverLine UtxMakeLine(const std::vector<UtxSolverItem>& items, const UtxSpan& span, const UtxWordSpacing& wordSpacing,
						  const std::vector<UtxSolverItem>& lead, double leadSpace)
{
	UtxJustification justification;
	justification.wordSpacing = wordSpacing;
	return UtxMakeLine(items, span, justification, lead, leadSpace);
}

double UtxGlyphScale(const UtxSolution& solution, size_t index, double width, const UtxGlyphScaling& glyphScaling)
{
	const double byScale = index < solution.parts.size() && solution.parts[index].size() > 1 ? solution.parts[index][1] : 0.0;
	return width > 0.0 ? (width * glyphScaling.desired + byScale) / width : 1.0;
}

void UtxSetTabs(UtxSolverLine& line)
{
	line.tabPins.clear();
	line.leaders.clear();
	if (line.tabs == nullptr)
	{
		return;
	}
	std::vector<UtxSolverItem>& items = line.items;
	const int n = static_cast<int>(items.size());
	std::vector<int> tabs;
	for (int k = 0; k < n; k++)
	{
		if (items[k].isTab)
		{
			tabs.push_back(k);
		}
	}
	if (tabs.empty())
	{
		return;
	}
	// What the expansions before each item add, at natural spacing, over the
	// items they hold: an expansion after item a holding c is before a + c + 1.
	std::vector<double> added(n + 1, 0.0);
	for (const UtxExpansion& e : line.expansions)
	{
		double held = 0.0;
		for (int j = 1; j <= e.count && e.after + j < n; j++)
		{
			held += items[e.after + j].width;
		}
		const int before = std::max(e.after + e.count + 1, 0);
		if (before <= n)
		{
			added[before] += e.natural - held;
		}
	}
	int visibleEnd = n;
	while (visibleEnd > 0 && items[visibleEnd - 1].isSpace)
	{
		visibleEnd--;
	}
	const UtxTabs& stops = *line.tabs;
	// The first stop past offset: the table's, then every interval.
	const auto nextStop = [&stops](double offset, UtxTabStop& stop)
	{
		for (const UtxTabStop& candidate : stops.stops)
		{
			if (candidate.position > offset + 1e-6)
			{
				stop = candidate;
				return true;
			}
		}
		if (!(stops.interval > 0.0))
		{
			return false;
		}
		stop = UtxTabStop();
		stop.position = (std::floor(offset / stops.interval + 1e-6) + 1.0) * stops.interval;
		return true;
	};
	for (size_t t = 0; t < tabs.size(); t++)
	{
		const int tab = tabs[t];
		items[tab].width = 0.0;
		const int from = tab + 1;
		if (t + 1 == tabs.size() && from >= visibleEnd)
		{
			continue; // ending the line, trailing as spaces do: no width, no pin
		}
		// Where each item from the line's start starts, with the tabs before set.
		std::vector<double> x(n + 1, line.span.x0 + added[0]);
		for (int k = 0; k < n; k++)
		{
			x[k + 1] = x[k] + items[k].width + added[k + 1];
		}
		const double start = x[tab];
		// The text after it, up to the next tab or the line's end.
		const int to = t + 1 < tabs.size() ? tabs[t + 1] : visibleEnd;
		const double text = x[to] - x[from];
		// Its stop: the first past it the text fits before, in the span.
		UtxTabStop stop;
		bool placed = false;
		bool toEnd = items[tab].tabToEnd;
		for (double offset = start - stops.origin; toEnd || nextStop(offset, stop); offset = stop.position)
		{
			if (toEnd)
			{
				stop = UtxTabStop();
				stop.position = line.span.x1 - stops.origin;
				stop.align = UtxTabStop::kRight;
				toEnd = false;
			}
			const double at = stops.origin + stop.position;
			if (at > line.span.x1 + 1e-6)
			{
				break;
			}
			double before = 0.0; // of the text, before where it goes at the stop
			switch (stop.align)
			{
			case UtxTabStop::kLeft:
				break;
			case UtxTabStop::kCenter:
				before = text / 2.0;
				break;
			case UtxTabStop::kRight:
				before = text;
				break;
			case UtxTabStop::kChar:
				before = text;
				for (int k = from; k < to; k++)
				{
					if (items[k].character == stop.alignOn)
					{
						before = x[k] - x[from];
						break;
					}
				}
				break;
			}
			if (at - before - start >= -1e-6)
			{
				items[tab].width = std::max(at - before - start, 0.0);
				placed = true;
				break;
			}
		}
		if (!placed)
		{
			items[tab].width = items[tab].unit; // past the span's end: a space of its font's
			continue;
		}
		// The tab itself, by its center (the solver's), holds both its edges;
		// the line's start is where the stops are measured from.
		UtxPin pin;
		pin.at = UtxPin::kItem;
		pin.index = tab;
		pin.x = start + items[tab].width / 2.0;
		pin.required = true;
		if (line.tabPins.empty())
		{
			UtxPin lineStart;
			lineStart.at = UtxPin::kStart;
			lineStart.x = line.span.x0;
			lineStart.required = true;
			line.tabPins.push_back(lineStart);
		}
		line.tabPins.push_back(pin);
		if (!stop.leader.empty())
		{
			line.leaders.emplace_back(tab, stop.leader);
		}
	}
}

UtxSolverLine UtxMakeLine(const std::vector<UtxSolverItem>& items, const UtxSpan& span, const UtxJustification& justification,
						  const std::vector<UtxSolverItem>& lead, double leadSpace)
{
	const UtxWordSpacing& wordSpacing = justification.wordSpacing;
	UtxSolverLine line;
	line.items = lead;
	for (UtxSolverItem& item : line.items)
	{
		item.charIndex = -1;
	}
	line.items.insert(line.items.end(), items.begin(), items.end());
	line.lead = static_cast<int>(lead.size());
	if (leadSpace > 0.0 || !lead.empty())
	{
		UtxExpansion indent;
		indent.after = line.lead - 1;
		indent.count = 0;
		indent.kind = UtxExpansion::kIndent;
		indent.natural = std::max(leadSpace, 0.0);
		line.expansions.push_back(indent);
	}
	const std::vector<UtxExpansion> spaces = WordSpaces(line.items, wordSpacing);
	line.expansions.insert(line.expansions.end(), spaces.begin(), spaces.end());
	if (UsesLetterSpacing(justification.letterSpacing))
	{
		const std::vector<UtxExpansion> letters = LetterSpaces(line.items, justification.letterSpacing, line.lead);
		line.expansions.insert(line.expansions.end(), letters.begin(), letters.end());
	}
	if (UsesGlyphScaling(justification.glyphScaling))
	{
		const std::vector<UtxExpansion> glyphs = GlyphExpansions(line.items, justification.glyphScaling);
		line.expansions.insert(line.expansions.end(), glyphs.begin(), glyphs.end());
	}
	{
		// At every kashida point, as the demo makes them: with the
		// paragraph's kashida off, they stretch only if a modifier says so.
		const std::vector<UtxExpansion> kashidas = Kashidas(line.items, justification.kashida, line.lead);
		line.expansions.insert(line.expansions.end(), kashidas.begin(), kashidas.end());
	}
	line.span = span;
	if (justification.tabs != nullptr &&
		std::any_of(line.items.begin(), line.items.end(), [](const UtxSolverItem& item) { return item.isTab; }))
	{
		line.tabs = justification.tabs;
		UtxSetTabs(line);
	}
	line.naturalWidth = NaturalWidth(line.items, line.expansions);
	return line;
}

double UtxFirstBaseline(const UtxModifierStack& stack, double proposed, const UtxLineContext& ctx)
{
	double baseline = proposed;
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		double moved = baseline;
		if (modifier->FirstBaseline(moved, ctx) && std::isfinite(moved))
		{
			baseline = moved;
		}
	}
	return baseline;
}

bool UtxDirectionOf(const UtxModifierStack& stack, const UtxLineContext& ctx, UtxParagraphDirection& direction)
{
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		if (modifier->Direction(direction, ctx))
		{
			return true;
		}
	}
	return false;
}

bool UtxLeadOf(const UtxModifierStack& stack, const UtxLineContext& ctx, UtxLead& lead)
{
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		UtxLead defined;
		if (modifier->LineStart(defined, ctx) && (!defined.text.empty() || defined.space > 0.0))
		{
			lead = defined;
			lead.space = std::max(lead.space, 0.0);
			return true; // the earliest defined wins
		}
	}
	return false;
}

std::vector<int> UtxLineLevels(const UtxSolverLine& line, const UtxParagraphLevels& levels)
{
	const std::vector<UtxSolverItem>& items = line.items;
	const int count = static_cast<int>(items.size());
	const int base = levels.level;
	int visibleEnd = count;
	while (visibleEnd > 0 && items[visibleEnd - 1].isSpace)
	{
		visibleEnd--;
	}
	const auto known = [&levels](int charIndex)
	{
		return charIndex >= 0 && charIndex < static_cast<int>(levels.levels.size());
	};
	std::vector<int> level(count, -1);
	for (int k = 0; k < count; k++)
	{
		const int c = items[k].charIndex;
		if (known(c))
		{
			level[k] = levels.levels[c];
		}
		else if (k < line.lead || (k >= visibleEnd - line.tail && k < visibleEnd))
		{
			level[k] = base;
		}
	}
	for (int k = 0; k < count; k++)
	{
		if (level[k] < 0)
		{
			level[k] = k > 0 ? level[k - 1] : base;
		}
	}
	for (int k = count - 1; k >= 0; k--)
	{
		const int c = items[k].charIndex;
		const bool trailing = known(c) && c < static_cast<int>(levels.trailing.size()) && levels.trailing[c];
		if (!items[k].isSpace && !trailing)
		{
			break;
		}
		level[k] = base;
	}
	return level;
}

std::vector<int> UtxVisualOrder(const std::vector<int>& level, int base)
{
	int highest = base;
	for (int value : level)
	{
		highest = std::max(highest, value);
	}
	if (highest == base)
	{
		return {};
	}
	std::vector<int> order(level.size());
	for (size_t k = 0; k < order.size(); k++)
	{
		order[k] = static_cast<int>(k);
	}
	for (int at = highest; at > base; at--)
	{
		for (size_t v = 0; v < order.size(); v++)
		{
			if (level[order[v]] < at)
			{
				continue;
			}
			size_t end = v;
			while (end + 1 < order.size() && level[order[end + 1]] >= at)
			{
				end++;
			}
			std::reverse(order.begin() + v, order.begin() + end + 1);
			v = end;
		}
	}
	return order;
}

bool UtxSolveVisually(const UtxSolverLine& line, const std::vector<UtxPinGroup>& groups, bool isLastLine,
					  const std::vector<int>& order, const std::vector<int>& level, UtxSolution& solution)
{
	const int count = static_cast<int>(order.size());
	std::vector<int> at(count);
	for (int v = 0; v < count; v++)
	{
		at[order[v]] = v;
	}
	UtxSolverLine visual = line;
	for (int v = 0; v < count; v++)
	{
		visual.items[v] = line.items[order[v]];
	}
	for (UtxExpansion& e : visual.expansions)
	{
		int after = 0;
		if (e.count > 0)
		{
			int first = count;
			int last = -1;
			for (int j = 1; j <= e.count; j++)
			{
				first = std::min(first, at[e.after + j]);
				last = std::max(last, at[e.after + j]);
			}
			if (last - first + 1 != e.count)
			{
				return false;
			}
			after = first - 1;
		}
		else if (e.after < 0)
		{
			after = -1;
		}
		else if (e.after + 1 >= count)
		{
			after = at[e.after];
		}
		else
		{
			const int k = e.after;
			const int next = e.after + 1;
			if (std::abs(at[k] - at[next]) == 1)
			{
				after = std::min(at[k], at[next]);
			}
			else
			{
				const int low = level[k] <= level[next] ? k : next;
				const int high = level[k] <= level[next] ? next : k;
				after = at[high] > at[low] ? at[low] : at[low] - 1;
			}
		}
		e.after = after;
	}
	// Item pins by their items' places on the page; back to the items after.
	std::vector<UtxPinGroup> visualGroups = groups;
	for (UtxPinGroup& group : visualGroups)
	{
		for (UtxPin& pin : group)
		{
			if (pin.at == UtxPin::kItem && pin.index >= 0 && pin.index < count)
			{
				pin.index = at[pin.index];
			}
		}
	}
	solution = UtxSolve(visual, visualGroups, isLastLine);
	std::vector<double> xs(count, 0.0);
	for (int k = 0; k < count && at[k] < static_cast<int>(solution.xs.size()); k++)
	{
		xs[k] = solution.xs[at[k]];
	}
	solution.xs = xs;
	const auto back = [&order, count](std::vector<UtxPin>& pins)
	{
		for (UtxPin& pin : pins)
		{
			if (pin.at == UtxPin::kItem && pin.index >= 0 && pin.index < count)
			{
				pin.index = order[pin.index];
			}
		}
	};
	back(solution.kept);
	back(solution.dropped);
	solution.visual = true;
	return true;
}

namespace
{
	/** Calls visit(item, expansion, center) for every visible item and
		every expansion, in line order, center being its natural center from
		the line's first item; the other index -1. A glyph that is its own
		expansion is visited as the item, at that expansion's center.
		util.js's eachNaturalCenter. */
	void EachNaturalCenter(const UtxSolverLine& line, const std::function<void(int item, int expansion, double center)>& visit)
	{
		const std::vector<UtxSolverItem>& items = line.items;
		const std::vector<UtxExpansion>& expansions = line.expansions;
		// Expansions by the item before them, those holding fewer items first.
		std::vector<std::vector<int>> byAfter(items.size() + 1);
		for (int e = 0; e < static_cast<int>(expansions.size()); e++)
		{
			const int slot = expansions[e].after + 1;
			if (slot >= 0 && slot < static_cast<int>(byAfter.size()))
			{
				byAfter[slot].push_back(e);
			}
		}
		for (std::vector<int>& list : byAfter)
		{
			std::stable_sort(list.begin(), list.end(),
							 [&expansions](int a, int b) { return expansions[a].count < expansions[b].count; });
		}
		double x = 0.0;
		int covered = -1; // the last item inside an expansion so far
		for (int k = -1; k < static_cast<int>(items.size()); k++)
		{
			if (k > covered && k >= 0)
			{
				if (!items[k].isSpace)
				{
					visit(k, -1, x + items[k].width / 2.0);
				}
				x += items[k].width;
			}
			for (int e : byAfter[k + 1])
			{
				const UtxExpansion& expansion = expansions[e];
				if (expansion.kind == UtxExpansion::kGlyph)
				{
					visit(expansion.after + 1, -1, x + expansion.natural / 2.0);
				}
				else
				{
					visit(-1, e, x + expansion.natural / 2.0);
				}
				x += expansion.natural;
				covered = std::max(covered, expansion.after + expansion.count);
			}
		}
	}

	/** A letter for an anchor's match, its case folded unless it must match. */
	char32_t Folded(char32_t c, bool matchCase)
	{
		return matchCase ? c : static_cast<char32_t>(std::towlower(static_cast<wint_t>(c)));
	}

	/** The code point at text[c]: a surrogate pair's whole, a lone
		surrogate as it is. */
	char32_t CodePointAt(const std::u16string& text, int c)
	{
		const char32_t high = text[c];
		if (high >= 0xD800 && high < 0xDC00 && c + 1 < static_cast<int>(text.size()))
		{
			const char32_t low = text[c + 1];
			if (low >= 0xDC00 && low < 0xE000)
			{
				return 0x10000 + ((high - 0xD800) << 10) + (low - 0xDC00);
			}
		}
		return high;
	}

	/** Turns an anchor pin into a pin on what it holds on the line: of its
		word spaces, or its items with the letter, the one whose natural
		center is nearest the share pin.near of its natural width, the first
		of equals. One with nothing to hold is left as it is, which the
		solver doesn't hold. engine.js's anchoredOn. */
	void AnchorOn(const UtxSolverLine& line, const std::u16string* text, UtxPin& pin)
	{
		if (pin.at != UtxPin::kSpace && pin.at != UtxPin::kLetter)
		{
			return;
		}
		const bool spaces = pin.at == UtxPin::kSpace;
		if (!spaces && (pin.letter == 0 || text == nullptr))
		{
			return;
		}
		const char32_t target = Folded(pin.letter, pin.matchCase);
		const double near = std::isfinite(pin.near) ? std::min(std::max(pin.near, 0.0), 1.0) : 0.0;
		const double middle = line.naturalWidth * near;
		int best = -1;
		double bestDistance = kUtxInfinity;
		EachNaturalCenter(line, [&](int item, int expansion, double center) {
			bool matches = false;
			if (spaces)
			{
				const UtxExpansion* e = expansion >= 0 ? &line.expansions[expansion] : nullptr;
				matches = e != nullptr && e->count > 0 && line.items[e->after + 1].isSpace;
			}
			else if (item >= 0)
			{
				const int c = line.items[item].charIndex;
				matches = c >= 0 && c < static_cast<int>(text->size()) && Folded(CodePointAt(*text, c), pin.matchCase) == target;
			}
			if (!matches)
			{
				return;
			}
			const double distance = std::abs(center - middle);
			if (distance < bestDistance)
			{
				best = spaces ? expansion : item;
				bestDistance = distance;
			}
		});
		if (best >= 0)
		{
			pin.at = spaces ? UtxPin::kExpansion : UtxPin::kItem;
			pin.index = best;
		}
	}
}

unsigned long long UtxNewEvaluation()
{
	static std::atomic<unsigned long long> evaluations(0);
	return ++evaluations;
}

bool UtxIsLetter(const std::u16string& text, int c, char32_t letter, bool matchCase)
{
	return c >= 0 && c < static_cast<int>(text.size()) && Folded(CodePointAt(text, c), matchCase) == Folded(letter, matchCase);
}

void UtxGlueLine(const UtxModifierStack& stack, UtxSolverLine& line, const UtxLineContext& ctx)
{
	// Each space glued, knowing where it is in the text.
	for (UtxExpansion& e : line.expansions)
	{
		const int next = e.after + 1;
		e.charIndex = next < static_cast<int>(line.items.size()) ? line.items[next].charIndex : -1;
		e.unit = e.kind == UtxExpansion::kLetter && e.after >= 0 ? line.items[e.after].unit : 0.0;
	}
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		modifier->GlueEach(line.expansions, ctx);
	}
	// A kashida inside a ligature a hook breaks (unligate) holds the
	// unligated word's extra width from the start, so its tatweel grows from
	// nothing.
	for (UtxExpansion& e : line.expansions)
	{
		e.unligate = e.ligature && e.unligate;
		if (e.unligate)
		{
			e.natural = e.ligatureWidth;
		}
	}
	UtxSetTabs(line); // glue may change natural
	line.naturalWidth = NaturalWidth(line.items, line.expansions);
}

void UtxLightHooks(const UtxModifierStack& stack, UtxLightLine& light, const UtxLineContext& ctx, std::vector<UtxPinGroup>& groups,
				   bool withAlign)
{
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		UtxRag rag;
		if (!modifier->Rag(light, ctx, rag))
		{
			continue;
		}
		if (!std::isnan(rag.zone))
		{
			light.ragZone = rag.zone;
		}
		if (!std::isnan(rag.target))
		{
			light.ragTarget = rag.target;
		}
		if (rag.lastLine >= 0)
		{
			light.ragLastLine = rag.lastLine > 0;
		}
	}
	// Align after the rag hooks, as in the demo, where it's asked for when
	// first read: by pins, which see the rag settings, or for a line built.
	for (size_t n = 0; withAlign && n < stack.size(); n++)
	{
		double align = 0.0;
		if (stack[n]->Align(light, ctx, &align))
		{
			light.align = align;
			break; // the earliest defined value wins, as with pins
		}
	}
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		modifier->Pins(light, ctx, groups);
	}
}

void UtxBreakPenalty(const UtxModifierStack& stack, const UtxBreakCandidate& candidate, UtxEvaluation& evaluation)
{
	evaluation.penalty = candidate.penalty;
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		evaluation.penalty += modifier->BreakPenalty(candidate, evaluation.ctx);
	}
	evaluation.allowed = evaluation.penalty < kUtxForbidden;
}

UtxEvaluation UtxEvaluateLine(const UtxModifierStack& stack, const UtxSolverLine& line, const UtxLineContext& given,
							  const UtxBreakCandidate* candidate)
{
	UtxEvaluation evaluation;
	evaluation.ctx = given;
	evaluation.ctx.evaluation = UtxNewEvaluation();
	const UtxLineContext& ctx = evaluation.ctx;
	evaluation.line = line;
	UtxSolverLine& glued = evaluation.line;
	UtxGlueLine(stack, glued, ctx);

	// Its light line, for align, rag and pins.
	UtxLightLine light;
	light.span = glued.span;
	light.naturalWidth = glued.naturalWidth;
	for (const UtxExpansion& e : glued.expansions)
	{
		light.shrink += e.shrink;
		light.stretch += e.stretch;
		for (const UtxExpansionPart& part : e.more)
		{
			light.shrink += part.shrink;
			light.stretch += part.stretch;
		}
	}
	if (candidate != nullptr)
	{
		light.endChar = candidate->charIndex;
	}
	light.baseline = glued.baseline;
	std::vector<UtxPinGroup> groups;
	UtxLightHooks(stack, light, ctx, groups);
	glued.align = light.align;
	glued.ragZone = light.ragZone;
	glued.ragTarget = light.ragTarget;
	glued.ragLastLine = light.ragLastLine;
	for (UtxPinGroup& group : groups)
	{
		for (UtxPin& pin : group)
		{
			AnchorOn(glued, ctx.text, pin);
		}
	}
	if (!glued.tabPins.empty())
	{
		// The tabs' pins first; a modifier's that contradicts them is
		// dropped, as a preferred pin that can't be met is.
		for (UtxPinGroup& group : groups)
		{
			for (UtxPin& pin : group)
			{
				pin.required = false;
			}
		}
		groups.insert(groups.begin(), glued.tabPins);
	}
	bool solved = false;
	if (ctx.levels != nullptr)
	{
		const std::vector<int> level = UtxLineLevels(glued, *ctx.levels);
		const std::vector<int> order = UtxVisualOrder(level, ctx.levels->level);
		solved = !order.empty() && UtxSolveVisually(glued, groups, ctx.isLastLine, order, level, evaluation.solution);
	}
	if (!solved)
	{
		evaluation.solution = UtxSolve(glued, groups, ctx.isLastLine);
	}
	evaluation.fits = evaluation.solution.feasible;
	if (candidate != nullptr)
	{
		UtxBreakPenalty(stack, *candidate, evaluation);
	}
	return evaluation;
}

UtxSpan UtxLineSpan(const UtxModifierStack& stack, const UtxSpan& slot, const std::vector<UtxSolverItem>& remaining,
					const UtxLineContext& ctx)
{
	UtxSpan span = slot;
	UtxLineContext told = ctx;
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		told.span = span;
		UtxSpan narrowed = span;
		if (modifier->LineSpan(narrowed, remaining, told) && narrowed.x1 >= narrowed.x0)
		{
			span = narrowed;
		}
	}
	return span;
}

UtxState UtxFinishLine(const UtxModifierStack& stack, const UtxEvaluation& evaluation)
{
	std::vector<UtxState> results;
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		if (modifier->HasLineEnd())
		{
			results.push_back(modifier->LineEnd(evaluation, evaluation.ctx));
		}
	}
	return UtxMergeObjects(results);
}

void UtxPlaceLine(const UtxModifierStack& stack, UtxEvaluation& line)
{
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		if (modifier->HasPlaceLine())
		{
			modifier->PlaceLine(line, line.ctx);
		}
	}
}

UtxState UtxFinishParagraph(const UtxModifierStack& stack, std::vector<UtxEvaluation> lines, const UtxState& before)
{
	if (lines.empty())
	{
		return before;
	}
	for (UtxEvaluation& line : lines)
	{
		UtxPlaceLine(stack, line);
	}
	UtxLineContext ctx = lines.back().ctx;
	ctx.evaluation = 0; // not the last line's
	ctx.lineState = UtxFinishLine(stack, lines.back());
	ctx.state = before;
	ctx.isLastLine = true;
	std::vector<UtxState> results = {before};
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		if (modifier->HasParagraphEnd())
		{
			results.push_back(modifier->ParagraphEnd(lines, ctx));
		}
	}
	return UtxMergeObjects(results);
}

bool UtxHasParagraphState(const UtxModifierStack& stack)
{
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		if (modifier->HasParagraphEnd())
		{
			return true;
		}
	}
	return false;
}

bool UtxHasStyleRuns(const UtxModifierStack& stack)
{
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		if (modifier->HasStyleRuns())
		{
			return true;
		}
	}
	return false;
}

std::vector<UtxStyleRun> UtxRestyleRuns(const UtxModifierStack& stack, const std::vector<UtxStyleRun>& given, int length,
										const UtxLineContext& ctx)
{
	// Each character's run, from which the next modifier's runs take what they leave out.
	std::vector<UtxStyleRun> characters(std::max(length, 0));
	for (const UtxStyleRun& run : given)
	{
		for (int k = std::max(run.start, 0); k < std::min(run.end, length); k++)
		{
			characters[k] = run;
		}
	}
	const auto runsOf = [&characters, length]()
	{
		std::vector<UtxStyleRun> runs;
		for (int k = 0; k < length; k++)
		{
			const UtxStyleRun& c = characters[k];
			if (!runs.empty() && runs.back().fontSize == c.fontSize && runs.back().leading == c.leading &&
				runs.back().autoLeading == c.autoLeading)
			{
				runs.back().end = k + 1;
				continue;
			}
			UtxStyleRun run = c;
			run.start = k;
			run.end = k + 1;
			runs.push_back(run);
		}
		return runs;
	};
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		std::vector<UtxStyleRun> runs = runsOf();
		if (!modifier->HasStyleRuns() || !modifier->StyleRuns(runs, ctx))
		{
			continue;
		}
		std::vector<UtxStyleRun> next = characters;
		for (const UtxStyleRun& run : runs)
		{
			for (int k = std::max(run.start, 0); k < std::min(run.end, length); k++)
			{
				UtxStyleRun& c = next[k];
				const UtxStyleRun& before = characters[k];
				c.fontSize = run.fontSize > 0.0 ? run.fontSize : before.fontSize;
				const bool keepsLeading = run.leading <= 0.0 && !run.autoLeading;
				c.leading = keepsLeading ? before.leading : run.leading;
				c.autoLeading = keepsLeading ? before.autoLeading : run.autoLeading;
			}
		}
		characters = next;
	}
	return runsOf();
}

bool UtxHasLineState(const UtxModifierStack& stack)
{
	for (const std::shared_ptr<const UtxModifier>& modifier : stack)
	{
		if (modifier->HasLineEnd())
		{
			return true;
		}
	}
	return false;
}

bool UtxInHyphenationZone(const UtxEvaluation& line, double zone)
{
	if (zone <= 0.0 || !line.fits)
	{
		return false;
	}
	const double room = line.line.span.x1 - line.line.span.x0 - line.line.naturalWidth;
	if (room <= 0.0 || room >= zone)
	{
		return false;
	}
	double taken = 0.0;
	for (size_t e = 0; e < line.line.expansions.size() && e < line.solution.widths.size(); e++)
	{
		taken += line.solution.widths[e] - line.line.expansions[e].natural;
	}
	return taken < room / 2.0;
}

int UtxBestLine(int count, const std::function<double(int)>& naturalWidth, double width,
				const std::function<const UtxEvaluation&(int)>& evaluate)
{
	if (count <= 0)
	{
		return -1;
	}
	const auto fits = [&evaluate](int n) { return evaluate(n).fits; };
	const int longest = LongestFitting(count, fits, GuessIndex(count, naturalWidth, width));
	if (longest < 0)
	{
		return -1;
	}
	// The longest allowed break, and the allowed one before it.
	const auto allowedBelow = [&](int n)
	{
		while (n >= 0 && !(evaluate(n).fits && evaluate(n).allowed))
		{
			n--;
		}
		return n;
	};
	const int best = allowedBelow(longest);
	if (best < 0)
	{
		return longest;
	}
	const int before = allowedBelow(best - 1);
	const auto total = [&evaluate](int n) { return evaluate(n).solution.cost.total + evaluate(n).penalty; };
	return before >= 0 && total(before) < total(best) ? before : best;
}

bool UtxSharesAcrossLines(const UtxModifierStack& stack)
{
	// The modifiers in ../modifiers whose hooks read neither ctx.lineIndex
	// nor line.baseline, and the C++ ones. Not alternate-rag, alternate-justify,
	// fuzzyD, swiss-rag, supported-rag, continue-x, run-in or tail-shift.
	static const char* const kReadNeither[] = {
		"justify", "justify-all", "semi-justify", "center", "flush-right", "short-last-right", "short-words",
		"avoid-runts", "soft-justify", "tex-justify", "sentence-justify", "space-axis", "letter-axis", "mesostic",
		"cascade", "pattern-size", "direction", "kashida",
	};
	return std::all_of(stack.begin(), stack.end(), [](const std::shared_ptr<const UtxModifier>& modifier)
	{
		return std::any_of(std::begin(kReadNeither), std::end(kReadNeither),
						   [&modifier](const char* id) { return std::strcmp(id, modifier->GetID()) == 0; });
	});
}

std::vector<UtxBreak> UtxBreakParagraph(const UtxParagraph& paragraph)
{
	// Each node keeps the slot its line went in and the node before it.
	struct Node
	{
		int position;
		int slot;
		int fitness;
		double demerits;
		int previous;
		int lineSlot;
		UtxLineStart at;
		/** The span its line went in. */
		UtxSpan lineSpan;
	};
	// Slot first, so a node's empty slot comes after it. A node's hyphens are
	// the hyphenated lines in a row it ends.
	typedef std::tuple<int, int, int, int, UtxState> Key;
	typedef std::map<Key, int> NodesAt;
	std::vector<Node> all = {Node{0, 0, 1, 0.0, -1, -1, paragraph.start, UtxSpan()}};
	std::map<int, NodesAt> nodes = {
		{0, NodesAt{{Key(0, paragraph.start.lineIndex, paragraph.start.hyphens, 1, paragraph.start.lineState), 0}}}}; // by position
	const auto add = [&all, &nodes](const Node& node)
	{
		NodesAt& there = nodes[node.position];
		const Key key(node.slot, node.at.lineIndex, node.at.hyphens, node.fitness, node.at.lineState);
		const NodesAt::const_iterator found = there.find(key);
		if (found == there.end())
		{
			there[key] = static_cast<int>(all.size());
			all.push_back(node);
		}
		else if (node.demerits < all[found->second].demerits)
		{
			all[found->second] = node; // not yet visited: its key is still ahead
		}
	};

	// Nodes in the same slot at the same position, as the same line with the
	// same line state, and both under the hyphen limit or both at it, get the
	// same lines.
	std::map<std::tuple<int, int, int, bool, UtxState>, std::vector<TentativeLine>> shared;
	// And if no hook reads a line's index or baseline, nodes at the same
	// position in other slots and as other lines get the same evaluations of
	// them where their span and line state are the same (plan-performance.md,
	// section 1). Kept for one position at a time.
	SharedLines sharedLines;

	// A line leads to a later position, and a slot left empty to a greater
	// slot at the same position, so visiting both in order sees each node
	// after every node that leads to it.
	for (std::map<int, NodesAt>::iterator at = nodes.begin(); at != nodes.end() && at->first < paragraph.count; ++at)
	{
		const int position = at->first;
		NodesAt& here = at->second;
		// The best kMaxNodes, within kPruneMargin of the best. A node in a
		// slot left empty here has its parent's demerits and doesn't count.
		std::vector<double> ranked;
		for (const NodesAt::value_type& entry : here)
		{
			ranked.push_back(all[entry.second].demerits);
		}
		std::sort(ranked.begin(), ranked.end());
		const double best = ranked.empty() ? kUtxInfinity : ranked.front();
		const double worst = std::min(best + kPruneMargin, ranked.size() > kMaxNodes ? ranked[kMaxNodes - 1] : kUtxInfinity);
		size_t kept = 0;
		for (NodesAt::iterator n = here.begin(); n != here.end(); ++n)
		{
			const int index = n->second;
			const Node node = all[index];
			const bool skipped = node.previous >= 0 && all[node.previous].position == position;
			if (node.demerits > worst || (!skipped && kept++ >= kMaxNodes))
			{
				continue;
			}
			const bool blocked = paragraph.hyphenLimit > 0 && node.at.hyphens >= paragraph.hyphenLimit;
			const std::tuple<int, int, int, bool, UtxState> key(position, node.slot, node.at.lineIndex, blocked, node.at.lineState);
			if (shared.find(key) == shared.end())
			{
				shared[key] = LinesFrom(paragraph, position, node.slot, node.at, paragraph.sharesAcrossLines ? &sharedLines : nullptr);
			}
			for (const TentativeLine& line : shared[key])
			{
				if (line.skip)
				{
					// The same break, in the next slot: added to here, ahead of n.
					const int skipped = paragraph.skip ? paragraph.skip(node.slot, position) : node.slot + 1;
					if (skipped > node.slot)
					{
						add(Node{position, skipped, node.fitness, node.demerits, index, node.slot, node.at, line.span});
					}
					continue;
				}
				double demerits = (kLinePenalty + line.cost) * (kLinePenalty + line.cost) +
								  (line.penalty < 0 ? -1 : 1) * line.penalty * line.penalty;
				if (line.hyphen && node.at.hyphens > 0)
				{
					demerits += kDoubleHyphenDemerits;
				}
				if (line.end == paragraph.count && node.at.hyphens > 0)
				{
					demerits += kFinalHyphenDemerits;
				}
				if (std::abs(line.fitness - node.fitness) > 1)
				{
					demerits += kAdjacentDemerits;
				}
				UtxLineStart at;
				at.lineIndex = node.at.lineIndex + 1;
				at.lineState = line.lineState;
				at.hyphens = line.hyphen ? node.at.hyphens + 1 : 0;
				add(Node{line.end, paragraph.next(line.slot, line.end), line.fitness,
						 node.demerits + demerits, index, line.slot, at, line.span});
			}
		}
		// The lines from this position are done with; keep memory bounded.
		sharedLines.clear();
		shared.erase(shared.begin(), shared.lower_bound(std::make_tuple(position + 1, std::numeric_limits<int>::min(),
																		  std::numeric_limits<int>::min(), false, UtxState())));
	}

	int best = -1;
	const std::map<int, NodesAt>::const_iterator end = nodes.find(paragraph.count);
	if (end != nodes.end())
	{
		for (const NodesAt::value_type& entry : end->second)
		{
			if (best < 0 || all[entry.second].demerits < all[best].demerits)
			{
				best = entry.second;
			}
		}
	}
	std::vector<UtxBreak> breaks;
	for (int n = best; n >= 0 && all[n].previous >= 0; n = all[n].previous)
	{
		if (all[n].position != all[all[n].previous].position) // else the slot was left empty
		{
			breaks.push_back(UtxBreak{all[n].lineSlot, all[n].position, all[n].lineSpan});
		}
	}
	std::reverse(breaks.begin(), breaks.end());
	return breaks;
}

// End, UtxEngine.cpp.
