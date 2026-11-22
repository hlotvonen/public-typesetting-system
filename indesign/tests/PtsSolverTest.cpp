//========================================================================================
//
//  Solver tests: tests/solver.test.mjs's cases, against PtsSolver. Run with
//  indesign/tests/run.sh.
//
//========================================================================================

#include "PtsSolver.h"
#include "PtsTest.h"

#include <algorithm>

using namespace PtsTest;

namespace
{
	std::string Id(const PtsPin& pin)
	{
		switch (pin.at)
		{
			case PtsPin::kStart: return "start";
			case PtsPin::kEnd: return "end";
			case PtsPin::kExpansion: return "expansion " + std::to_string(pin.index);
			case PtsPin::kItem: return "item " + std::to_string(pin.index);
			case PtsPin::kSpace: return "space";
			case PtsPin::kLetter: return "letter";
		}
		return "";
	}

	void Ids(const std::vector<PtsPin>& pins, const std::vector<std::string>& expected)
	{
		std::vector<std::string> ids;
		for (const PtsPin& pin : pins)
		{
			ids.push_back(Id(pin));
		}
		if (ids != expected)
		{
			std::string text = "pins";
			for (const std::string& id : ids)
			{
				text += " [" + id + "]";
			}
			Fail(text);
		}
	}

	// A line from a pattern: each letter is 10 wide, each space 5.
	PtsSolverLine Line(const std::string& pattern, double x0 = 0.0, double x1 = 100.0)
	{
		PtsSolverLine line;
		for (char c : pattern)
		{
			PtsSolverItem item;
			item.isSpace = c == ' ';
			item.width = item.isSpace ? 5.0 : 10.0;
			line.items.push_back(item);
		}
		int last = static_cast<int>(line.items.size()) - 1;
		while (last >= 0 && line.items[last].isSpace)
		{
			last--;
		}
		for (int k = 0; k <= last; k++)
		{
			line.naturalWidth += line.items[k].width;
		}
		line.expansions = PtsFindExpansions(line.items);
		line.span.x0 = x0;
		line.span.x1 = x1;
		return line;
	}

	PtsSolverLine Glue(PtsSolverLine line, double shrink, double stretch)
	{
		for (PtsExpansion& e : line.expansions)
		{
			e.shrink = shrink == kPtsInfinity ? kPtsInfinity : e.natural * shrink;
			e.stretch = stretch == kPtsInfinity ? kPtsInfinity : e.natural * stretch;
		}
		return line;
	}

	PtsPin Pin(PtsPin::At at, int index, double x, bool required)
	{
		PtsPin pin;
		pin.at = at;
		pin.index = index;
		pin.x = x;
		pin.required = required;
		return pin;
	}

	PtsPin Start(double x, bool required = false) { return Pin(PtsPin::kStart, 0, x, required); }
	PtsPin End(double x, bool required = false) { return Pin(PtsPin::kEnd, 0, x, required); }
	PtsPin ExpansionPin(int expansion, double x, bool required = false) { return Pin(PtsPin::kExpansion, expansion, x, required); }
	PtsPin ItemPin(int item, double x, bool required = false) { return Pin(PtsPin::kItem, item, x, required); }

	PtsExpansion Letter(int after, double shrink, double stretch, double priority = 0.0)
	{
		PtsExpansion e;
		e.after = after;
		e.count = 0;
		e.kind = PtsExpansion::kLetter;
		e.shrink = shrink;
		e.stretch = stretch;
		e.priority = priority;
		return e;
	}

	/** Demerits growing as the square of the room, as solver.test.mjs's:
		(10 + cost)^2 = 100 (1 + (room / kPtsRagRoom)^2). */
	double RaggedCost(double unused, double /*width*/)
	{
		return 10.0 * std::sqrt(1.0 + std::pow(unused / kPtsRagRoom, 2.0)) - 10.0;
	}
}

int main()
{
	const double inf = kPtsInfinity;

	Test("no pins: natural spacing from the span start", []
	{
		const PtsSolution s = PtsSolve(Line("ab cd", 20, 100), {});
		Ok(s.feasible, "feasible");
		NearAll(s.xs, {20, 30, 40, 45, 55});
		Ok(s.kept.empty(), "kept");
	});

	Test("start and end pins justify the line", [&]
	{
		// Natural 45 in a span of 100: the one expansion grows from 5 to 60.
		const PtsSolution s = PtsSolve(Glue(Line("ab cd"), 0, inf), {{Start(0), End(100)}});
		Ok(s.feasible, "feasible");
		NearAll(s.xs, {0, 10, 20, 80, 90});
		Ok(s.kept.size() == 2, "kept");
		Near(s.ratios[0], 12);
	});

	Test("a preferred group that can't be met is dropped whole", []
	{
		// Stretch to 2× natural isn't enough to fill 100.
		const PtsSolution s = PtsSolve(Glue(Line("ab cd"), 0, 1), {{Start(0), End(100)}});
		Ok(s.feasible, "feasible");
		Ok(s.kept.empty(), "kept");
		Ids(s.dropped, {"start", "end"});
		NearAll(s.xs, {0, 10, 20, 25, 35});
	});

	Test("dropping a group costs a million, or the highest of its pins' dropCost", []
	{
		auto dropped = [](PtsPin a, PtsPin b)
		{
			return PtsSolve(Glue(Line("ab cd"), 0, 1), {{a, b}}).cost.dropped;
		};
		Near(dropped(Start(0), End(100)), kPtsDroppedPenalty);
		PtsPin free = Start(0);
		free.dropCost = 0;
		PtsPin some = End(100);
		some.dropCost = 50;
		Near(dropped(free, some), 50);
		some.dropCost = 0;
		Near(dropped(free, some), 0);
	});

	Test("two groups pinning the same point keep it once", [&]
	{
		const PtsSolution s = PtsSolve(Glue(Line("ab cd"), 0, inf), {{Start(0), End(100)}, {Start(0)}});
		Ok(s.kept.size() == 2, "kept");
		Ok(s.dropped.empty(), "dropped");
	});

	Test("a later group that conflicts with an earlier one is dropped", [&]
	{
		const PtsSolution s = PtsSolve(Glue(Line("ab cd"), 0, inf), {{Start(0), End(100)}, {End(90)}});
		Ids(s.kept, {"start", "end"});
		Ids(s.dropped, {"end"});
	});

	Test("required pins decide feasibility", []
	{
		// Expansion 0 centered at 50: "ab" (20) left of it fits, natural spacing.
		const PtsSolution fits = PtsSolve(Line("ab cd"), {{ExpansionPin(0, 50, true)}});
		Ok(fits.feasible, "fits");
		NearAll(fits.xs, {27.5, 37.5, 47.5, 52.5, 62.5});
		// At x 10 the left half (20 + 2.5) sticks out of the span.
		const PtsSolution fails = PtsSolve(Line("ab cd"), {{ExpansionPin(0, 10, true)}});
		Ok(!fails.feasible, "fails");
	});

	Test("a required item pin places the item's center", []
	{
		const PtsSolution s = PtsSolve(Line("ab cd"), {{ItemPin(3, 50, true)}});
		Ok(s.feasible, "feasible");
		Near(s.xs[3] + 5, 50);
	});

	Test("with infinite stretch, only infinite expansions stretch", [&]
	{
		PtsSolverLine l = Line("ab cd ef");
		l.expansions[0].stretch = inf;
		l.expansions[1].stretch = 100;
		const PtsSolution s = PtsSolve(l, {{Start(0), End(100)}});
		// Natural 70, so expansion 0 takes all 30.
		NearAll(s.xs, {0, 10, 20, 55, 65, 75, 80, 90});
	});

	Test("infinite stretch goes to the lowest priority that has it", [&]
	{
		PtsSolverLine l = Line("ab cd ef");
		l.expansions[0].stretch = inf;
		l.expansions[1].stretch = inf;
		l.expansions[1].priority = 0.5; // Stretch sentence spaces' fallback
		const PtsSolution s = PtsSolve(l, {{Start(0), End(100)}});
		NearAll(s.xs, {0, 10, 20, 55, 65, 75, 80, 90});
	});

	Test("an overflowing line is fully shrunk and infeasible", []
	{
		// Natural 80 in a span of 50; spaces may shrink by half, to 75.
		const PtsSolution s = PtsSolve(Glue(Line("abc de fg", 0, 50), 0.5, 0), {});
		Ok(!s.feasible, "infeasible");
		NearAll(s.xs, {0, 10, 20, 30, 32.5, 42.5, 52.5, 55, 65});
	});

	Test("a line that fits by shrinking is shrunk only as much as needed", []
	{
		// Natural 80 in a span of 72: 8 of the 10 shrinkable points are used.
		const PtsSolution s = PtsSolve(Glue(Line("abc de fg", 0, 72), 1, 0), {});
		Ok(s.feasible, "feasible");
		Near(s.xs[8] + 10, 72);
	});

	Test("align places a line no pin holds", [&]
	{
		PtsSolverLine centered = Line("ab cd");
		centered.align = 0.5;
		Near(PtsSolve(centered, {}).xs[0], (100 - 45) / 2.0);
		PtsSolverLine right = Line("ab cd", 20, 100);
		right.align = 1;
		Near(PtsSolve(right, {}).xs[4] + 10, 100);
		// Pins win over align.
		PtsSolverLine pinned = Glue(Line("ab cd"), 0, inf);
		pinned.align = 0.5;
		Near(PtsSolve(pinned, {{Start(0), End(100)}}).xs[0], 0);
	});

	Test("align doesn't move an overflowing line off the span start", []
	{
		PtsSolverLine l = Line("abc de fg", 0, 50);
		l.align = 1;
		Near(PtsSolve(l, {}).xs[0], 0);
	});

	Test("pins out of order are infeasible", [&]
	{
		const PtsSolution s = PtsSolve(Glue(Line("ab cd"), 1, inf), {{Start(60, true), End(40, true)}});
		Ok(!s.feasible, "infeasible");
	});

	Test("an expansion without items (letterspacing) stretches between two letters", [&]
	{
		PtsSolverLine l = Line("ab");
		l.expansions.push_back(Letter(0, 0, inf));
		const PtsSolution s = PtsSolve(l, {{Start(0), End(100)}});
		Ok(s.feasible, "feasible");
		NearAll(s.xs, {0, 90});
	});

	Test("a pin on a zero-width expansion lands between its letters", []
	{
		PtsSolverLine l = Line("abcd");
		l.expansions.push_back(Letter(1, 0, 0));
		const PtsSolution s = PtsSolve(l, {{ExpansionPin(0, 50, true)}});
		NearAll(s.xs, {30, 40, 50, 60});
	});

	Test("cost: a ragged line costs by the room it leaves, except the last line", []
	{
		// Natural 90 in 100: 10 unused.
		Near(PtsSolve(Line("abc def gh"), {}).cost.total, RaggedCost(10, 100));
		// Natural 45 in 100: 55 unused, in points, not a share of the measure.
		Near(PtsSolve(Line("ab cd"), {}).cost.total, RaggedCost(55, 100));
		Near(PtsSolve(Line("ab cd"), {}, true).cost.total, 0);
	});

	Test("cost: room a ragged line leaves past its ragZone costs more, steeply", []
	{
		// Natural 90 in 100: 10 unused. Within a zone of 20 it costs as usual;
		// past a zone of 8 by 2, a quarter of the zone; past a zone of 1 by 9, not
		// capped, so it costs more than past a zone of 2 by 8; past a zone of 0, 10000 more.
		const auto zoned = [](double zone)
		{
			PtsSolverLine l = Line("abc def gh");
			l.ragZone = zone;
			return l;
		};
		Near(PtsSolve(zoned(20), {}).cost.total, RaggedCost(10, 100));
		Near(PtsSolve(zoned(8), {}).cost.total, RaggedCost(10, 100) + 100 * std::pow(2.0 / 8, 3));
		Near(PtsSolve(zoned(1), {}).cost.total, RaggedCost(10, 100) + 100 * std::pow(9.0, 3));
		Near(PtsSolve(zoned(2), {}).cost.total, RaggedCost(10, 100) + 100 * std::pow(4.0, 3));
		Near(PtsSolve(zoned(0), {}).cost.total, 2 * RaggedCost(10, 100) + 10000);
		Near(PtsSolve(zoned(1), {}, true).cost.total, 0);
		// Unless ragLastLine: then a last line costs as the others.
		PtsSolverLine last = zoned(2);
		last.ragLastLine = true;
		Near(PtsSolve(last, {}, true).cost.total, RaggedCost(10, 100) + 100 * std::pow(4.0, 3));
	});

	Test("cost: ragTarget measures the usual ragged cost from the room it asks for", []
	{
		// Natural 90 in 100: 10 unused. A target of 10 costs nothing; one of 30
		// costs as 20 unused; past a zone of 25 the steep part is still from the zone.
		const auto targeted = [](const char* text, double zone, double target)
		{
			PtsSolverLine l = Line(text);
			l.ragZone = zone;
			l.ragTarget = target;
			return l;
		};
		const double none = std::numeric_limits<double>::quiet_NaN();
		Near(PtsSolve(targeted("abc def gh", none, 10), {}).cost.total, 0);
		Near(PtsSolve(targeted("abc def gh", none, 30), {}).cost.total, RaggedCost(20, 100));
		Near(PtsSolve(targeted("abc def gh", 36, 30), {}).cost.total, 100 * std::pow(20.0 / 6, 3));
		Near(PtsSolve(targeted("abc def gh", 36, 14), {}).cost.total, 100 * std::pow(4.0 / 22, 3));
		Near(PtsSolve(targeted("ab cd", 50, 15), {}).cost.total, 100 * std::pow(40.0 / 35, 3) + 100 * std::pow(5.0 / 50, 3));
	});

	Test("cost: shrinking costs its badness", []
	{
		// 8 of 10 shrinkable points used: ratio 0.8.
		const PtsSolution s = PtsSolve(Glue(Line("abc de fg", 0, 72), 1, 0), {});
		Near(s.cost.glue, 100 * std::pow(0.8, 3));
		Near(s.cost.ragged, 0);
	});

	Test("cost: infinite stretch is measured against natural width", [&]
	{
		// Natural 70 in 80: the two spaces (10) grow by 10, ratio 1.
		const PtsSolution s = PtsSolve(Glue(Line("ab cd ef", 0, 80), 0, inf), {{Start(0), End(80)}});
		Near(s.cost.total, 100);
		// Very loose lines aren't capped, so they can still be told apart: the
		// one space grows by 55, 11 times its width.
		const PtsSolution loose = PtsSolve(Glue(Line("ab cd"), 0, inf), {{Start(0), End(100)}});
		Near(loose.cost.total, 100 * std::pow(11.0, 3));
	});

	Test("cost: a dropped group adds a penalty", []
	{
		const PtsSolution s = PtsSolve(Glue(Line("ab cd"), 0, 1), {{Start(0), End(100)}});
		Near(s.cost.dropped, kPtsDroppedPenalty);
		Near(s.cost.total, kPtsDroppedPenalty + RaggedCost(55, 100));
	});

	Test("cost: a pinned axis counts the unused width on both sides", []
	{
		// "ab" and "cd" (20 each) around a space pinned at 50: 27.5 free on each side.
		const PtsSolution s = PtsSolve(Line("ab cd"), {{ExpansionPin(0, 50, true)}});
		Near(s.cost.ragged, RaggedCost(55, 100));
	});

	Test("overstretch: TeX's glue stretches past its stretch, at a badness over 100", []
	{
		// Natural 70 in 100; each space stretches 5, but the line needs 30.
		const PtsSolution hard = PtsSolve(Glue(Line("ab cd ef"), 0, 1), {{Start(0), End(100)}});
		Ok(hard.kept.empty(), "hard kept");
		PtsSolverLine l = Glue(Line("ab cd ef"), 0, 1);
		for (PtsExpansion& e : l.expansions)
		{
			e.overstretch = true;
		}
		const PtsSolution soft = PtsSolve(l, {{Start(0), End(100)}});
		Ok(soft.kept.size() == 2, "soft kept");
		NearAll(soft.xs, {0, 10, 20, 40, 50, 60, 80, 90});
		Near(soft.cost.glue, 100 * std::pow(3.0, 3));
	});

	Test("overstretch: hard expansions take their full stretch, soft ones the rest", []
	{
		PtsSolverLine l = Glue(Line("ab cd ef"), 0, 1);
		l.expansions[0].overstretch = true;
		const PtsSolution s = PtsSolve(l, {{Start(0), End(100)}});
		// Expansion 1 grows by its 5, expansion 0 by the other 25.
		NearAll(s.xs, {0, 10, 20, 50, 60, 70, 80, 90});
	});

	Test("gather: the last expansion in the text that gathers takes all the stretch, the line costed as if it hadn't", []
	{
		// As in overstretch: natural 70 in 100, each space stretching 5,
		// both soft. Gathering, the later one takes all 30.
		const auto line = [](int char0, int char1, bool gather0, bool gather1)
		{
			PtsSolverLine l = Glue(Line("ab cd ef"), 0, 1);
			l.expansions[0].charIndex = char0;
			l.expansions[1].charIndex = char1;
			l.expansions[0].gather = gather0;
			l.expansions[1].gather = gather1;
			for (PtsExpansion& e : l.expansions)
			{
				e.overstretch = true;
			}
			return PtsSolve(l, {{Start(0), End(100)}});
		};
		const PtsSolution s = line(2, 5, true, true);
		NearAll(s.widths, {5, 35});
		NearAll(s.xs, {0, 10, 20, 25, 35, 45, 80, 90});
		Near(s.cost.glue, 100 * std::pow(3.0, 3));
		// The last in the text, not on the line: a run set right to left.
		NearAll(line(5, 2, true, true).widths, {35, 5});
		// One that doesn't gather stretches no more.
		NearAll(line(2, 5, true, false).widths, {35, 5});
		// Shrinking is as before.
		PtsSolverLine tight = Glue(Line("ab cd ef", 0, 66), 1, 0);
		tight.expansions[1].gather = true;
		NearAll(PtsSolve(tight, {{Start(0), End(66)}}).widths, {3, 3});
	});

	Test("fitness classes follow TeX: tight, decent, loose, very loose", []
	{
		const auto justified = [](double x1, double shrink, double stretch)
		{
			return PtsSolve(Glue(Line("ab cd ef", 0, x1), shrink, stretch), {{Start(0), End(x1)}});
		};
		// Shrink 8 of 10: badness 51, tight.
		Ok(justified(62, 1, 0).fitness == 0, "tight");
		Ok(PtsSolve(Line("ab cd"), {}).fitness == 1, "decent");
		// Stretch 8 of 10: loose. Past its stretch: very loose.
		Ok(justified(78, 0, 1).fitness == 2, "loose");
		PtsSolverLine l = Glue(Line("ab cd ef", 0, 90), 0, 1);
		for (PtsExpansion& e : l.expansions)
		{
			e.overstretch = true;
		}
		Ok(PtsSolve(l, {{Start(0), End(90)}}).fitness == 3, "very loose");
	});

	Test("priorities: lower priorities stretch first", []
	{
		// Natural 70 in 78: the space expansion (priority 0) can take 5, the
		// letterspacing (priority 1) the other 3.
		PtsSolverLine l = Line("ab cd ef", 0, 78);
		l.expansions[0].stretch = 5;
		l.expansions[1].stretch = 0;
		l.expansions.push_back(Letter(0, 0, 100, 1));
		const PtsSolution s = PtsSolve(l, {{Start(0), End(78)}});
		NearAll(s.widths, {10, 5, 3});
		Near(s.xs[1], 13);
	});

	Test("letterspacing may shrink below zero", []
	{
		PtsSolverLine l = Line("abcd", 0, 37);
		for (int after : {0, 1, 2})
		{
			l.expansions.push_back(Letter(after, 2, 0, 1));
		}
		const PtsSolution s = PtsSolve(l, {{Start(0), End(37)}});
		Ok(s.feasible, "feasible");
		NearAll(s.xs, {0, 9, 18, 27});
	});

	Test("a glyph that is its own expansion: parts by priority, and pins at its center", []
	{
		// "ab" with b scalable: a width part (priority 2, up to 4) before a scale
		// part (priority 3, up to 10). Natural 20 in 26 needs 6: 4 + 2.
		PtsSolverLine l = Line("ab", 0, 26);
		PtsExpansion glyph;
		glyph.after = 0;
		glyph.count = 1;
		glyph.kind = PtsExpansion::kGlyph;
		glyph.natural = 10;
		glyph.stretch = 4;
		glyph.priority = 2;
		PtsExpansionPart scale;
		scale.priority = 3;
		scale.stretch = 10;
		glyph.more.push_back(scale);
		l.expansions.push_back(glyph);
		const PtsSolution s = PtsSolve(l, {{Start(0), End(26)}});
		NearAll(s.widths, {16});
		NearAll(s.parts[0], {4, 2});
		// Pinning b's center at 50 places the glyph expansion's center there.
		const PtsSolution pinned = PtsSolve(Line("ab"), {{ItemPin(1, 50, true)}});
		Near(pinned.xs[1] + 5, 50);
		PtsSolverLine own = Line("ab");
		PtsExpansion wide;
		wide.after = 0;
		wide.count = 1;
		wide.kind = PtsExpansion::kGlyph;
		wide.natural = 12;
		own.expansions.push_back(wide);
		own.naturalWidth = 22;
		const PtsSolution scaled = PtsSolve(own, {{ItemPin(1, 50, true)}});
		Near(scaled.xs[1] + 6, 50);
	});

	Test("overstretch without any stretch shares by natural width, infinitely bad", []
	{
		PtsSolverLine l = Line("ab cd ef");
		for (PtsExpansion& e : l.expansions)
		{
			e.overstretch = true;
		}
		const PtsSolution s = PtsSolve(l, {{Start(0), End(100)}});
		NearAll(s.widths, {20, 20});
		// The two spaces (10) grow by 30: 10000 plus a ratio of 3 against natural.
		Near(s.cost.total, 10000 + 100 * std::pow(3.0, 3));
	});

	return Finish();
}

// End, PtsSolverTest.cpp.
