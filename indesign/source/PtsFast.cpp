//========================================================================================
//
//  Tried lines measured from totals, without building them: the C++ port
//  of the demo's fast.js (plan-performance.md 5.6).
//
//========================================================================================

#include "PtsFast.h"

#include <algorithm>
#include <cmath>

bool PtsFastLines::Applies(const PtsModifierStack& stack)
{
	return !PtsHasLineState(stack);
}

PtsFastLines::PtsFastLines(const PtsModifierStack& stack, const std::vector<PtsSolverItem>& items,
						   const PtsJustification& justification, const PtsLineContext& ctx)
	: fStack(stack), fItems(items), fJustification(justification), fText(ctx.text), fGlueContext(ctx)
{
	const int n = static_cast<int>(items.size());
	const int slots = 2 * n + 1;
	// A tried line's align changes nothing it costs: only pins read it.
	fReadsAlign = std::any_of(stack.begin(), stack.end(), [](const std::shared_ptr<const PtsModifier>& m) { return m->HasPins(); });

	// The paragraph's expansions, glued once: each is the same on every line
	// it's on, glue being told nothing about the line.
	fGlueContext.isLastLine = false;
	fGlueContext.evaluation = PtsNewEvaluation();
	PtsSolverLine whole = PtsMakeLine(items, ctx.span, justification);
	PtsGlueLine(stack, whole, fGlueContext);
	std::vector<PtsSums> bySlot(slots);
	fFilled.assign(slots, false);
	for (const PtsExpansion& e : whole.expansions)
	{
		const int slot = 2 * (e.after + 1) + (e.count > 0 ? 1 : 0);
		if (slot < 0 || slot >= slots)
		{
			continue;
		}
		double held = 0.0;
		for (int j = 1; j <= e.count; j++)
		{
			held += items[e.after + j].width;
		}
		bySlot[slot].Add(PtsSumsOf(e, held));
		fFilled[slot] = true;
	}
	fTotals.assign(slots + 1, PtsSums());
	for (int s = 0; s < slots; s++)
	{
		fTotals[s + 1] = fTotals[s];
		fTotals[s + 1].Add(bySlot[s]);
	}

	fWidth.assign(n + 1, 0.0);
	fAgainst.assign(n + 1, 0);
	for (int p = 0; p < n; p++)
	{
		fWidth[p + 1] = fWidth[p] + items[p].width;
		const int c = items[p].charIndex;
		const bool against = ctx.levels != nullptr && c >= 0 && c < static_cast<int>(ctx.levels->levels.size()) &&
							 ctx.levels->levels[c] > ctx.levels->level;
		fAgainst[p + 1] = fAgainst[p] + (against || items[p].isTab ? 1 : 0);
	}
	fFirstVisible.assign(n + 1, n);
	for (int p = n - 1; p >= 0; p--)
	{
		fFirstVisible[p] = items[p].isSpace ? fFirstVisible[p + 1] : p;
	}
	fVisibleEnd.assign(n + 1, 0);
	for (int p = 0; p < n; p++)
	{
		fVisibleEnd[p + 1] = items[p].isSpace ? fVisibleEnd[p] : p + 1;
	}
}

PtsSums PtsFastLines::SumOf(int s, int t) const
{
	return t <= s ? PtsSums() : fTotals[t].Less(fTotals[s]);
}

const PtsFastLines::Tail& PtsFastLines::TailOf(int end, const std::vector<PtsSolverItem>& tail)
{
	std::map<int, Tail>::const_iterator found = fTails.find(end);
	if (found != fTails.end())
	{
		return found->second;
	}
	Tail added;
	const bool spaces = std::any_of(tail.begin(), tail.end(), [](const PtsSolverItem& item) { return item.isSpace; });
	if (end >= 1 && !fItems[end - 1].isSpace && !spaces)
	{
		// The expansions the tail makes with the line's last item, as
		// PtsMakeLine makes them, but that item's own: its letter gap after
		// it and its glyphs', glued as the line's would be.
		std::vector<PtsSolverItem> local = {fItems[end - 1]};
		local.insert(local.end(), tail.begin(), tail.end());
		PtsSolverLine piece = PtsMakeLine(local, PtsSpan(), fJustification);
		piece.expansions.erase(std::remove_if(piece.expansions.begin(), piece.expansions.end(),
											  [](const PtsExpansion& e) { return e.after < 0; }),
							   piece.expansions.end());
		PtsLineContext ctx = fGlueContext;
		ctx.evaluation = PtsNewEvaluation();
		PtsGlueLine(fStack, piece, ctx);
		for (const PtsExpansion& e : piece.expansions)
		{
			double held = 0.0;
			for (int j = 1; j <= e.count; j++)
			{
				held += local[e.after + j].width;
			}
			added.sums.Add(PtsSumsOf(e, held));
		}
		for (const PtsSolverItem& item : tail)
		{
			added.width += item.width;
		}
		added.ok = true;
	}
	return fTails.emplace(end, added).first->second;
}

const std::vector<int>& PtsFastLines::NextAnchor(const PtsPin& pin)
{
	const bool spaces = pin.at == PtsPin::kSpace;
	const std::u32string key = spaces ? U" " : std::u32string(1, pin.matchCase ? U'=' : U'~') + pin.letter;
	std::map<std::u32string, std::vector<int>>::const_iterator found = fAnchors.find(key);
	if (found != fAnchors.end())
	{
		return found->second;
	}
	const int n = static_cast<int>(fItems.size());
	std::vector<int> next(n + 1, n);
	for (int p = n - 1; p >= 0; p--)
	{
		const PtsSolverItem& item = fItems[p];
		const bool anchor = spaces ? item.isSpace && (p == 0 || !fItems[p - 1].isSpace) && fFilled[2 * p + 1]
								   : !item.isSpace && fText != nullptr && PtsIsLetter(*fText, item.charIndex, pin.letter, pin.matchCase);
		next[p] = anchor ? p : next[p + 1];
	}
	return fAnchors.emplace(key, next).first->second;
}

PtsSumsPoint PtsFastLines::PointAt(const Line& line, int a) const
{
	const int t = 2 * a + 1;
	const PtsSums before = SumOf(line.fromSlot, std::max(t, line.fromSlot));
	const PtsSums own = SumOf(t, t + 1);
	const double start = fWidth[a] - fWidth[line.from] + before.natural - before.held;
	PtsSumsPoint point;
	point.id = t;
	point.key = t;
	point.pos = start + (fFilled[t] ? own.natural : fItems[a].width) / 2.0;
	point.sums = before;
	point.sums.Add(own, 0.5);
	return point;
}

int PtsFastLines::Anchor(const Line& line, const PtsPin& pin, PtsSumsPoint& point)
{
	const bool spaces = pin.at == PtsPin::kSpace;
	if (!spaces && (pin.letter == 0 || fText == nullptr))
	{
		return 0;
	}
	// Word-space runs between its first and last visible items; or its items.
	const int low = spaces ? line.first + 1 : line.from;
	const int high = spaces ? line.last : line.end;
	if (low >= high)
	{
		return 0;
	}
	const std::vector<int>& next = this->NextAnchor(pin);
	const double near = std::isfinite(pin.near) ? std::min(std::max(pin.near, 0.0), 1.0) : 0.0;
	const double middle = line.natural * near;
	int best = -1;
	double bestDistance = kPtsInfinity;
	double second = kPtsInfinity;
	for (int p = next[low]; p < high; p = next[p + 1])
	{
		const double distance = std::abs(this->PointAt(line, p).pos - middle);
		if (distance < bestDistance)
		{
			second = bestDistance;
			bestDistance = distance;
			best = p;
		}
		else if (distance < second)
		{
			second = distance;
		}
	}
	if (best < 0)
	{
		return 0;
	}
	if (second - bestDistance < 1e-9)
	{
		return -1;
	}
	point = this->PointAt(line, best);
	return 1;
}

bool PtsFastLines::Measure(int from, int end, const std::vector<PtsSolverItem>& tail, const PtsLineContext& ctx,
						   const PtsBreakCandidate& candidate, double baseline, PtsEvaluation& evaluation,
						   const PtsSpan* lineSpan)
{
	// The line's span: the slot's, as hooks see it in ctx.span, unless optical margin alignment widened it.
	const PtsSpan& span = lineSpan != nullptr ? *lineSpan : ctx.span;
	const int n = static_cast<int>(fItems.size());
	if (ctx.isLastLine || from < 0 || end <= from || end > n || fAgainst[end] - fAgainst[from] > 0)
	{
		built++;
		return false;
	}
	const Tail* added = tail.empty() ? nullptr : &this->TailOf(end, tail);
	if (added != nullptr && !added->ok)
	{
		built++;
		return false;
	}
	Line line;
	line.from = from;
	line.end = end;
	line.first = std::min(fFirstVisible[from], end);
	line.last = added != nullptr ? end : std::max(fVisibleEnd[end], from);
	line.fromSlot = 2 * line.first + 1;
	line.total = this->SumOf(line.fromSlot, std::max(2 * line.last, line.fromSlot));
	line.natural = fWidth[line.last] - fWidth[from] + line.total.natural - line.total.held;
	if (added != nullptr)
	{
		line.natural += added->width + added->sums.natural - added->sums.held;
		line.total.Add(added->sums);
	}

	evaluation = PtsEvaluation();
	evaluation.ctx = ctx;
	evaluation.ctx.evaluation = PtsNewEvaluation();
	PtsLightLine light;
	light.span = span;
	light.naturalWidth = line.natural;
	light.shrink = line.total.rawShrink;
	light.stretch = line.total.infinite > 0.0 ? kPtsInfinity : line.total.rawStretch;
	light.spaceNatural = line.total.spaceNatural;
	light.spaceStretch = line.total.spaceStretch;
	light.softNatural = line.total.softNatural;
	light.softStretch = line.total.softStretch;
	light.endChar = candidate.charIndex;
	light.baseline = baseline;
	std::vector<PtsPinGroup> groups;
	PtsLightHooks(fStack, light, evaluation.ctx, groups, fReadsAlign);

	// The anchors the pins hold; a pin the solver holds by index needs the line.
	std::vector<std::pair<const PtsPin*, PtsSumsPoint>> points;
	for (const PtsPinGroup& group : groups)
	{
		for (const PtsPin& pin : group)
		{
			if (pin.at == PtsPin::kStart || pin.at == PtsPin::kEnd)
			{
				continue;
			}
			PtsSumsPoint point;
			const int found = pin.at == PtsPin::kSpace || pin.at == PtsPin::kLetter ? this->Anchor(line, pin, point) : -1;
			if (found < 0)
			{
				built++;
				return false;
			}
			if (found > 0)
			{
				points.emplace_back(&pin, point);
			}
		}
	}
	const auto pointOf = [&points](const PtsPin& pin, PtsSumsPoint& point)
	{
		for (const std::pair<const PtsPin*, PtsSumsPoint>& entry : points)
		{
			if (entry.first == &pin)
			{
				point = entry.second;
				return true;
			}
		}
		return false;
	};

	PtsSolverLine& settings = evaluation.line; // what the solver reads of the line, and hooks after
	settings.span = span;
	settings.naturalWidth = line.natural;
	settings.baseline = baseline;
	settings.align = light.align;
	settings.ragZone = light.ragZone;
	settings.ragTarget = light.ragTarget;
	settings.ragLastLine = light.ragLastLine;
	evaluation.solution = PtsSolveSums(line.total, line.natural, groups, pointOf, settings, ctx.isLastLine);
	evaluation.fits = evaluation.solution.feasible;
	PtsBreakPenalty(fStack, candidate, evaluation);
	measured++;
	return true;
}

// End, PtsFast.cpp.
