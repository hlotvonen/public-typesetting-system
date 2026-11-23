//========================================================================================
//
//  The engine's line loop, from the demo's engine.js: lines, modifiers, the
//  single-line composer's choice of break and the paragraph composer.
//
//========================================================================================

#include "PtsEngine.h"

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

#include "PtsJson.h"

namespace
{
	/** The order in which justification uses its means, as in InDesign:
		kashida, word spaces, letter spacing, the width axis, then glyph
		scaling. As engine.js's PRIORITY. */
	const int kPriorityFlush = -2;
	const int kPriorityKashida = -1;
	/** Devanagari's headline, stretched as kashida is. engine.js's PRIORITY.headline. */
	const int kPriorityHeadline = -1;
	const int kPrioritySpace = 0;
	/** Gaps between words, and clusters, of a script written without spaces
		(Thai): after word spaces, before letter spacing. engine.js's
		PRIORITY.word and PRIORITY.cluster. */
	const double kPriorityWord = 0.5;
	/** Japanese–Western spacing, then the gaps between kanji and kana:
		after Thai's, before letter spacing. engine.js's PRIORITY.mixed and
		PRIORITY.cjk. */
	/** Punctuation's aki, which only shrinks: around middle dots first, then
		beside brackets and commas, then Japanese–Western spacing (JLReq
		3.8.3). engine.js's PRIORITY.akiDot and PRIORITY.aki. */
	const double kPriorityAkiDot = 0.52;
	const double kPriorityAki = 0.55;
	const double kPriorityMixed = 0.6;
	const double kPriorityCjk = 0.7;
	/** engine.js's MIXED_SPACE, in ems of the kanji or kana. */
	const double kMixedMin = 1.0 / 8.0;
	const double kMixedDesired = 1.0 / 4.0;
	const double kMixedMax = 1.0 / 2.0;
	const int kPriorityLetter = 1;
	const int kPriorityWidth = 2;
	const int kPriorityScale = 3;

	/** The paragraph composer's demerits, TeX's: \linepenalty and \adjdemerits. */
	const double kLinePenalty = 10;
	const double kAdjacentDemerits = 10000;
	/** And TeX's \doublehyphendemerits and \finalhyphendemerits, lower than
		TeX's, as Adobe's Paragraph Composer's are (engine.js's
		DEFAULT_DEMERITS): a hyphen after a hyphen costs half as much again
		as the first, at the usual penalty, and one before the last line
		nothing more. */
	const double kDoubleHyphenDemerits = 1250;
	const double kFinalHyphenDemerits = 0;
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
	double NaturalWidth(const std::vector<PtsSolverItem>& items, const std::vector<PtsExpansion>& expansions)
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
		for (const PtsExpansion& e : expansions)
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
		spacing lets it shrink and stretch. A run with a flush space takes all
		the stretch, before anything else, as engine.js's wordSpaces. */
	std::vector<PtsExpansion> WordSpaces(const std::vector<PtsSolverItem>& items, const PtsWordSpacing& wordSpacing)
	{
		std::vector<PtsExpansion> expansions = PtsFindExpansions(items, wordSpacing.desired);
		for (PtsExpansion& e : expansions)
		{
			const bool flush = std::any_of(items.begin() + e.after + 1, items.begin() + e.after + e.count + 1,
										   [](const PtsSolverItem& item) { return item.flush; });
			if (flush)
			{
				e.kind = PtsExpansion::kFlush;
				e.priority = kPriorityFlush;
				e.stretch = kPtsInfinity;
				e.limits.set = true;
				e.limits.shrink = 0.0;
				e.limits.stretch = kPtsInfinity;
				e.fill = true;
				continue;
			}
			const double space = wordSpacing.desired > 0.0 ? e.natural / wordSpacing.desired : 0.0;
			e.priority = kPrioritySpace;
			e.limits.set = true;
			e.limits.shrink = space * std::max(wordSpacing.desired - wordSpacing.min, 0.0);
			e.limits.stretch = space * std::max(wordSpacing.max - wordSpacing.desired, 0.0);
		}
		return expansions;
	}

	bool UsesLetterSpacing(const PtsLetterSpacing& letterSpacing)
	{
		return letterSpacing.min != 0.0 || letterSpacing.desired != 0.0 || letterSpacing.max != 0.0;
	}

	bool UsesGlyphScaling(const PtsGlyphScaling& glyphScaling)
	{
		return glyphScaling.min != 1.0 || glyphScaling.desired != 1.0 || glyphScaling.max != 1.0;
	}

	/** Between two letters, each in the unit of the letter before it: its
		font's space width. Not after a space, nor before one or an item of
		no width (a ligature's later characters), nor beside an anchored
		object, nor between the lead and its own space, nor between two
		joining letters or two under a headline. engine.js's letterSpaces. */
	std::vector<PtsExpansion> LetterSpaces(const std::vector<PtsSolverItem>& items, const PtsLetterSpacing& letterSpacing,
										   int leadLength)
	{
		std::vector<PtsExpansion> expansions;
		for (int k = 0; k + 1 < static_cast<int>(items.size()); k++)
		{
			const PtsSolverItem& a = items[k];
			const PtsSolverItem& b = items[k + 1];
			if (a.isSpace || b.isSpace || a.isBox || b.isBox || b.width == 0.0 || k == leadLength - 1 || (a.joining && b.joining) ||
				(a.headline && b.headline))
			{
				continue;
			}
			PtsExpansion e;
			e.after = k;
			e.count = 0;
			e.kind = PtsExpansion::kLetter;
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
	std::vector<PtsExpansion> GlyphExpansions(const std::vector<PtsSolverItem>& items, const PtsGlyphScaling& glyphScaling)
	{
		std::vector<PtsExpansion> expansions;
		for (int k = 0; k < static_cast<int>(items.size()); k++)
		{
			const PtsSolverItem& item = items[k];
			if (item.isSpace || item.isBox || item.width == 0.0)
			{
				continue;
			}
			PtsExpansion e;
			e.after = k - 1;
			e.count = 1;
			e.kind = PtsExpansion::kGlyph;
			e.natural = item.width * glyphScaling.desired;
			e.priority = kPriorityWidth;
			PtsExpansionPart scale;
			scale.priority = kPriorityScale;
			e.more.push_back(scale);
			e.limits.set = true;
			PtsExpansionPart limit;
			limit.priority = kPriorityScale;
			limit.shrink = item.width * std::max(glyphScaling.desired - glyphScaling.min, 0.0);
			limit.stretch = item.width * std::max(glyphScaling.max - glyphScaling.desired, 0.0);
			e.limits.more.push_back(limit);
			expansions.push_back(e);
		}
		return expansions;
	}

	/** A kashida before each item that may take one (PtsSolverItem::kashida),
		if the item before it is on the line too: nothing at first, stretching
		up to max ems of the letter's size, before word spaces do; and one
		inside each ligature a modifier may break (ligatureKashida), which
		stretches only if one does. engine.js's kashidas. */
	std::vector<PtsExpansion> Kashidas(const std::vector<PtsSolverItem>& items, const PtsKashida& kashida, int leadLength)
	{
		std::vector<PtsExpansion> expansions;
		for (int k = leadLength + 1; k < static_cast<int>(items.size()); k++)
		{
			if ((!items[k].kashida && !items[k].ligatureKashida) || items[k].charIndex < 0)
			{
				continue;
			}
			PtsExpansion e;
			e.after = k - 1;
			e.count = 0;
			e.kind = PtsExpansion::kKashida;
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

	/** A gap before each item with one (PtsSolverItem::gap) that's on the
		line, not at its start: between two words of Thai or another script
		written without spaces, and with wordGap.distribute between two of
		its clusters too. Nothing at first, stretching up to wordGap.max ems
		of the letter after it. engine.js's gaps, its "word" and "cluster". */
	std::vector<PtsExpansion> WordGaps(const std::vector<PtsSolverItem>& items, const PtsWordGap& wordGap, int leadLength)
	{
		std::vector<PtsExpansion> expansions;
		for (int k = leadLength + 1; k < static_cast<int>(items.size()); k++)
		{
			const PtsSolverItem::Gap gap = items[k].gap;
			if ((gap != PtsSolverItem::kWordGap && gap != PtsSolverItem::kClusterGap) ||
				(gap == PtsSolverItem::kClusterGap && !wordGap.distribute))
			{
				continue;
			}
			PtsExpansion e;
			e.after = k - 1;
			e.count = 0;
			e.kind = gap == PtsSolverItem::kWordGap ? PtsExpansion::kWord : PtsExpansion::kCluster;
			e.priority = kPriorityWord;
			e.em = items[k].size;
			e.limits.set = true;
			e.limits.stretch = wordGap.max * items[k].size;
			expansions.push_back(e);
		}
		return expansions;
	}

	/** Chinese and Japanese gaps before each item with one that's on the
		line, not at its start (plan-scripts.md, R.3): between two kanji or
		kana (kCjkGap), nothing at first, stretching up to cjk.max ems of the
		letter after it; between a kanji or kana and a Latin letter or digit
		(kMixedBefore, kMixedAfter), with cjk.autospace, a quarter em of the
		kanji or kana, shrinking to an eighth and stretching to a half.
		engine.js's gaps, its "cjk" and "mixed". */
	std::vector<PtsExpansion> CjkGaps(const std::vector<PtsSolverItem>& items, const PtsCjk& cjk, int leadLength)
	{
		std::vector<PtsExpansion> expansions;
		for (int k = leadLength + 1; k < static_cast<int>(items.size()); k++)
		{
			const PtsSolverItem::Gap gap = items[k].gap;
			PtsExpansion e;
			e.after = k - 1;
			e.count = 0;
			e.limits.set = true;
			if (gap == PtsSolverItem::kCjkGap)
			{
				e.kind = PtsExpansion::kCjk;
				e.priority = kPriorityCjk;
				e.em = items[k].size;
				e.limits.stretch = cjk.max * e.em;
			}
			else if ((gap == PtsSolverItem::kMixedBefore || gap == PtsSolverItem::kMixedAfter) && cjk.autospace)
			{
				e.kind = PtsExpansion::kMixed;
				e.priority = kPriorityMixed;
				e.em = items[gap == PtsSolverItem::kMixedBefore ? k - 1 : k].size;
				e.natural = kMixedDesired * e.em;
				e.limits.shrink = (kMixedDesired - kMixedMin) * e.em;
				e.limits.stretch = (kMixedMax - kMixedDesired) * e.em;
			}
			else
			{
				continue;
			}
			expansions.push_back(e);
		}
		return expansions;
	}

	/** Punctuation's aki in each gap on the line, not at its start or end:
		the one after the item before it (not a full stop's, which parts
		sentences: JLReq 3.8.3), the one before the item after it. Nothing at
		first, shrinking by up to the aki, the punctuation's ink moving into
		it. engine.js's gaps, its akiSpace. */
	std::vector<PtsExpansion> AkiSpaces(const std::vector<PtsSolverItem>& items, int leadLength)
	{
		std::vector<PtsExpansion> expansions;
		const auto aki = [&expansions](int after, double width, PtsAki::Class cls, double em)
		{
			PtsExpansion e;
			e.after = after;
			e.count = 0;
			e.kind = PtsExpansion::kAki;
			e.priority = cls == PtsAki::kDot ? kPriorityAkiDot : kPriorityAki;
			e.em = em;
			e.limits.set = true;
			e.limits.shrink = width;
			expansions.push_back(e);
		};
		for (int k = leadLength + 1; k < static_cast<int>(items.size()); k++)
		{
			const PtsAki& before = items[k - 1].aki;
			if (before.after > 0.0 && before.cls != PtsAki::kStop)
			{
				aki(k - 1, before.after, before.cls, items[k - 1].size);
			}
			const PtsAki& after = items[k].aki;
			if (after.before > 0.0)
			{
				aki(k - 1, after.before, after.cls, items[k].size);
			}
		}
		return expansions;
	}

	/** A headline join before each item with one (PtsSolverItem::kHeadlineGap)
		that's on the line, not at its start: nothing, and no limit, before
		word spaces; only a modifier stretches it (Headline), and the plug-in
		draws the headline across it (PtsFontHeadline.cpp). engine.js's gaps,
		its "headline". */
	std::vector<PtsExpansion> HeadlineJoins(const std::vector<PtsSolverItem>& items, int leadLength)
	{
		std::vector<PtsExpansion> expansions;
		for (int k = leadLength + 1; k < static_cast<int>(items.size()); k++)
		{
			if (items[k].gap != PtsSolverItem::kHeadlineGap)
			{
				continue;
			}
			PtsExpansion e;
			e.after = k - 1;
			e.count = 0;
			e.kind = PtsExpansion::kHeadline;
			e.priority = kPriorityHeadline;
			e.em = items[k].size;
			e.limits.set = true;
			expansions.push_back(e);
		}
		return expansions;
	}

	/** A space between words, as opposed to letter spacing or a glyph's own
		expansion. */
	bool IsWordSpace(const PtsExpansion& expansion)
	{
		return expansion.kind == PtsExpansion::kSpace || expansion.kind == PtsExpansion::kSentence;
	}

	/** A stretch at least 0, 0 if without limit: as PtsSumsOf counts it. */
	double FiniteStretch(double stretch)
	{
		const double s = std::max(stretch, 0.0);
		return s == kPtsInfinity ? 0.0 : s;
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
		PtsState lineState;
		/** The slot it went in, and its span there. */
		int slot;
		PtsSpan span;
		/** Where an Indent to Here on it puts the next line's start (PtsIndentAfter). */
		bool indented = false;
		double indent = 0.0;
		/** A hyphen the hyphenation zone rules out: its penalty counts twice. */
		bool zoned = false;
	};

	/** A tentative line, with where an Indent to Here on it puts the next line's start. */
	TentativeLine WithIndent(TentativeLine line, const PtsEvaluation& evaluation)
	{
		line.indented = PtsIndentAfter(evaluation, line.indent);
		return line;
	}

	/** A line start's Indent to Here, for telling nodes apart. */
	double IndentKey(const PtsLineStart& at)
	{
		return at.indented ? at.indent : -kPtsInfinity;
	}

	/** A tentative line evaluated, and the next line's line state after it,
		worked out the first time it's asked for. */
	struct EvaluatedLine
	{
		PtsEvaluation evaluation;
		bool finished = false;
		PtsState next;
	};

	/** The tentative lines from one position, evaluated once for every node
		there that may share them (PtsParagraph::sharesAcrossLines): by end,
		span, line state and whether it's the paragraph's first line. */
	typedef std::map<std::tuple<int, double, double, PtsState, bool>, std::shared_ptr<EvaluatedLine>> SharedLines;

	std::shared_ptr<EvaluatedLine> Evaluate(const PtsParagraph& paragraph, SharedLines* shared, int from, int end, int slot,
											 const PtsSpan& span, const PtsLineStart& at)
	{
		if (shared == nullptr)
		{
			std::shared_ptr<EvaluatedLine> line = std::make_shared<EvaluatedLine>();
			line->evaluation = paragraph.evaluate(from, end, slot, span, at);
			return line;
		}
		const std::tuple<int, double, double, PtsState, bool> key(end, span.x0, span.x1, at.lineState, at.lineIndex == 0);
		SharedLines::iterator found = shared->find(key);
		if (found == shared->end())
		{
			found = shared->emplace(key, Evaluate(paragraph, nullptr, from, end, slot, span, at)).first;
		}
		return found->second;
	}

	/** Whether a line is wider at natural spacing than its span: it fits
		only by shrinking. engine.js's shrunk. */
	bool Shrunk(const PtsEvaluation& evaluation)
	{
		return evaluation.line.naturalWidth > evaluation.line.span.x1 - evaluation.line.span.x0 + 1e-6;
	}

	PtsState NextState(const PtsParagraph& paragraph, EvaluatedLine& line)
	{
		if (!line.finished)
		{
			line.next = paragraph.finish ? paragraph.finish(line.evaluation) : PtsState();
			line.finished = true;
		}
		return line.next;
	}

	/** The tentative lines the paragraph composer considers from one break:
		the longest that fits and up to kShorterLines shorter ones, those with
		a cost within tolerance at an allowed break. Forbidden breaks, and
		hyphens the hyphenation zone rules out, don't count toward them, so a modifier that forbids every break near the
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
	std::vector<TentativeLine> LinesFrom(const PtsParagraph& paragraph, int from, int slot, const PtsLineStart& at,
										 SharedLines* shared)
	{
		// No hyphen once the lines before reach the limit.
		std::vector<int> ends = paragraph.ends(from);
		if (paragraph.isHyphen && paragraph.hyphenLimit > 0 && at.hyphens >= paragraph.hyphenLimit)
		{
			ends.erase(std::remove_if(ends.begin(), ends.end(), [&paragraph](int end) { return paragraph.isHyphen(end); }),
					   ends.end());
		}
		// Nor one ending its parcel's last line, with Hyphenate Across Column
		// off: never, however loose the line without it (probe H1). Here, for
		// this node's slot, as the lines from a node are its own.
		if (paragraph.isHyphen && paragraph.endsParcel)
		{
			ends.erase(std::remove_if(ends.begin(), ends.end(),
									  [&paragraph, slot](int end) { return paragraph.isHyphen(end) && paragraph.endsParcel(slot, end); }),
					   ends.end());
		}
		const int count = static_cast<int>(ends.size());
		const PtsSpan span = paragraph.span(from, slot, at);
		// Each tentative line, the slot and span it went in, and whether it
		// fits there: not if it may not go in the slot (refit). The line may
		// be shared, so that's kept here.
		struct Fitted
		{
			std::shared_ptr<EvaluatedLine> line;
			int slot;
			PtsSpan span;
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
		const auto evaluate = [&](int n) -> const PtsEvaluation& { return fitted(n).line->evaluation; };
		const auto fits = [&fitted](int n) { return fitted(n).fits; };
		const auto naturalWidth = [&](int n) { return paragraph.naturalWidth(from, ends[n]); };
		const int fittingAt = count == 0 ? -1 : LongestFitting(count, fits, GuessIndex(count, naturalWidth, span.x1 - span.x0));
		// The longest end that isn't inside a word (paragraph.isInside); the
		// breaks inside the word after it are only taken when that word
		// doesn't fit or every line stretches past the tolerance.
		const auto inside = [&](int n) { return paragraph.isInside && paragraph.isInside(ends[n]); };
		// The hyphenation zone: a word isn't hyphenated at ends[n] if the line
		// ending before it fits and is short by less than the zone, ragged
		// (PtsInHyphenationZone), as in the single-line composer; here it
		// isn't ruled out, but its penalty counts twice, as Adobe's Paragraph
		// Composer weighs it (engine.js's linesFrom).
		const auto zoned = [&](int n)
		{
			if (!(paragraph.hyphenationZone > 0.0) || !paragraph.isHyphen || !paragraph.isHyphen(ends[n]))
			{
				return false;
			}
			int k = n - 1;
			while (k >= 0 && (paragraph.isHyphen(ends[k]) || inside(k)))
			{
				k--;
			}
			return k >= 0 && fits(k) && PtsInHyphenationZone(evaluate(k), paragraph.hyphenationZone);
		};
		int longest = fittingAt;
		while (longest >= 0 && inside(longest))
		{
			longest--;
		}
		// The longest allowed break inside that word that fits, else (any) the
		// longest that fits; -1 if none.
		const auto broken = [&](bool any)
		{
			for (int n = fittingAt; n > longest; n--)
			{
				if (fits(n) && (any || evaluate(n).allowed))
				{
					return n;
				}
			}
			return -1;
		};
		if (longest < 0 && fittingAt >= 0)
		{
			longest = broken(true); // not even the first word fits: broken inside it
		}
		else if (longest < 0)
		{
			if (paragraph.maySkip(slot))
			{
				return {TentativeLine{from, 0.0, 0.0, 1, true, false, at.lineState, slot, span}};
			}
			const int end = std::max(paragraph.overflow(from, span), from + 1);
			const std::shared_ptr<EvaluatedLine> overflow = Evaluate(paragraph, shared, from, end, slot, span, at);
			return {WithIndent(TentativeLine{end, overflow->evaluation.solution.cost.total, 0.0, overflow->evaluation.solution.fitness, false,
											 paragraph.isHyphen && paragraph.isHyphen(end), NextState(paragraph, *overflow), slot, span},
							   overflow->evaluation)};
		}
		const auto line = [&](int n)
		{
			Fitted& f = fitted(n);
			const PtsEvaluation& e = f.line->evaluation;
			return WithIndent(TentativeLine{ends[n], e.solution.cost.total, e.penalty, e.solution.fitness, false,
											paragraph.isHyphen && paragraph.isHyphen(ends[n]), NextState(paragraph, *f.line), f.slot, f.span},
							  e);
		};
		if (inside(longest))
		{
			return {line(longest)};
		}
		std::vector<TentativeLine> accepted;
		std::vector<TentativeLine> fitting;
		bool loose = true; // every line so far stretched past the tolerance
		for (int n = longest, allowed = 0; n >= 0 && allowed <= kShorterLines; n--)
		{
			if (!fits(n))
			{
				break;
			}
			if (inside(n) || !evaluate(n).allowed)
			{
				continue;
			}
			allowed++;
			if (paragraph.pushIn && allowed == 1 && Shrunk(evaluate(n)))
			{
				return {line(n)}; // pushed in, nothing pushed out
			}
			const PtsSolution& solution = evaluate(n).solution;
			if (!solution.dropped.empty() &&
				std::any_of(fitting.begin(), fitting.end(),
							[&solution](const TentativeLine& longer) { return longer.cost <= solution.cost.total; }))
			{
				continue;
			}
			fitting.push_back(line(n));
			fitting.back().zoned = zoned(n);
			loose = loose && solution.cost.glue > paragraph.tolerance;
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
		// Every line stretched too far: the next word may be broken, where
		// that's allowed. The stretched lines stay, for when a later line
		// can't be set without them.
		const int inWord = loose ? broken(false) : -1;
		if (inWord >= 0)
		{
			fitting.push_back(line(inWord));
		}
		return !fitting.empty() ? fitting : std::vector<TentativeLine>{line(longest)};
	}

	/** JavaScript's white space, which its trim takes off. */
	bool IsBlank(char16_t c)
	{
		return c == u' ' || (c >= u'\t' && c <= u'\r') || c == 0x00A0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
			   c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000 || c == 0xFEFF;
	}

	/** Whether the line's text, its ends trimmed, has a character such that
		has(c); false if the text isn't known. */
	template <typename Has>
	bool LineHas(const PtsLightLine& line, const PtsLineContext& ctx, Has has)
	{
		if (ctx.text == nullptr || line.endChar < 0)
		{
			return false;
		}
		int from = std::max(ctx.startChar, 0);
		int end = std::min(line.endChar, static_cast<int>(ctx.text->size()));
		while (from < end && IsBlank((*ctx.text)[from]))
		{
			from++;
		}
		while (end > from && IsBlank((*ctx.text)[end - 1]))
		{
			end--;
		}
		return std::any_of(ctx.text->begin() + from, ctx.text->begin() + end, has);
	}

	/** Whether the line holds a flush space between words, so a modifier
		that justifies justifies it, even last. util.js's holdsFlushSpace. */
	bool HoldsFlushSpace(const PtsLightLine& line, const PtsLineContext& ctx)
	{
		return LineHas(line, ctx, [](char16_t c) { return c == char16_t(kPtsFlushSpace); });
	}

	/** Justify's Rag past at first: a line whose word spaces would be wider
		than this many spaces is set ragged (justify.js). */
	const double kRagPast = 8.0;

	/** The badness a justified line's pins hold it to (a pin's limit) at
		which the line gives up where its word spaces would be wider than
		width spaces, from the paragraph's desired word spacing and the
		line's own stretch: word spaces stretch first; once everything is at
		its maximum, the expansions that may overstretch share what's left by
		their stretch (or natural width, with none). NaN for a line without a
		word space, one that stretches without limit, or one whose word
		spaces don't overstretch. Never under the line's own stretch.
		util.js's ragCost. */
	double RagCost(const PtsLightLine& line, const PtsLineContext& ctx, double width)
	{
		const double natural = line.spaceNatural;
		const double stretch = line.spaceStretch;
		const double desired = ctx.style.wordSpacing.desired;
		const double none = std::numeric_limits<double>::quiet_NaN();
		if (!(natural > 1e-9) || !(desired > 0.0) || !std::isfinite(line.stretch))
		{
			return none;
		}
		// How much wider the word spaces get at width, and the line with them.
		const double wanted = natural * std::max(width / desired - 1.0, 0.0);
		double wider = wanted;
		if (wanted > stretch)
		{
			const double share = line.softStretch > 1e-9 ? stretch / line.softStretch
				: line.softNatural > 1e-9 ? natural / line.softNatural : 0.0;
			if (!(share > 1e-9))
			{
				return none;
			}
			wider = line.stretch + (wanted - stretch) / share;
		}
		if (line.stretch > 1e-9)
		{
			// At least 100: Rag past below the maximum word spacing leaves
			// the line its stretch.
			return 100.0 * std::pow(std::max(wider / line.stretch, 1.0), 3.0);
		}
		return 10000.0 + 100.0 * std::pow(wider / (line.softNatural > 1e-9 ? line.softNatural : natural), 3.0);
	}

	/** Justifies with everything the paragraph's justification settings
		allow. When all are at their maximum, word spaces stretch further,
		until they'd be wider than kRagPast spaces; past that the line is
		ragged. The line is pinned at both ends; the last line isn't,
		so it follows align, flush left by default, unless it holds a flush
		space. modifiers/justify.js. */
	class Justify : public PtsModifier
	{
	public:
		/** @param lastLine IN kTrue to justify the last line too, as InDesign's Justify All Lines. */
		explicit Justify(bool lastLine = false) : fLastLine(lastLine) {}

		const char* GetID() const override { return fLastLine ? "justify-all" : "justify"; }

		void Glue(PtsExpansion& space, const PtsLineContext& ctx) const override
		{
			PtsApplyLimits(space);
			if (IsWordSpace(space))
			{
				space.overstretch = true;
			}
		}

		void Pins(const PtsLightLine& line, const PtsLineContext& ctx, std::vector<PtsPinGroup>& groups) const override
		{
			PtsPinGroup pins;
			if (!ctx.isLastLine || fLastLine || HoldsFlushSpace(line, ctx))
			{
				PtsPin start;
				start.at = PtsPin::kStart;
				start.x = line.span.x0;
				PtsPin end;
				end.at = PtsPin::kEnd;
				end.x = line.span.x1;
				// A line with a word space gives up where its spaces would pass
				// Rag past (the pins' limit), giving up still costing
				// kPtsDroppedPenalty; one without, as at first (Single Word
				// Justification).
				start.limit = RagCost(line, ctx, kRagPast);
				end.limit = start.limit;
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
	class SemiJustify : public PtsModifier
	{
	public:
		const char* GetID() const override { return "semi-justify"; }

		void Glue(PtsExpansion& space, const PtsLineContext& ctx) const override
		{
			PtsApplyLimits(space, true, !ctx.isLastLine);
		}

		void Pins(const PtsLightLine& line, const PtsLineContext& ctx, std::vector<PtsPinGroup>& groups) const override
		{
			Justify().Pins(line, ctx, groups);
		}
	};

	/** Centers lines no pin holds. modifiers/align-center.js. */
	class Center : public PtsModifier
	{
	public:
		const char* GetID() const override { return "align-center"; }

		bool Align(const PtsLightLine& line, const PtsLineContext& ctx, double* align) const override
		{
			*align = 0.5;
			return true;
		}
	};

	/** Sets lines no pin holds flush right. Only for InDesign's alignment
		(PtsAlignmentStack): the demo has no such modifier. */
	class FlushRight : public PtsModifier
	{
	public:
		const char* GetID() const override { return "flush-right"; }

		bool Align(const PtsLightLine& line, const PtsLineContext& ctx, double* align) const override
		{
			*align = 1.0;
			return true;
		}
	};
}

std::shared_ptr<const PtsModifier> PtsFindModifier(const std::string& id)
{
	static const std::vector<std::shared_ptr<const PtsModifier>> modifiers = {
		std::make_shared<Center>(),
		std::make_shared<Justify>(),
		std::make_shared<SemiJustify>(),
	};
	for (const std::shared_ptr<const PtsModifier>& modifier : modifiers)
	{
		if (id == modifier->GetID())
		{
			return modifier;
		}
	}
	return nullptr;
}

PtsModifierStack PtsAlignmentStack(PtsAlignment alignment)
{
	static const std::shared_ptr<const PtsModifier> justify = std::make_shared<Justify>();
	static const std::shared_ptr<const PtsModifier> justifyAll = std::make_shared<Justify>(true);
	static const std::shared_ptr<const PtsModifier> center = std::make_shared<Center>();
	static const std::shared_ptr<const PtsModifier> flushRight = std::make_shared<FlushRight>();
	switch (alignment)
	{
	case kPtsAlignCenter:
		return {center};
	case kPtsAlignRight:
		return {flushRight};
	case kPtsAlignJustifyLeft:
		return {justify};
	case kPtsAlignJustifyCenter:
		return {justify, center};
	case kPtsAlignJustifyRight:
		return {justify, flushRight};
	case kPtsAlignJustifyAll:
		return {justifyAll};
	case kPtsAlignLeft:
		break;
	}
	return {};
}

void PtsApplyLimits(PtsExpansion& expansion, bool shrink, bool stretch)
{
	const PtsExpansionLimits& limits = expansion.limits;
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
		std::vector<PtsExpansionPart> more;
		for (size_t n = 0; n < limits.more.size(); n++)
		{
			PtsExpansionPart part;
			part.priority = limits.more[n].priority;
			part.shrink = shrink ? limits.more[n].shrink : (n < expansion.more.size() ? expansion.more[n].shrink : 0.0);
			part.stretch = stretch ? limits.more[n].stretch : (n < expansion.more.size() ? expansion.more[n].stretch : 0.0);
			more.push_back(part);
		}
		expansion.more = more;
	}
}

PtsSolverLine PtsMakeLine(const std::vector<PtsSolverItem>& items, const PtsSpan& span, const PtsWordSpacing& wordSpacing,
						  const std::vector<PtsSolverItem>& lead, double leadSpace)
{
	PtsJustification justification;
	justification.wordSpacing = wordSpacing;
	return PtsMakeLine(items, span, justification, lead, leadSpace);
}

double PtsGlyphScale(const PtsSolution& solution, size_t index, double width, const PtsGlyphScaling& glyphScaling)
{
	const double byScale = index < solution.parts.size() && solution.parts[index].size() > 1 ? solution.parts[index][1] : 0.0;
	return width > 0.0 ? (width * glyphScaling.desired + byScale) / width : 1.0;
}

void PtsSetTabs(PtsSolverLine& line)
{
	line.tabPins.clear();
	line.leaders.clear();
	if (line.tabs == nullptr)
	{
		return;
	}
	std::vector<PtsSolverItem>& items = line.items;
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
	for (const PtsExpansion& e : line.expansions)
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
	const PtsTabs& stops = *line.tabs;
	// The first stop past offset: the table's and the left indent's, then
	// every interval.
	const auto nextStop = [&stops](double offset, PtsTabStop& stop)
	{
		const PtsTabStop* found = nullptr;
		for (const PtsTabStop& candidate : stops.stops)
		{
			if (candidate.position > offset + 1e-6)
			{
				found = &candidate;
				break;
			}
		}
		if (stops.indent > offset + 1e-6 && !(found != nullptr && found->position <= stops.indent + 1e-6))
		{
			stop = PtsTabStop();
			stop.position = stops.indent;
			return true;
		}
		if (found != nullptr)
		{
			stop = *found;
			return true;
		}
		if (!(stops.interval > 0.0))
		{
			return false;
		}
		stop = PtsTabStop();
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
		PtsTabStop stop;
		bool placed = false;
		bool toEnd = items[tab].tabToEnd;
		for (double offset = start - stops.origin; toEnd || nextStop(offset, stop); offset = stop.position)
		{
			if (toEnd)
			{
				stop = PtsTabStop();
				stop.position = line.span.x1 - stops.origin;
				stop.align = PtsTabStop::kRight;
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
			case PtsTabStop::kLeft:
				break;
			case PtsTabStop::kCenter:
				before = text / 2.0;
				break;
			case PtsTabStop::kRight:
				before = text;
				break;
			case PtsTabStop::kChar:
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
		PtsPin pin;
		pin.at = PtsPin::kItem;
		pin.index = tab;
		pin.x = start + items[tab].width / 2.0;
		pin.required = true;
		if (line.tabPins.empty())
		{
			PtsPin lineStart;
			lineStart.at = PtsPin::kStart;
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

PtsSolverLine PtsMakeLine(const std::vector<PtsSolverItem>& items, const PtsSpan& span, const PtsJustification& justification,
						  const std::vector<PtsSolverItem>& lead, double leadSpace)
{
	const PtsWordSpacing& wordSpacing = justification.wordSpacing;
	PtsSolverLine line;
	line.items = lead;
	for (PtsSolverItem& item : line.items)
	{
		item.charIndex = -1;
	}
	line.items.insert(line.items.end(), items.begin(), items.end());
	line.lead = static_cast<int>(lead.size());
	if (leadSpace > 0.0 || !lead.empty())
	{
		PtsExpansion indent;
		indent.after = line.lead - 1;
		indent.count = 0;
		indent.kind = PtsExpansion::kIndent;
		indent.natural = std::max(leadSpace, 0.0);
		line.expansions.push_back(indent);
	}
	const std::vector<PtsExpansion> spaces = WordSpaces(line.items, wordSpacing);
	line.expansions.insert(line.expansions.end(), spaces.begin(), spaces.end());
	if (UsesLetterSpacing(justification.letterSpacing))
	{
		const std::vector<PtsExpansion> letters = LetterSpaces(line.items, justification.letterSpacing, line.lead);
		line.expansions.insert(line.expansions.end(), letters.begin(), letters.end());
	}
	if (UsesGlyphScaling(justification.glyphScaling))
	{
		const std::vector<PtsExpansion> glyphs = GlyphExpansions(line.items, justification.glyphScaling);
		line.expansions.insert(line.expansions.end(), glyphs.begin(), glyphs.end());
	}
	{
		// At every kashida point, as the demo makes them: with the
		// paragraph's kashida off, they stretch only if a modifier says so.
		const std::vector<PtsExpansion> kashidas = Kashidas(line.items, justification.kashida, line.lead);
		line.expansions.insert(line.expansions.end(), kashidas.begin(), kashidas.end());
	}
	{
		const std::vector<PtsExpansion> gaps = WordGaps(line.items, justification.wordGap, line.lead);
		line.expansions.insert(line.expansions.end(), gaps.begin(), gaps.end());
		const std::vector<PtsExpansion> joins = HeadlineJoins(line.items, line.lead);
		line.expansions.insert(line.expansions.end(), joins.begin(), joins.end());
		const std::vector<PtsExpansion> cjk = CjkGaps(line.items, justification.cjk, line.lead);
		line.expansions.insert(line.expansions.end(), cjk.begin(), cjk.end());
		const std::vector<PtsExpansion> aki = AkiSpaces(line.items, line.lead);
		line.expansions.insert(line.expansions.end(), aki.begin(), aki.end());
	}
	line.span = span;
	if (justification.tabs != nullptr &&
		std::any_of(line.items.begin(), line.items.end(), [](const PtsSolverItem& item) { return item.isTab; }))
	{
		line.tabs = justification.tabs;
		PtsSetTabs(line);
	}
	line.naturalWidth = NaturalWidth(line.items, line.expansions);
	return line;
}

bool PtsTrimLineEdges(std::vector<PtsSolverItem>& items, bool hyphenated, bool first, const PtsSpan& span,
					  const PtsJustification& justification, const PtsModifierStack& stack, const PtsLineContext& ctx)
{
	const PtsCjk& cjk = justification.cjk;
	int tailAt = static_cast<int>(items.size()) - (hyphenated ? 1 : 0);
	while (tailAt > 0 && items[tailAt - 1].isSpace)
	{
		tailAt--;
	}
	int head = 0;
	while (head < tailAt && items[head].isSpace)
	{
		head++;
	}
	bool trimmed = false;
	if (head < tailAt && items[head].aki.cls == PtsAki::kOpen && items[head].aki.before > 0.0 &&
		cjk.lineHead != PtsCjk::kHeadHalf && !(cjk.lineHead == PtsCjk::kHeadFirstHalf && first))
	{
		items[head].width -= items[head].aki.before;
		items[head].inkShift -= items[head].aki.before;
		trimmed = true;
	}
	if (hyphenated || tailAt <= 0)
	{
		return trimmed;
	}
	PtsSolverItem& last = items[tailAt - 1];
	const PtsAki aki = last.aki;
	if (aki.cls == PtsAki::kNone || aki.cls == PtsAki::kOpen)
	{
		return trimmed;
	}
	// The ways it may be set, widest first: how much narrower, and how
	// much of that is before its ink.
	struct Way
	{
		double trim;
		double before;
	};
	std::vector<Way> ways;
	const bool keeps = cjk.jis ? aki.cls == PtsAki::kStop : true;
	const bool drops = cjk.jis ? aki.cls != PtsAki::kStop : aki.after > 0.0;
	if (keeps)
	{
		ways.push_back(Way{0.0, 0.0});
	}
	if (drops && aki.after > 0.0)
	{
		// A middle dot drops its quarters on both sides together (3.1.9).
		ways.push_back(aki.cls == PtsAki::kDot ? Way{aki.after + aki.before, aki.before} : Way{aki.after, 0.0});
	}
	if (cjk.hang && (aki.cls == PtsAki::kComma || aki.cls == PtsAki::kStop) && last.width > 0.0)
	{
		ways.push_back(Way{last.width, 0.0});
	}
	if (ways.empty() || (ways.size() == 1 && ways[0].trim == 0.0))
	{
		return trimmed;
	}
	const double width = span.x1 - span.x0;
	PtsSolverLine line = PtsMakeLine(items, span, justification);
	size_t chosen = 0;
	if (line.naturalWidth - ways[0].trim > width + 1e-6)
	{
		// How far the parts that shrink before punctuation's aki may, as
		// glued (engine.js's earlyShrink).
		PtsLineContext glueContext = ctx;
		glueContext.evaluation = PtsNewEvaluation();
		PtsGlueLine(stack, line, glueContext);
		double early = 0.0;
		for (const PtsExpansion& e : line.expansions)
		{
			double room = e.count > 0 ? std::max(e.natural, 0.0) : kPtsInfinity;
			const auto add = [&](double priority, double shrink)
			{
				const double taken = std::min(std::max(shrink, 0.0), room);
				room -= taken;
				if (priority < kPriorityAkiDot)
				{
					early += taken;
				}
			};
			add(e.priority, e.shrink);
			for (const PtsExpansionPart& part : e.more)
			{
				add(part.priority, part.shrink);
			}
		}
		chosen = ways.size() - 1;
		for (size_t w = 0; w < ways.size(); w++)
		{
			if (line.naturalWidth - ways[w].trim - early <= width + 1e-6)
			{
				chosen = w;
				break;
			}
		}
	}
	const Way& way = ways[chosen];
	if (way.trim > 0.0)
	{
		last.width -= way.trim;
		if (way.before > 0.0)
		{
			// Its aki before its ink dropped too: the ink moved back, and
			// no gap before it to shrink by that aki again.
			last.inkShift -= way.before;
			last.aki.before = 0.0;
		}
		trimmed = true;
	}
	return trimmed;
}

double PtsFirstBaseline(const PtsModifierStack& stack, double proposed, const PtsLineContext& ctx)
{
	double baseline = proposed;
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		double moved = baseline;
		if (modifier->FirstBaseline(moved, ctx) && std::isfinite(moved))
		{
			baseline = moved;
		}
	}
	return baseline;
}

bool PtsDirectionOf(const PtsModifierStack& stack, const PtsLineContext& ctx, PtsParagraphDirection& direction)
{
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		if (modifier->Direction(direction, ctx))
		{
			return true;
		}
	}
	return false;
}

PtsLanguageSettings PtsLanguageSettingsOf(const PtsModifierStack& stack, const PtsLineContext& ctx)
{
	PtsLanguageSettings out;
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		PtsLanguageSettings given;
		if (!modifier->LanguageSettings(given, ctx))
		{
			continue;
		}
		if (std::isnan(out.wordGapMax) && std::isfinite(given.wordGapMax))
		{
			out.wordGapMax = std::max(given.wordGapMax, 0.0);
		}
		if (out.wordGapDistribute < 0)
		{
			out.wordGapDistribute = given.wordGapDistribute;
		}
		if (out.lineBreak.empty() && (given.lineBreak == "strict" || given.lineBreak == "normal" || given.lineBreak == "loose"))
		{
			out.lineBreak = given.lineBreak;
		}
		if (out.autospace < 0)
		{
			out.autospace = given.autospace;
		}
		if (std::isnan(out.cjkMax) && std::isfinite(given.cjkMax))
		{
			out.cjkMax = std::max(given.cjkMax, 0.0);
		}
		if (out.lineHead < 0)
		{
			out.lineHead = given.lineHead;
		}
		if (out.jis < 0)
		{
			out.jis = given.jis;
		}
		if (out.hang < 0)
		{
			out.hang = given.hang;
		}
		if (out.pushIn < 0)
		{
			out.pushIn = given.pushIn;
		}
	}
	return out;
}

PtsWordGap PtsWordGapOf(const PtsModifierStack& stack, const PtsLineContext& ctx, const PtsWordGap& wordGap)
{
	const PtsLanguageSettings given = PtsLanguageSettingsOf(stack, ctx);
	PtsWordGap out = wordGap;
	if (!std::isnan(given.wordGapMax))
	{
		out.max = given.wordGapMax;
	}
	if (given.wordGapDistribute >= 0)
	{
		out.distribute = given.wordGapDistribute > 0;
	}
	return out;
}

bool PtsLeadOf(const PtsModifierStack& stack, const PtsLineContext& ctx, PtsLead& lead)
{
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		PtsLead defined;
		if (modifier->LineStart(defined, ctx) && (!defined.text.empty() || defined.space > 0.0))
		{
			lead = defined;
			lead.space = std::max(lead.space, 0.0);
			return true; // the earliest defined wins
		}
	}
	return false;
}

std::vector<int> PtsLineLevels(const PtsSolverLine& line, const PtsParagraphLevels& levels)
{
	const std::vector<PtsSolverItem>& items = line.items;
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

std::vector<int> PtsVisualOrder(const std::vector<int>& level, int base)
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

bool PtsSolveVisually(const PtsSolverLine& line, const std::vector<PtsPinGroup>& groups, bool isLastLine,
					  const std::vector<int>& order, const std::vector<int>& level, PtsSolution& solution)
{
	const int count = static_cast<int>(order.size());
	std::vector<int> at(count);
	for (int v = 0; v < count; v++)
	{
		at[order[v]] = v;
	}
	PtsSolverLine visual = line;
	for (int v = 0; v < count; v++)
	{
		visual.items[v] = line.items[order[v]];
	}
	for (PtsExpansion& e : visual.expansions)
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
	std::vector<PtsPinGroup> visualGroups = groups;
	for (PtsPinGroup& group : visualGroups)
	{
		for (PtsPin& pin : group)
		{
			if (pin.at == PtsPin::kItem && pin.index >= 0 && pin.index < count)
			{
				pin.index = at[pin.index];
			}
		}
	}
	solution = PtsSolve(visual, visualGroups, isLastLine);
	std::vector<double> xs(count, 0.0);
	for (int k = 0; k < count && at[k] < static_cast<int>(solution.xs.size()); k++)
	{
		xs[k] = solution.xs[at[k]];
	}
	solution.xs = xs;
	const auto back = [&order, count](std::vector<PtsPin>& pins)
	{
		for (PtsPin& pin : pins)
		{
			if (pin.at == PtsPin::kItem && pin.index >= 0 && pin.index < count)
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
	void EachNaturalCenter(const PtsSolverLine& line, const std::function<void(int item, int expansion, double center)>& visit)
	{
		const std::vector<PtsSolverItem>& items = line.items;
		const std::vector<PtsExpansion>& expansions = line.expansions;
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
				const PtsExpansion& expansion = expansions[e];
				if (expansion.kind == PtsExpansion::kGlyph)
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
	void AnchorOn(const PtsSolverLine& line, const std::u16string* text, PtsPin& pin)
	{
		if (pin.at != PtsPin::kSpace && pin.at != PtsPin::kLetter)
		{
			return;
		}
		const bool spaces = pin.at == PtsPin::kSpace;
		if (!spaces && (pin.letter == 0 || text == nullptr))
		{
			return;
		}
		const char32_t target = Folded(pin.letter, pin.matchCase);
		const double near = std::isfinite(pin.near) ? std::min(std::max(pin.near, 0.0), 1.0) : 0.0;
		const double middle = line.naturalWidth * near;
		int best = -1;
		double bestDistance = kPtsInfinity;
		EachNaturalCenter(line, [&](int item, int expansion, double center) {
			bool matches = false;
			if (spaces)
			{
				const PtsExpansion* e = expansion >= 0 ? &line.expansions[expansion] : nullptr;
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
			pin.at = spaces ? PtsPin::kExpansion : PtsPin::kItem;
			pin.index = best;
		}
	}
}

unsigned long long PtsNewEvaluation()
{
	static std::atomic<unsigned long long> evaluations(0);
	return ++evaluations;
}

bool PtsIsLetter(const std::u16string& text, int c, char32_t letter, bool matchCase)
{
	return c >= 0 && c < static_cast<int>(text.size()) && Folded(CodePointAt(text, c), matchCase) == Folded(letter, matchCase);
}

void PtsGlueLine(const PtsModifierStack& stack, PtsSolverLine& line, const PtsLineContext& ctx)
{
	// Each space glued, knowing where it is in the text.
	for (PtsExpansion& e : line.expansions)
	{
		const int next = e.after + 1;
		e.charIndex = next < static_cast<int>(line.items.size()) ? line.items[next].charIndex : -1;
		e.unit = e.kind == PtsExpansion::kLetter && e.after >= 0 ? line.items[e.after].unit : 0.0;
	}
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		modifier->GlueEach(line.expansions, ctx);
	}
	// A kashida inside a ligature a hook breaks (unligate) holds the
	// unligated word's extra width from the start, so its tatweel grows from
	// nothing.
	for (PtsExpansion& e : line.expansions)
	{
		e.unligate = e.ligature && e.unligate;
		if (e.unligate)
		{
			e.natural = e.ligatureWidth;
		}
	}
	PtsSetTabs(line); // glue may change natural
	line.naturalWidth = NaturalWidth(line.items, line.expansions);
}

void PtsLightHooks(const PtsModifierStack& stack, PtsLightLine& light, const PtsLineContext& ctx, std::vector<PtsPinGroup>& groups,
				   bool withAlign)
{
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		PtsRag rag;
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
	light.alignKnown = false;
	light.askAlign = [&stack, &light, &ctx]()
	{
		for (const std::shared_ptr<const PtsModifier>& modifier : stack)
		{
			double align = 0.0;
			if (modifier->Align(light, ctx, &align))
			{
				return align; // the earliest defined value wins, as with pins
			}
		}
		return light.align;
	};
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		modifier->Pins(light, ctx, groups);
	}
	if (withAlign)
	{
		light.GetAlign();
	}
	// What it captured goes out of scope.
	light.alignKnown = true;
	light.askAlign = nullptr;
}

void PtsBreakPenalty(const PtsModifierStack& stack, const PtsBreakCandidate& candidate, PtsEvaluation& evaluation)
{
	evaluation.penalty = candidate.penalty;
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		evaluation.penalty += modifier->BreakPenalty(candidate, evaluation.ctx);
	}
	evaluation.allowed = evaluation.penalty < kPtsForbidden;
}

PtsEvaluation PtsEvaluateLine(const PtsModifierStack& stack, const PtsSolverLine& line, const PtsLineContext& given,
							  const PtsBreakCandidate* candidate)
{
	PtsEvaluation evaluation;
	evaluation.ctx = given;
	evaluation.ctx.evaluation = PtsNewEvaluation();
	const PtsLineContext& ctx = evaluation.ctx;
	evaluation.line = line;
	PtsSolverLine& glued = evaluation.line;
	PtsGlueLine(stack, glued, ctx);

	// Its light line, for align, rag and pins.
	PtsLightLine light;
	light.span = glued.span;
	light.naturalWidth = glued.naturalWidth;
	for (const PtsExpansion& e : glued.expansions)
	{
		light.shrink += e.shrink;
		light.stretch += e.stretch;
		// Finite stretch, as PtsSumsOf counts it.
		double stretch = FiniteStretch(e.stretch);
		for (const PtsExpansionPart& part : e.more)
		{
			light.shrink += part.shrink;
			light.stretch += part.stretch;
			stretch += FiniteStretch(part.stretch);
		}
		if (IsWordSpace(e))
		{
			light.spaceNatural += e.natural;
			light.spaceStretch += stretch;
		}
		if (e.overstretch)
		{
			light.softNatural += e.natural;
			light.softStretch += stretch;
		}
	}
	if (candidate != nullptr)
	{
		light.endChar = candidate->charIndex;
	}
	light.baseline = glued.baseline;
	std::vector<PtsPinGroup> groups;
	PtsLightHooks(stack, light, ctx, groups);
	glued.align = light.align;
	glued.ragZone = light.ragZone;
	glued.ragTarget = light.ragTarget;
	glued.ragLastLine = light.ragLastLine;
	for (PtsPinGroup& group : groups)
	{
		for (PtsPin& pin : group)
		{
			AnchorOn(glued, ctx.text, pin);
		}
	}
	if (!glued.tabPins.empty())
	{
		// The tabs' pins first; a modifier's that contradicts them is
		// dropped, as a preferred pin that can't be met is.
		for (PtsPinGroup& group : groups)
		{
			for (PtsPin& pin : group)
			{
				pin.required = false;
			}
		}
		groups.insert(groups.begin(), glued.tabPins);
	}
	bool solved = false;
	if (ctx.levels != nullptr)
	{
		const std::vector<int> level = PtsLineLevels(glued, *ctx.levels);
		const std::vector<int> order = PtsVisualOrder(level, ctx.levels->level);
		solved = !order.empty() && PtsSolveVisually(glued, groups, ctx.isLastLine, order, level, evaluation.solution);
	}
	if (!solved)
	{
		evaluation.solution = PtsSolve(glued, groups, ctx.isLastLine);
	}
	evaluation.fits = evaluation.solution.feasible;
	if (candidate != nullptr)
	{
		PtsBreakPenalty(stack, *candidate, evaluation);
	}
	return evaluation;
}

PtsSpan PtsLineSpan(const PtsModifierStack& stack, const PtsSpan& slot, const std::vector<PtsSolverItem>& remaining,
					const PtsLineContext& ctx)
{
	PtsSpan span = slot;
	PtsLineContext told = ctx;
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		told.span = span;
		PtsSpan narrowed = span;
		if (modifier->LineSpan(narrowed, remaining, told) && narrowed.x1 >= narrowed.x0)
		{
			span = narrowed;
		}
	}
	return span;
}

PtsState PtsFinishLine(const PtsModifierStack& stack, const PtsEvaluation& evaluation)
{
	std::vector<PtsState> results;
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		if (modifier->HasLineEnd())
		{
			results.push_back(modifier->LineEnd(evaluation, evaluation.ctx));
		}
	}
	return PtsMergeObjects(results);
}

bool PtsIndentAfter(const PtsEvaluation& evaluation, double& x)
{
	const std::vector<PtsSolverItem>& items = evaluation.line.items;
	const std::vector<double>& xs = evaluation.solution.xs;
	for (size_t k = std::min(items.size(), xs.size()); k > 0; k--)
	{
		if (items[k - 1].charIndex >= 0 && items[k - 1].character == kPtsIndentToHere)
		{
			x = xs[k - 1];
			return true;
		}
	}
	return false;
}

void PtsPlaceLine(const PtsModifierStack& stack, PtsEvaluation& line)
{
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		if (modifier->HasPlaceLine())
		{
			modifier->PlaceLine(line, line.ctx);
		}
	}
}

PtsState PtsFinishParagraph(const PtsModifierStack& stack, std::vector<PtsEvaluation> lines, const PtsState& before)
{
	if (lines.empty())
	{
		return before;
	}
	for (PtsEvaluation& line : lines)
	{
		PtsPlaceLine(stack, line);
	}
	PtsLineContext ctx = lines.back().ctx;
	ctx.evaluation = 0; // not the last line's
	ctx.lineState = PtsFinishLine(stack, lines.back());
	ctx.state = before;
	ctx.isLastLine = true;
	std::vector<PtsState> results = {before};
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		if (modifier->HasParagraphEnd())
		{
			results.push_back(modifier->ParagraphEnd(lines, ctx));
		}
	}
	return PtsMergeObjects(results);
}

bool PtsHasParagraphState(const PtsModifierStack& stack)
{
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		if (modifier->HasParagraphEnd())
		{
			return true;
		}
	}
	return false;
}

bool PtsHasStyleRuns(const PtsModifierStack& stack)
{
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		if (modifier->HasStyleRuns())
		{
			return true;
		}
	}
	return false;
}

std::vector<PtsStyleRun> PtsRestyleRuns(const PtsModifierStack& stack, const std::vector<PtsStyleRun>& given, int length,
										const PtsLineContext& ctx)
{
	// Each character's run, from which the next modifier's runs take what they leave out.
	std::vector<PtsStyleRun> characters(std::max(length, 0));
	for (const PtsStyleRun& run : given)
	{
		for (int k = std::max(run.start, 0); k < std::min(run.end, length); k++)
		{
			characters[k] = run;
		}
	}
	const auto runsOf = [&characters, length]()
	{
		std::vector<PtsStyleRun> runs;
		for (int k = 0; k < length; k++)
		{
			const PtsStyleRun& c = characters[k];
			if (!runs.empty() && runs.back().fontSize == c.fontSize && runs.back().leading == c.leading &&
				runs.back().autoLeading == c.autoLeading && runs.back().noBreak == c.noBreak)
			{
				runs.back().end = k + 1;
				continue;
			}
			PtsStyleRun run = c;
			run.start = k;
			run.end = k + 1;
			runs.push_back(run);
		}
		return runs;
	};
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		std::vector<PtsStyleRun> runs = runsOf();
		if (!modifier->HasStyleRuns() || !modifier->StyleRuns(runs, ctx))
		{
			continue;
		}
		std::vector<PtsStyleRun> next = characters;
		for (const PtsStyleRun& run : runs)
		{
			for (int k = std::max(run.start, 0); k < std::min(run.end, length); k++)
			{
				PtsStyleRun& c = next[k];
				const PtsStyleRun& before = characters[k];
				c.fontSize = run.fontSize > 0.0 ? run.fontSize : before.fontSize;
				const bool keepsLeading = run.leading <= 0.0 && !run.autoLeading;
				c.leading = keepsLeading ? before.leading : run.leading;
				c.autoLeading = keepsLeading ? before.autoLeading : run.autoLeading;
				c.noBreak = run.noBreak; // as the runs say, as engine.js's: left out is off
			}
		}
		characters = next;
	}
	return runsOf();
}

bool PtsHasLineState(const PtsModifierStack& stack)
{
	for (const std::shared_ptr<const PtsModifier>& modifier : stack)
	{
		if (modifier->HasLineEnd())
		{
			return true;
		}
	}
	return false;
}

bool PtsInHyphenationZone(const PtsEvaluation& line, double zone)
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

int PtsBestLine(int count, const std::function<double(int)>& naturalWidth, double width,
				const std::function<const PtsEvaluation&(int)>& evaluate, const std::function<bool(int)>& isInside, double tolerance,
				bool pushIn)
{
	if (count <= 0)
	{
		return -1;
	}
	const auto fits = [&evaluate](int n) { return evaluate(n).fits; };
	const auto inside = [&isInside](int n) { return isInside && isInside(n); };
	const int longest = LongestFitting(count, fits, GuessIndex(count, naturalWidth, width));
	if (longest < 0)
	{
		return -1;
	}
	// The longest end that isn't inside a word, and the breaks inside the
	// word after it, from the longest: the longest allowed one that fits,
	// else (any) the longest that fits.
	int regular = longest;
	while (regular >= 0 && inside(regular))
	{
		regular--;
	}
	const auto broken = [&](bool any)
	{
		for (int n = longest; n > regular; n--)
		{
			if (evaluate(n).fits && (any || evaluate(n).allowed))
			{
				return n;
			}
		}
		return -1;
	};
	if (regular < 0)
	{
		return broken(true); // not even the first word fits: broken inside it
	}
	// The longest allowed break, and the allowed one before it.
	const auto allowedBelow = [&](int n)
	{
		while (n >= 0 && (inside(n) || !(evaluate(n).fits && evaluate(n).allowed)))
		{
			n--;
		}
		return n;
	};
	const int best = allowedBelow(regular);
	if (best < 0)
	{
		return regular;
	}
	const int before = allowedBelow(best - 1);
	const auto total = [&evaluate](int n) { return evaluate(n).solution.cost.total + evaluate(n).penalty; };
	// Pushing in first, a line that fits by shrinking is kept.
	const int line = before >= 0 && !(pushIn && Shrunk(evaluate(best))) && total(before) < total(best) ? before : best;
	if (evaluate(line).solution.cost.glue <= tolerance)
	{
		return line;
	}
	// Stretched too far: the next word may be broken, if that's allowed and better.
	const int inWord = broken(false);
	return inWord >= 0 && total(inWord) < total(line) ? inWord : line;
}

bool PtsSharesAcrossLines(const PtsModifierStack& stack)
{
	// The modifiers in ../modifiers whose hooks read neither ctx.lineIndex
	// nor line.baseline, and the C++ ones. Not alternate-left-right-rag,
	// alternate-justified-rag, rag-shaper, rag-pattern, rag-no-word-on-air,
	// relative-indent, run-in-paragraphs or shift-paragraph-ends.
	static const char* const kReadNeither[] = {
		"justify", "justify-all", "semi-justify", "align-center", "flush-right", "short-last-line-to-end", "bind-short-words",
		"avoid-runts", "soft-justify", "tex-justify", "stretch-sentence-spaces", "center-on-word-space", "center-on-letter", "mesostic",
		"cascading-word-sizes", "paragraph-direction", "kashida", "center-verse", "max-chars", "korean-breaks", "japanese", "size-justify",
		"balance-ragged-lines", "bind-patterns", "french-spacing", "spacing-patterns",
	};
	return std::all_of(stack.begin(), stack.end(), [](const std::shared_ptr<const PtsModifier>& modifier)
	{
		return std::any_of(std::begin(kReadNeither), std::end(kReadNeither),
						   [&modifier](const char* id) { return std::strcmp(id, modifier->GetID()) == 0; });
	});
}

namespace
{
	/** PtsBreakParagraph's search, with paragraph.tolerance as it is: the best
		breaks, their demerits, and whether one of their lines ends its parcel
		(paragraph.endsParcel) and one is past the tolerance. */
	std::vector<PtsBreak> BreakParagraph(const PtsParagraph& paragraph, double& bestDemerits, double& loosest, bool& crossesParcels)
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
			PtsLineStart at;
			/** The span its line went in. */
			PtsSpan lineSpan;
			/** Its line's cost. */
			double lineCost;
		};
		// Slot first, so a node's empty slot comes after it. A node's hyphens are
		// the hyphenated lines in a row it ends.
		typedef std::tuple<int, int, int, int, PtsState, double> Key;
		typedef std::map<Key, int> NodesAt;
		std::vector<Node> all = {Node{0, 0, 1, 0.0, -1, -1, paragraph.start, PtsSpan(), 0.0}};
		std::map<int, NodesAt> nodes = {
			{0, NodesAt{{Key(0, paragraph.start.lineIndex, paragraph.start.hyphens, 1, paragraph.start.lineState, IndentKey(paragraph.start)), 0}}}}; // by position
		const auto add = [&all, &nodes](const Node& node)
		{
			NodesAt& there = nodes[node.position];
			const Key key(node.slot, node.at.lineIndex, node.at.hyphens, node.fitness, node.at.lineState, IndentKey(node.at));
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
		std::map<std::tuple<int, int, int, bool, PtsState, double>, std::vector<TentativeLine>> shared;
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
			const double best = ranked.empty() ? kPtsInfinity : ranked.front();
			const double worst = std::min(best + kPruneMargin, ranked.size() > kMaxNodes ? ranked[kMaxNodes - 1] : kPtsInfinity);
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
				const std::tuple<int, int, int, bool, PtsState, double> key(position, node.slot, node.at.lineIndex, blocked, node.at.lineState,
																			IndentKey(node.at));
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
							add(Node{position, skipped, node.fitness, node.demerits, index, node.slot, node.at, line.span, 0.0});
						}
						continue;
					}
					double demerits = (kLinePenalty + line.cost) * (kLinePenalty + line.cost) +
									  (line.penalty < 0 ? -1 : 1) * line.penalty * line.penalty * (line.zoned ? 2 : 1);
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
					PtsLineStart at;
					at.lineIndex = node.at.lineIndex + 1;
					at.lineState = line.lineState;
					at.hyphens = line.hyphen ? node.at.hyphens + 1 : 0;
					at.indented = line.indented || node.at.indented;
					at.indent = line.indented ? line.indent : node.at.indent;
					add(Node{line.end, paragraph.next(line.slot, line.end), line.fitness,
							 node.demerits + demerits, index, line.slot, at, line.span, line.cost});
				}
			}
			// The lines from this position are done with; keep memory bounded.
			sharedLines.clear();
			shared.erase(shared.begin(), shared.lower_bound(std::make_tuple(position + 1, std::numeric_limits<int>::min(),
																			  std::numeric_limits<int>::min(), false, PtsState(),
																			  -kPtsInfinity)));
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
		std::vector<PtsBreak> breaks;
		bestDemerits = best >= 0 ? all[best].demerits : kPtsInfinity;
		loosest = 0.0;
		crossesParcels = false;
		for (int n = best; n >= 0 && all[n].previous >= 0; n = all[n].previous)
		{
			if (all[n].position != all[all[n].previous].position) // else the slot was left empty
			{
				breaks.push_back(PtsBreak{all[n].lineSlot, all[n].position, all[n].lineSpan});
				loosest = std::max(loosest, all[n].lineCost);
				crossesParcels = crossesParcels || (paragraph.endsParcel && paragraph.endsParcel(all[n].lineSlot, all[n].position));
			}
		}
		std::reverse(breaks.begin(), breaks.end());
		return breaks;
	}
}

std::vector<PtsBreak> PtsBreakParagraph(const PtsParagraph& paragraph)
{
	double demerits = 0.0;
	double loosest = 0.0;
	bool crossesParcels = false;
	std::vector<PtsBreak> breaks = BreakParagraph(paragraph, demerits, loosest, crossesParcels);
	if (crossesParcels && loosest > paragraph.tolerance)
	{
		// A parcel's last line can't take a hyphen, and a line stretched past
		// the tolerance, there or where the lines were moved to spare it: any
		// line may be as loose, so the paragraph's are loose more evenly, as
		// Adobe's Paragraph Composer sets them (plan-parity.md 3.7). Not for
		// a paragraph in one parcel, which is set as the demo sets it.
		PtsParagraph loose = paragraph;
		loose.tolerance = loosest;
		double looseDemerits = 0.0;
		std::vector<PtsBreak> looser = BreakParagraph(loose, looseDemerits, loosest, crossesParcels);
		if (looseDemerits < demerits)
		{
			breaks.swap(looser);
		}
	}
	return breaks;
}

// End, PtsEngine.cpp.
