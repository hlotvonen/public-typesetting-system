//========================================================================================
//
//  Engine tests: lines, the C++ modifiers, the single-line composer's choice
//  of break, and modifier stacks. Run with indesign/tests/run.sh.
//
//========================================================================================

#include <array>
#include <map>

#include "PtsEngine.h"
#include "PtsFastCheck.h"
#include "PtsJson.h"
#include "PtsModifierUse.h"
#include "PtsTest.h"

using namespace PtsTest;

namespace
{
	// Items from a pattern: each letter is 10 wide, each space 5, and each
	// tab ('\t') 5 until its line sets it.
	std::vector<PtsSolverItem> Items(const std::string& pattern)
	{
		std::vector<PtsSolverItem> items;
		for (char c : pattern)
		{
			PtsSolverItem item;
			item.isSpace = c == ' ';
			item.isTab = c == '\t';
			item.isBox = item.isTab;
			item.character = static_cast<char32_t>(c);
			item.width = item.isSpace || item.isTab ? 5.0 : 10.0;
			if (c == '^')
			{
				item.character = kPtsIndentToHere; // takes no room
				item.width = 0.0;
			}
			items.push_back(item);
		}
		return items;
	}

	PtsSpan Span(double x0, double x1)
	{
		PtsSpan span;
		span.x0 = x0;
		span.x1 = x1;
		return span;
	}

	PtsLineContext Context(const PtsSpan& span, bool isLastLine = false)
	{
		PtsLineContext ctx;
		ctx.span = span;
		ctx.isLastLine = isLastLine;
		return ctx;
	}

	PtsModifierStack Stack(const std::vector<std::string>& ids)
	{
		PtsModifierStack stack;
		for (const std::string& id : ids)
		{
			stack.push_back(PtsFindModifier(id));
		}
		return stack;
	}

	PtsSolution Set(const std::string& pattern, const std::vector<std::string>& ids, bool isLastLine = false,
					double width = 100.0, PtsWordSpacing wordSpacing = PtsWordSpacing())
	{
		const PtsSpan span = Span(0, width);
		return PtsEvaluateLine(Stack(ids), PtsMakeLine(Items(pattern), span, wordSpacing), Context(span, isLastLine)).solution;
	}

	// A tentative line with only what PtsBestLine reads.
	PtsEvaluation Tentative(bool fits, double cost, bool allowed = true)
	{
		PtsEvaluation evaluation;
		evaluation.fits = fits;
		evaluation.solution.cost.total = cost;
		evaluation.allowed = allowed;
		evaluation.penalty = allowed ? 0 : kPtsForbidden;
		return evaluation;
	}

	/** Modifiers for the fast path's checks, each doing what one of the
		demo's does that the fast path must add up. */
	namespace Fast
	{
		/** A required pin on an anchor at the span's middle, as Center on a word space and
			Center on a letter do, and the edges, preferred. */
		class Axis : public PtsModifier
		{
		public:
			Axis(PtsPin::At at, char32_t letter, double near) : fAt(at), fLetter(letter), fNear(near) {}

			const char* GetID() const override { return "test-axis"; }

			void Pins(const PtsLightLine& line, const PtsLineContext& ctx, std::vector<PtsPinGroup>& groups) const override
			{
				PtsPin anchor;
				anchor.at = fAt;
				anchor.letter = fLetter;
				anchor.near = fNear;
				anchor.x = (line.span.x0 + line.span.x1) / 2.0;
				anchor.required = true;
				groups.push_back({anchor});
				PtsPin start;
				start.at = PtsPin::kStart;
				start.x = line.span.x0;
				PtsPin end;
				end.at = PtsPin::kEnd;
				end.x = line.span.x1;
				groups.push_back({start, end});
			}

		private:
			const PtsPin::At fAt;
			const char32_t fLetter;
			const double fNear;
		};

		/** A rag zone and target from the light line, the last line's too. */
		class RagZone : public PtsModifier
		{
		public:
			const char* GetID() const override { return "test-rag"; }

			bool Rag(const PtsLightLine& line, const PtsLineContext& ctx, PtsRag& rag) const override
			{
				rag.zone = 0.1 * (line.span.x1 - line.span.x0);
				rag.target = line.stretch == kPtsInfinity ? 2.0 : line.stretch > 3.0 ? 4.0 : std::numeric_limits<double>::quiet_NaN();
				rag.lastLine = 1;
				return true;
			}
		};

		/** A pin on an expansion by its index: only the solver holds it. */
		class IndexPin : public PtsModifier
		{
		public:
			const char* GetID() const override { return "test-index"; }

			void Pins(const PtsLightLine& line, const PtsLineContext& ctx, std::vector<PtsPinGroup>& groups) const override
			{
				PtsPin pin;
				pin.at = PtsPin::kExpansion;
				pin.index = 0;
				pin.x = line.span.x0 + 20.0;
				groups.push_back({pin});
			}
		};

		/** Kashidas that gather, as the Kashida modifier's Lengthen. */
		class Gather : public PtsModifier
		{
		public:
			const char* GetID() const override { return "test-gather"; }

			void Glue(PtsExpansion& space, const PtsLineContext& ctx) const override
			{
				PtsApplyLimits(space);
				space.gather = space.kind == PtsExpansion::kKashida;
				space.unligate = space.ligature;
			}
		};

		/** Word spaces that stretch without limit past their limits, by a
			later part, as Stretch sentence spaces' fallback. */
		class Infinite : public PtsModifier
		{
		public:
			const char* GetID() const override { return "test-infinite"; }

			void Glue(PtsExpansion& space, const PtsLineContext& ctx) const override
			{
				PtsApplyLimits(space);
				if (space.kind == PtsExpansion::kSpace && space.charIndex % 3 == 0)
				{
					PtsExpansionPart part;
					part.priority = 5;
					part.stretch = kPtsInfinity;
					space.more.push_back(part);
				}
			}
		};

		/** Each end held if it fits, alone, at no cost if dropped, as Soft
			justify does; centred otherwise. */
		class Soft : public PtsModifier
		{
		public:
			const char* GetID() const override { return "test-soft"; }

			void Glue(PtsExpansion& space, const PtsLineContext& ctx) const override { PtsApplyLimits(space); }

			bool Align(const PtsLightLine& line, const PtsLineContext& ctx, double* align) const override
			{
				*align = 0.5;
				return true;
			}

			void Pins(const PtsLightLine& line, const PtsLineContext& ctx, std::vector<PtsPinGroup>& groups) const override
			{
				PtsPin start;
				start.at = PtsPin::kStart;
				start.x = line.span.x0;
				start.dropCost = 0.0;
				PtsPin end;
				end.at = PtsPin::kEnd;
				end.x = line.span.x1;
				end.dropCost = 0.0;
				groups.push_back({start});
				groups.push_back({end});
			}
		};

		/** Forbids every seventh break, and costs the others a little. */
		/** Kashidas that may stretch past their limits, as word spaces do
			with Justify, and the edges pinned: what overstretches there has
			no natural width. */
		class SoftKashida : public PtsModifier
		{
		public:
			const char* GetID() const override { return "test-soft-kashida"; }

			void Glue(PtsExpansion& space, const PtsLineContext& ctx) const override
			{
				PtsApplyLimits(space);
				space.overstretch = space.kind == PtsExpansion::kKashida;
			}

			void Pins(const PtsLightLine& line, const PtsLineContext& ctx, std::vector<PtsPinGroup>& groups) const override
			{
				PtsFindModifier("justify")->Pins(line, ctx, groups);
			}
		};

		class Penalty : public PtsModifier
		{
		public:
			const char* GetID() const override { return "test-penalty"; }

			double BreakPenalty(const PtsBreakCandidate& candidate, const PtsLineContext& ctx) const override
			{
				return candidate.charIndex % 7 == 0 ? kPtsForbidden : 3.0;
			}
		};
	}

	// Odd lines flush left, even lines flush right, by their index, as the
	// demo's Alternate left-right rag does.
	class AlternateByIndex : public PtsModifier
	{
	public:
		const char* GetID() const override { return "alternate-by-index"; }

		bool Align(const PtsLightLine& line, const PtsLineContext& ctx, double* align) const override
		{
			*align = ctx.lineIndex % 2 == 0 ? 0 : 1;
			return true;
		}
	};

	// Counts the lines it has seen that start with "a" in its line state,
	// and sets the line after an odd count flush right.
	/** Line state that differs on every path to a break: the line ends so
		far, as a string. So the paragraph composer's nodes would multiply
		without a bound. */
	class PathState : public PtsModifier
	{
	public:
		const char* GetID() const override { return "path-state"; }

		bool HasLineEnd() const override { return true; }

		PtsState LineEnd(const PtsEvaluation& evaluation, const PtsLineContext& ctx) const override
		{
			std::string path;
			PtsJson state;
			std::string error;
			if (!ctx.lineState.empty() && PtsParseJson(ctx.lineState, state, error) && state.Find("path") != nullptr)
			{
				path = state.Find("path")->string;
			}
			const int count = static_cast<int>(evaluation.line.items.size());
			return "{\"path\":\"" + path + std::to_string(count) + ",\"}";
		}
	};

	/** Lets every expansion stretch to five times its natural width, as wide
		word spacing or kashida do: lines from a break of many lengths are
		within tolerance, so paths with different numbers of lines meet. */
	class Loose : public PtsModifier
	{
	public:
		const char* GetID() const override { return "loose"; }

		void Glue(PtsExpansion& space, const PtsLineContext& ctx) const override
		{
			space.stretch = 4 * space.natural;
		}
	};

	/** Pins one item's center to an x, preferred, as Center on a word space and Center on a letter pin inside a line. */
	class PinItem : public PtsModifier
	{
	public:
		PinItem(int item, double x) : fItem(item), fX(x) {}

		const char* GetID() const override { return "pin-item"; }

		void Pins(const PtsLightLine& line, const PtsLineContext& ctx, std::vector<PtsPinGroup>& groups) const override
		{
			PtsPin pin;
			pin.at = PtsPin::kItem;
			pin.index = fItem;
			pin.x = fX;
			groups.push_back(PtsPinGroup{pin});
		}

	private:
		const int fItem;
		const double fX;
	};

	class CountByState : public PtsModifier
	{
	public:
		const char* GetID() const override { return "count-by-state"; }

		bool Align(const PtsLightLine& line, const PtsLineContext& ctx, double* align) const override
		{
			*align = Count(ctx) % 2 == 0 ? 0 : 1;
			return true;
		}

		bool HasLineEnd() const override { return true; }

		PtsState LineEnd(const PtsEvaluation& evaluation, const PtsLineContext& ctx) const override
		{
			const int first = evaluation.line.items.empty() ? -1 : evaluation.line.items[0].charIndex;
			const bool a = first >= 0 && (*ctx.text)[first] == u'a';
			return "{\"count\":" + std::to_string(Count(ctx) + (a ? 1 : 0)) + "}";
		}

	private:
		static int Count(const PtsLineContext& ctx)
		{
			PtsJson state;
			std::string error;
			if (ctx.lineState.empty() || !PtsParseJson(ctx.lineState, state, error) || state.Find("count") == nullptr)
			{
				return 0;
			}
			return static_cast<int>(state.Find("count")->number);
		}
	};

	// Indents the paragraph's first line by 30, as the demo's Relative indent
	// narrows it; notes each line's index in its meta.
	class IndentFirst : public PtsModifier
	{
	public:
		const char* GetID() const override { return "indent-first"; }

		bool LineSpan(PtsSpan& span, const std::vector<PtsSolverItem>& remaining, const PtsLineContext& ctx) const override
		{
			if (ctx.lineIndex == 0)
			{
				span.x0 += 30;
			}
			return true;
		}

		bool HasPlaceLine() const override { return true; }

		void PlaceLine(PtsEvaluation& line, const PtsLineContext& ctx) const override
		{
			line.meta = "{\"placed\":" + std::to_string(ctx.lineIndex) + "}";
		}

		bool HasParagraphEnd() const override { return true; }

		PtsState ParagraphEnd(const std::vector<PtsEvaluation>& lines, const PtsLineContext& ctx) const override
		{
			return "{\"lastMeta\":" + lines.back().meta + "}";
		}
	};

	// Counts a story's lines in its paragraph state.
	class CountLines : public PtsModifier
	{
	public:
		const char* GetID() const override { return "count-lines"; }

		bool HasParagraphEnd() const override { return true; }

		PtsState ParagraphEnd(const std::vector<PtsEvaluation>& lines, const PtsLineContext& ctx) const override
		{
			PtsJson state;
			std::string error;
			int before = 0;
			if (!ctx.state.empty() && PtsParseJson(ctx.state, state, error) && state.Find("lines") != nullptr)
			{
				before = static_cast<int>(state.Find("lines")->number);
			}
			return "{\"lines\":" + std::to_string(before + static_cast<int>(lines.size())) +
				   ",\"last\":" + std::to_string(ctx.lineIndex) + "}";
		}
	};

	// Forbids a break after a word of one letter, as the demo's Bind short
	// words does; reads the text.
	class BindShortWords : public PtsModifier
	{
	public:
		const char* GetID() const override { return "bind-short-words"; }

		double BreakPenalty(const PtsBreakCandidate& candidate, const PtsLineContext& ctx) const override
		{
			const std::u16string& text = *ctx.text;
			int k = candidate.charIndex;
			while (k > 0 && text[k - 1] == u' ')
			{
				k--;
			}
			const bool one = candidate.kind == PtsBreakCandidate::kSpace && k >= 1 && text[k - 1] != u' ' &&
							 (k == 1 || text[k - 2] == u' ');
			return one ? kPtsForbidden : 0;
		}
	};

	// Forbids a line of more than a number of characters, trailing spaces
	// left out; reads where the line starts.
	class MaxChars : public PtsModifier
	{
	public:
		explicit MaxChars(int max) : fMax(max) {}

		const char* GetID() const override { return "max-chars"; }

		double BreakPenalty(const PtsBreakCandidate& candidate, const PtsLineContext& ctx) const override
		{
			int end = candidate.charIndex;
			while (end > ctx.startChar && (*ctx.text)[end - 1] == u' ')
			{
				end--;
			}
			return end - ctx.startChar > fMax ? kPtsForbidden : 0;
		}

	private:
		int fMax;
	};

	int Best(const std::vector<PtsEvaluation>& lines, const std::vector<double>& widths, double width)
	{
		return PtsBestLine(static_cast<int>(lines.size()),
						   [&widths](int n) { return widths[n]; }, width,
						   [&lines](int n) -> const PtsEvaluation& { return lines[n]; });
	}

	std::string ParseError(const std::string& text)
	{
		std::vector<PtsModifierUse> stack;
		std::string error;
		return PtsParseModifierStack(text, stack, error) ? std::string() : error;
	}

	// A paragraph from a pattern, its lines breaking after runs of spaces, in
	// slots of the same width, one after another. Slots may not be left empty;
	// a line that fits nowhere ends at its first possible end.
	PtsParagraph Paragraph(const std::string& pattern, const std::vector<std::string>& ids,
						   const std::function<double(int)>& width, const PtsModifierStack& more = {})
	{
		const std::vector<PtsSolverItem> items = Items(pattern);
		PtsModifierStack stack = Stack(ids);
		stack.insert(stack.end(), more.begin(), more.end());
		const std::shared_ptr<const std::u16string> text = std::make_shared<std::u16string>(pattern.begin(), pattern.end());
		const int count = static_cast<int>(items.size());
		PtsParagraph paragraph;
		paragraph.count = count;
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
			const std::vector<PtsSolverItem> line(items.begin() + from, items.begin() + end);
			return PtsMakeLine(line, Span(0, 0), PtsWordSpacing()).naturalWidth;
		};
		paragraph.span = [items, stack, width, text](int from, int slot, const PtsLineStart& at)
		{
			PtsLineContext ctx = Context(Span(0, width(slot)));
			ctx.text = text.get();
			ctx.lineIndex = at.lineIndex;
			ctx.startChar = from;
			ctx.lineState = at.lineState;
			const std::vector<PtsSolverItem> remaining(items.begin() + from, items.end());
			return PtsLineSpan(stack, ctx.span, remaining, ctx);
		};
		paragraph.evaluate = [items, stack, count, text](int from, int end, int slot, const PtsSpan& span, const PtsLineStart& at)
		{
			std::vector<PtsSolverItem> line(items.begin() + from, items.begin() + end);
			for (size_t k = 0; k < line.size(); k++)
			{
				line[k].charIndex = from + static_cast<int>(k);
			}
			PtsLineContext ctx = Context(span, end == count);
			ctx.text = text.get();
			ctx.lineIndex = at.lineIndex;
			ctx.startChar = from;
			ctx.lineState = at.lineState;
			PtsBreakCandidate candidate;
			candidate.kind = end == count ? PtsBreakCandidate::kEnd : PtsBreakCandidate::kSpace;
			candidate.end = end;
			candidate.charIndex = end;
			return PtsEvaluateLine(stack, PtsMakeLine(line, span, PtsWordSpacing()), ctx, &candidate);
		};
		paragraph.finish = [stack](const PtsEvaluation& evaluation) { return PtsFinishLine(stack, evaluation); };
		paragraph.next = [](int slot, int end) { return slot + 1; };
		paragraph.maySkip = [](int slot) { return false; };
		paragraph.overflow = [paragraph](int from, const PtsSpan& span) { return paragraph.ends(from)[0]; };
		return paragraph;
	}

	PtsParagraph Paragraph(const std::string& pattern, const std::vector<std::string>& ids, double width,
						   const PtsModifierStack& more = {})
	{
		return Paragraph(pattern, ids, [width](int slot) { return width; }, more);
	}

	// The paragraph's lines as the single-line composer sets them, one slot after another.
	std::vector<PtsBreak> SingleLines(const PtsParagraph& paragraph)
	{
		std::vector<PtsBreak> breaks;
		PtsLineStart at;
		for (int from = 0, slot = 0; from < paragraph.count; slot++)
		{
			const std::vector<int> ends = paragraph.ends(from);
			const PtsSpan span = paragraph.span(from, slot, at);
			std::vector<PtsEvaluation> lines;
			for (int end : ends)
			{
				lines.push_back(paragraph.evaluate(from, end, slot, span, at));
			}
			const int best = PtsBestLine(static_cast<int>(ends.size()),
										 [&](int n) { return paragraph.naturalWidth(from, ends[n]); },
										 span.x1 - span.x0, [&lines](int n) -> const PtsEvaluation& { return lines[n]; });
			const int end = best < 0 ? paragraph.overflow(from, span) : ends[best];
			const PtsEvaluation chosen = best < 0 ? paragraph.evaluate(from, end, slot, span, at) : lines[best];
			from = end;
			breaks.push_back(PtsBreak{slot, from, span});
			at.lineState = paragraph.finish(chosen);
			at.lineIndex++;
		}
		return breaks;
	}

	// The lines along the breaks, each set as the line it is, with the line
	// state the ones before it left.
	std::vector<PtsEvaluation> Replay(const PtsParagraph& paragraph, const std::vector<PtsBreak>& breaks)
	{
		std::vector<PtsEvaluation> lines;
		PtsLineStart at;
		int from = 0;
		for (const PtsBreak& line : breaks)
		{
			lines.push_back(paragraph.evaluate(from, line.end, line.slot, line.span, at));
			at.lineState = paragraph.finish(lines.back());
			at.lineIndex++;
			from = line.end;
		}
		return lines;
	}

	// TeX's demerits for a paragraph's lines, as the paragraph composer counts them.
	double Demerits(const PtsParagraph& paragraph, const std::vector<PtsBreak>& breaks)
	{
		double total = 0.0;
		int fitness = 1;
		for (const PtsEvaluation& evaluation : Replay(paragraph, breaks))
		{
			const PtsSolution& solution = evaluation.solution;
			total += (10 + solution.cost.total) * (10 + solution.cost.total) +
					 (evaluation.penalty < 0 ? -1 : 1) * evaluation.penalty * evaluation.penalty;
			if (std::abs(solution.fitness - fitness) > 1)
			{
				total += 10000;
			}
			fitness = solution.fitness;
		}
		return total;
	}

	// A small seeded random number generator, so the texts are the same each
	// run: the demo's, in tests/engine.test.mjs.
	std::function<double()> Random(uint64_t seed)
	{
		return [seed]() mutable
		{
			seed = (seed * 1664525 + 1013904223) % 4294967296;
			return seed / 4294967296.0;
		};
	}

	std::vector<int> Slots(const std::vector<PtsBreak>& breaks)
	{
		std::vector<int> slots;
		for (const PtsBreak& line : breaks)
		{
			slots.push_back(line.slot);
		}
		return slots;
	}
}

int main()
{
	Test("hyphenation zone: a ragged line short by less than the zone, never a justified one", []
	{
		// "ab cd" is 45 wide at natural spacing.
		const auto line = [](const std::vector<std::string>& ids, double width)
		{
			const PtsSpan span = Span(0, width);
			return PtsEvaluateLine(Stack(ids), PtsMakeLine(Items("ab cd"), span, PtsWordSpacing()), Context(span));
		};
		Ok(PtsInHyphenationZone(line({}, 60), 20), "ragged, 15 short, zone 20");
		Ok(!PtsInHyphenationZone(line({}, 60), 10), "ragged, 15 short, zone 10");
		Ok(!PtsInHyphenationZone(line({}, 60), 0), "no zone");
		Ok(!PtsInHyphenationZone(line({}, 40), 20), "doesn't fit: too long");
		Ok(line({"justify"}, 46).fits, "justified fits");
		Ok(!PtsInHyphenationZone(line({"justify"}, 46), 20), "justified: the spaces took the room");
	});

	Test("hyphenation zone: the paragraph composer weighs it, as InDesign's does", []
	{
		// As engine.test.mjs: "aaaa" leaves 60 of 100; "aaaa bbbbb-" fills it.
		// A hyphen the zone rules out counts its penalty twice: at 120,
		// "aaaa" costs more than one hyphen's penalty, less than two.
		const auto first = [](double zone, double penalty = 120)
		{
			PtsParagraph paragraph = Paragraph("aaaa bbbbbbbbbb", {}, 100);
			const std::function<std::vector<int>(int)> ends = paragraph.ends;
			paragraph.ends = [ends](int from)
			{
				std::vector<int> all = ends(from);
				if (from < 10)
				{
					all.insert(std::lower_bound(all.begin(), all.end(), 10), 10);
				}
				return all;
			};
			paragraph.isHyphen = [](int end) { return end == 10; };
			const auto evaluate = paragraph.evaluate;
			paragraph.evaluate = [evaluate, penalty](int from, int end, int slot, const PtsSpan& span, const PtsLineStart& at)
			{
				PtsEvaluation evaluation = evaluate(from, end, slot, span, at);
				evaluation.penalty = end == 10 ? penalty : evaluation.penalty;
				return evaluation;
			};
			paragraph.hyphenationZone = zone;
			const std::vector<PtsBreak> breaks = PtsBreakParagraph(paragraph);
			return breaks.empty() ? -1 : breaks[0].end;
		};
		Ok(first(70) == 5, "zone 70: aaaa / bbbbbbbbbb");
		Ok(first(0) == 10, "no zone: aaaa bbbbb- / bbbbb");
		Ok(first(50) == 10, "zone 50: aaaa bbbbb- / bbbbb");
		Ok(first(70, 50) == 10, "zone 70, penalty 50: aaaa bbbbb- / bbbbb");
	});

	Test("a line's word spaces have their word spacing's limits, unused", []
	{
		const PtsSolverLine line = PtsMakeLine(Items("ab  cd ef "), Span(0, 100), PtsWordSpacing());
		Ok(line.expansions.size() == 2, "one expansion per run of spaces, none trailing");
		Near(line.expansions[0].natural, 10);
		Near(line.expansions[0].limits.shrink, 10 * 0.2);
		Near(line.expansions[0].limits.stretch, 10 * 0.33);
		Near(line.expansions[0].shrink, 0);
		Near(line.expansions[0].stretch, 0);
		Near(line.naturalWidth, 75);
	});

	Test("desired word spacing sets the spaces' natural width", []
	{
		PtsWordSpacing wordSpacing;
		wordSpacing.desired = 1.2;
		const PtsSolverLine line = PtsMakeLine(Items("ab cd"), Span(0, 100), wordSpacing);
		Near(line.expansions[0].natural, 6);
		// Limits are fractions of the space itself, not of its desired width.
		Near(line.expansions[0].limits.shrink, 5 * 0.4);
		Near(line.naturalWidth, 46);
	});

	Test("letter spacing between letters and glyph scaling on each glyph, with their limits", []
	{
		std::vector<PtsSolverItem> items = Items("aa bb");
		for (PtsSolverItem& item : items)
		{
			item.unit = 5.0;
		}
		PtsJustification justification;
		justification.letterSpacing.min = -0.05;
		justification.letterSpacing.max = 0.1;
		justification.glyphScaling.min = 0.97;
		justification.glyphScaling.max = 1.03;
		const PtsSolverLine line = PtsMakeLine(items, Span(0, 100), justification);
		std::vector<int> letters;
		std::vector<int> glyphs;
		for (const PtsExpansion& e : line.expansions)
		{
			if (e.kind == PtsExpansion::kLetter)
			{
				letters.push_back(e.after);
				Near(e.natural, 0.0, "letter natural");
				Near(e.limits.shrink, 0.25, "letter shrink");
				Near(e.limits.stretch, 0.5, "letter stretch");
			}
			else if (e.kind == PtsExpansion::kGlyph)
			{
				glyphs.push_back(e.after + 1);
				Ok(e.count == 1 && e.more.size() == 1 && e.limits.more.size() == 1, "a glyph holds itself, with a scaling part");
				Near(e.limits.more[0].shrink, 0.3, "glyph shrink");
				Near(e.limits.more[0].stretch, 0.3, "glyph stretch");
			}
		}
		Ok(letters == std::vector<int>({0, 3}), "letters only between letters");
		Ok(glyphs == std::vector<int>({0, 1, 3, 4}), "every glyph, not the space");
		Near(line.naturalWidth, 45.0, "natural width");
		Ok(PtsMakeLine(items, Span(0, 100), PtsJustification()).expansions.size() == 1, "none unless they are used");
	});

	Test("justify: word spaces to their maximum, then letter spacing, then glyph scaling", []
	{
		std::vector<PtsSolverItem> items = Items("aa bb");
		for (PtsSolverItem& item : items)
		{
			item.unit = 5.0;
		}
		PtsJustification justification;
		justification.letterSpacing.max = 0.1;
		justification.glyphScaling.max = 1.05;
		const PtsSpan span = Span(0, 48);
		// Spaces stretch 1.65, the two letter gaps 0.5 each, the four glyphs the last 0.35.
		const PtsEvaluation evaluation = PtsEvaluateLine(Stack({"justify"}), PtsMakeLine(items, span, justification), Context(span));
		Ok(evaluation.fits, "fits");
		NearAll(evaluation.solution.xs, {0.0, 10.5875, 20.675, 27.325, 37.9125});
		for (size_t e = 0; e < evaluation.line.expansions.size(); e++)
		{
			if (evaluation.line.expansions[e].kind == PtsExpansion::kGlyph)
			{
				Near(PtsGlyphScale(evaluation.solution, e, 10.0, justification.glyphScaling), 1.00875, "glyph scale");
			}
		}
	});

	Test("an anchored object gets no letter spacing beside it and no glyph scaling", []
	{
		// "ab" then an object 30 wide, then "c": letter spacing only between a and b.
		std::vector<PtsSolverItem> items = Items("abXc");
		items[2].isBox = true;
		items[2].width = 30.0;
		PtsJustification justification;
		justification.letterSpacing.max = 0.1;
		justification.glyphScaling.max = 1.1;
		const PtsSolverLine line = PtsMakeLine(items, Span(0, 100), justification);
		int letters = 0;
		for (const PtsExpansion& e : line.expansions)
		{
			if (e.kind == PtsExpansion::kLetter)
			{
				letters++;
				Ok(e.after == 0, "letter spacing after a only");
			}
			Ok(e.kind != PtsExpansion::kGlyph || e.after + 1 != 2, "no glyph scaling for the object");
		}
		Ok(letters == 1, "one letter space: " + std::to_string(letters));
		Near(line.naturalWidth, 60, "a, b, the object and c");
	});

	Test("desired letter spacing and glyph scale apply to every line", []
	{
		std::vector<PtsSolverItem> items = Items("aa bb");
		for (PtsSolverItem& item : items)
		{
			item.unit = 5.0;
		}
		PtsJustification justification;
		justification.letterSpacing.desired = 0.2;
		justification.letterSpacing.max = 0.2;
		justification.letterSpacing.min = 0.2;
		justification.glyphScaling.desired = 0.9;
		justification.glyphScaling.min = 0.9;
		justification.glyphScaling.max = 0.9;
		const PtsSpan span = Span(0, 100);
		const PtsEvaluation evaluation = PtsEvaluateLine({}, PtsMakeLine(items, span, justification), Context(span));
		// Glyphs 9 wide, a letter gap of 1 after the first of each word.
		NearAll(evaluation.solution.xs, {0.0, 10.0, 19.0, 24.0, 34.0});
		Near(evaluation.line.naturalWidth, 43.0, "natural width");
	});

	Test("no modifiers: flush left at natural spacing", []
	{
		const PtsSolution s = Set("ab cd", {});
		NearAll(s.xs, {0, 10, 20, 25, 35});
	});

	Test("justify pins both ends, except on the last line", []
	{
		PtsWordSpacing loose;
		loose.max = 20;
		// Natural 45 in 100: the space grows from 5 to 60, within max.
		const PtsSolution s = Set("ab cd", {"justify"}, false, 100, loose);
		Ok(s.feasible, "feasible");
		Ok(s.kept.size() == 2, "kept");
		NearAll(s.xs, {0, 10, 20, 80, 90});
		const PtsSolution last = Set("ab cd", {"justify"}, true, 100, loose);
		Ok(last.kept.empty(), "last line kept");
		NearAll(last.xs, {0, 10, 20, 25, 35});
	});

	Test("a flush space takes all of a justified line's stretch, and justifies a last line", []
	{
		// "ab cd" then a flush space and "e": the last line, its end at the span's.
		const std::u16string text = u"ab cd\u2001e";
		std::vector<PtsSolverItem> items = Items("ab cd e");
		items[5].flush = true;
		PtsBreakCandidate candidate;
		candidate.kind = PtsBreakCandidate::kEnd;
		candidate.end = static_cast<int>(items.size());
		candidate.charIndex = static_cast<int>(text.size());
		const PtsSpan span = Span(0, 100);
		PtsLineContext ctx = Context(span, true);
		ctx.text = &text;
		for (const char* id : {"justify", "semi-justify"})
		{
			const PtsEvaluation evaluation = PtsEvaluateLine(Stack({id}), PtsMakeLine(items, span, PtsWordSpacing()), ctx, &candidate);
			NearAll(evaluation.solution.xs, {0, 10, 20, 25, 35, 45, 90});
			Near(evaluation.solution.cost.total, 0, "fill: its stretch costs nothing");
		}
		const std::u16string plain = u"ab cd e";
		ctx.text = &plain;
		items[5].flush = false;
		const PtsSolution ragged = PtsEvaluateLine(Stack({"justify"}), PtsMakeLine(items, span, PtsWordSpacing()), ctx, &candidate).solution;
		Near(ragged.xs[6], 50, "without it, the last line ragged");
		// Not last: the flush space takes the stretch, the word space stays.
		items[5].flush = true;
		ctx.text = &text;
		ctx.isLastLine = false;
		const PtsSolution flushed = PtsEvaluateLine(Stack({"justify"}), PtsMakeLine(items, span, PtsWordSpacing()), ctx, &candidate).solution;
		Near(flushed.xs[3], 25, "the word space as it was");
		Near(flushed.xs[6], 90, "the flush space wide");
	});

	Test("justify stretches word spaces past their maximum, until that's as bad as dropping its pins", []
	{
		// The space may stretch by 1.65; 30 more is about 18 times that.
		const PtsSolution s = Set("ab cd", {"justify"}, false, 75);
		Ok(s.kept.size() == 2, "kept");
		Ok(s.dropped.empty(), "dropped");
		NearAll(s.xs, {0, 10, 20, 55, 65});
		Ok(s.fitness == 3, "very loose");
		// 55 more is about 33 times: worse than dropping the pins, so ragged.
		const PtsSolution far = Set("ab cd", {"justify"});
		Ok(far.kept.empty() && far.dropped.size() == 2, "far dropped");
		NearAll(far.xs, {0, 10, 20, 25, 35});
	});

	Test("justify lets a line fit by shrinking its word spaces", []
	{
		// "abc de fgh" is 30 + 5 + 20 + 5 + 30 = 90 in 88; each space may shrink by 1.
		Ok(!Set("abc de fgh", {}, false, 88).feasible, "ragged doesn't fit");
		const PtsSolution s = Set("abc de fgh", {"justify"}, false, 88);
		Ok(s.feasible, "justified fits");
		Near(s.xs[9] + 10, 88);
	});

	Test("center centers lines no pin holds: justified text's last line", []
	{
		Near(Set("ab cd", {"align-center"}).xs[0], 27.5);
		PtsWordSpacing loose;
		loose.max = 20;
		Near(Set("ab cd", {"justify", "align-center"}, false, 100, loose).xs[0], 0);
		Near(Set("ab cd", {"justify", "align-center"}, true, 100, loose).xs[0], 27.5);
	});

	Test("semi justify justifies a line only within the word spacing", []
	{
		// "abc de fgh" is 90 wide with two spaces of 5, each stretching up to
		// 1.65 and shrinking by 1. In 92 it can be justified; in 100 it can't.
		const PtsSolution near = Set("abc de fgh", {"semi-justify"}, false, 92);
		Ok(near.kept.size() == 2, "near kept");
		Near(near.xs[9] + 10, 92);
		const PtsSolution far = Set("abc de fgh", {"semi-justify"}, false, 100);
		Ok(far.kept.empty() && far.dropped.size() == 2, "far dropped");
		NearAll(far.xs, {0, 10, 20, 30, 35, 45, 55, 60, 70, 80});
		// A line that fits by shrinking is shrunk.
		Near(Set("abc de fgh", {"semi-justify"}, false, 88).xs[9] + 10, 88);
	});

	Test("semi justify: the last line only shrinks", []
	{
		const PtsSolution last = Set("abc de fgh", {"semi-justify"}, true, 92);
		Ok(last.kept.empty(), "not pinned");
		Near(last.xs[9] + 10, 90);
		Near(Set("abc de fgh", {"semi-justify"}, true, 88).xs[9] + 10, 88);
	});

	Test("InDesign's alignments as modifiers, the fallback with none on", []
	{
		const auto stack = [](PtsAlignment alignment)
		{
			std::vector<std::string> ids;
			for (const std::shared_ptr<const PtsModifier>& modifier : PtsAlignmentStack(alignment))
			{
				ids.push_back(modifier->GetID());
			}
			return ids;
		};
		Ok(stack(kPtsAlignLeft).empty(), "left");
		Ok(stack(kPtsAlignJustifyCenter) == std::vector<std::string>({"justify", "align-center"}), "justify center");
		const auto xs = [](PtsAlignment alignment, bool isLastLine)
		{
			PtsWordSpacing loose;
			loose.max = 20;
			const PtsSpan span = Span(0, 100);
			return PtsEvaluateLine(PtsAlignmentStack(alignment), PtsMakeLine(Items("ab cd"), span, loose),
								   Context(span, isLastLine)).solution.xs;
		};
		Near(xs(kPtsAlignRight, false)[0], 55);
		Near(xs(kPtsAlignJustifyRight, false)[3], 80);
		Near(xs(kPtsAlignJustifyRight, true)[0], 55);
		NearAll(xs(kPtsAlignJustifyAll, true), {0, 10, 20, 80, 90});
		Near(xs(kPtsAlignJustifyLeft, true)[3], 25);
	});

	Test("modifiers are found by id", []
	{
		Ok(PtsFindModifier("justify") != nullptr, "justify");
		Ok(PtsFindModifier("align-center") != nullptr, "center");
		Ok(PtsFindModifier("mesostic") == nullptr, "not yet in C++");
		Ok(PtsFindModifier("flush-right") == nullptr && PtsFindModifier("justify-all") == nullptr,
		   "the alignment fallback's own aren't chosen by id");
	});

	Test("best line: the longest that fits", []
	{
		const std::vector<PtsEvaluation> lines = {
			Tentative(true, 50), Tentative(true, 20), Tentative(true, 5), Tentative(false, 0)};
		Ok(Best(lines, {20, 40, 60, 80}, 70) == 2, "longest");
		// A wrong guess still finds it.
		Ok(Best(lines, {20, 40, 60, 80}, 10) == 2, "guess too short");
		Ok(Best(lines, {20, 40, 60, 80}, 100) == 2, "guess too long");
	});

	Test("best line: the one before the longest, if it costs less", []
	{
		const std::vector<PtsEvaluation> lines = {Tentative(true, 50), Tentative(true, 5), Tentative(true, 30)};
		Ok(Best(lines, {20, 40, 60}, 70) == 1, "cheaper before");
	});

	Test("best line: a forbidden break only if no other fits", []
	{
		const std::vector<PtsEvaluation> lines = {Tentative(true, 50), Tentative(true, 40), Tentative(true, 5, false)};
		Ok(Best(lines, {20, 40, 60}, 70) == 1, "the allowed one before");
		const std::vector<PtsEvaluation> forbidden = {Tentative(true, 50, false), Tentative(true, 5, false)};
		Ok(Best(forbidden, {20, 40}, 70) == 1, "the longest, when all are forbidden");
	});

	Test("a break penalty of 10000 forbids the break unless nothing else fits", []
	{
		// As engine.test.mjs: "aa a bb cc" in 50, its first line "aa a" unless
		// a short word may not end a line. The paragraph composer too.
		const std::string text = "aa a bb cc";
		const PtsModifierStack bind = {std::make_shared<BindShortWords>()};
		Ok(SingleLines(Paragraph(text, {}, 50))[0].end == 5, "plain: aa a");
		Ok(SingleLines(Paragraph(text, {}, 50, bind))[0].end == 3, "bound: aa");
		const std::vector<PtsBreak> breaks = PtsBreakParagraph(Paragraph(text, {}, 50, bind));
		Ok(!breaks.empty() && breaks[0].end == 3 && breaks.size() > 1 && breaks[1].end == 8, "paragraph composer: aa / a bb");
		// "a bbbbbbbb": the only break that fits is forbidden, so it is taken.
		Ok(SingleLines(Paragraph("a bbbbbbbb", {}, 50, bind))[0].end == 2, "taken when nothing else fits");
		Ok(PtsBreakParagraph(Paragraph("a bbbbbbbb", {}, 50, bind))[0].end == 2, "paragraph composer too");
	});

	Test("a word breaks inside (between Hangul syllables) only if it doesn't fit or every line without stretches too far", []
	{
		// As hangul.test.mjs, with k for a Hangul syllable, 10 wide: "aa aa"
		// in 80, justified, would stretch its one space by 35; "aa aa kkk"
		// fills the line. A word of k breaks between any two of them.
		const auto hangul = [](const std::string& text, double width)
		{
			PtsParagraph paragraph = Paragraph(text, {"justify"}, width);
			const std::function<std::vector<int>(int)> words = paragraph.ends;
			paragraph.ends = [words, text](int from)
			{
				std::vector<int> ends = words(from);
				for (int k = from + 1; k < static_cast<int>(text.size()); k++)
				{
					if (text[k - 1] == 'k' && text[k] == 'k')
					{
						ends.push_back(k);
					}
				}
				std::sort(ends.begin(), ends.end());
				return ends;
			};
			paragraph.isInside = [text](int end) { return end > 0 && end < static_cast<int>(text.size()) && text[end - 1] == 'k' && text[end] == 'k'; };
			return paragraph;
		};
		for (const bool single : {true, false})
		{
			const char* composer = single ? "single-line: " : "paragraph: ";
			const auto lines = [single](const PtsParagraph& paragraph) { return single ? SingleLines(paragraph) : PtsBreakParagraph(paragraph); };
			const std::vector<PtsBreak> loose = lines(hangul("aa aa kkkkkk", 80));
			Ok(loose.size() == 2 && loose[0].end == 9, std::string(composer) + "aa aa kkk / kkk");
			// Spaces within the tolerance: no break inside.
			const std::vector<PtsBreak> words = lines(hangul("aa aa aa kkkkkk", 80));
			Ok(!words.empty() && words[0].end == 9, std::string(composer) + "aa aa aa / kkkkkk");
			// A word too long for the line breaks inside it, as far as fits.
			const std::vector<PtsBreak> lone = lines(hangul("kkkkkkkkkk", 75));
			Ok(!lone.empty() && lone[0].end == 7, std::string(composer) + "kkkkkkk / kkk");
		}
	});

	Test("forbidden breaks don't count toward the paragraph composer's shorter lines", []
	{
		// As engine.test.mjs: no line over 7 characters, in a frame 1000 wide:
		// every break near its width is forbidden, the ones before allowed.
		const PtsModifierStack max = {std::make_shared<MaxChars>(7)};
		const PtsParagraph paragraph = Paragraph("aaa bbb ccc ddd eee fff ggg hhh iii jjj kkk lll", {}, 1000, max);
		for (const std::vector<PtsBreak>& breaks : {SingleLines(paragraph), PtsBreakParagraph(paragraph)})
		{
			Ok(breaks.size() == 6, "six lines, of two words: " + std::to_string(breaks.size()));
			for (size_t n = 0; n < breaks.size(); n++)
			{
				Ok(breaks[n].end == static_cast<int>(8 * (n + 1)) || n == breaks.size() - 1, "line " + std::to_string(n));
			}
		}
	});

	Test("indent to here: the paragraph composer starts the lines after its line where it's set", []
	{
		// As engine.test.mjs: "1. " is 25 wide, so the lines after the first
		// start at 25, as the paragraph's span puts them (PtsLineBreaker's Indented).
		PtsParagraph paragraph = Paragraph("1. ^aaa bbb ccc ddd eee", {}, 100);
		const std::function<PtsSpan(int, int, const PtsLineStart&)> span = paragraph.span;
		paragraph.span = [span](int from, int slot, const PtsLineStart& at)
		{
			PtsSpan s = span(from, slot, at);
			if (at.indented)
			{
				s.x0 = std::min(std::max(s.x0, at.indent), s.x1);
			}
			return s;
		};
		const std::vector<PtsBreak> breaks = PtsBreakParagraph(paragraph);
		Ok(breaks.size() == 3, "three lines: " + std::to_string(breaks.size()));
		const std::vector<double> starts = {0, 25, 25};
		for (size_t n = 0; n < breaks.size() && n < starts.size(); n++)
		{
			Near(breaks[n].span.x0, starts[n], "line " + std::to_string(n) + " starts");
		}
		Ok(breaks.size() > 0 && breaks[0].end == 12, "1. aaa bbb / ccc ddd / eee");
		double x = 0.0;
		Ok(PtsIndentAfter(paragraph.evaluate(0, 12, 0, Span(0, 100), PtsLineStart()), x), "the first line has one");
		Near(x, 25, "at 25");
		Ok(!PtsIndentAfter(paragraph.evaluate(12, 20, 1, Span(25, 100), PtsLineStart()), x), "the second hasn't");
	});

	Test("each line is told its index, in both composers", []
	{
		const PtsModifierStack alternate = {std::make_shared<AlternateByIndex>()};
		const PtsParagraph paragraph = Paragraph("aaa bbb ccc ddd eee fff", {}, 75, alternate);
		for (const std::vector<PtsBreak>& breaks : {SingleLines(paragraph), PtsBreakParagraph(paragraph)})
		{
			const std::vector<PtsEvaluation> lines = Replay(paragraph, breaks);
			Ok(lines.size() == 3, "three lines");
			for (size_t n = 0; n < lines.size(); n++)
			{
				Ok(lines[n].ctx.lineIndex == static_cast<int>(n), "index");
				Near(lines[n].solution.xs[0], n % 2 == 0 ? 0 : 10, "line " + std::to_string(n));
			}
		}
	});

	Test("each line gets the line state the lines before it left, in both composers", []
	{
		const PtsModifierStack count = {std::make_shared<CountByState>()};
		// Lines start with a, b, a, a: counts before each line 0, 1, 1, 2.
		const PtsParagraph paragraph = Paragraph("aaa bbb bbb ccc aaa ddd aaa", {}, 75, count);
		Ok(PtsHasLineState(count) && !PtsHasLineState(Stack({"justify"})), "has line state");
		for (const std::vector<PtsBreak>& breaks : {SingleLines(paragraph), PtsBreakParagraph(paragraph)})
		{
			const std::vector<PtsEvaluation> lines = Replay(paragraph, breaks);
			Ok(lines.size() == 4, "four lines");
			const std::vector<std::string> states = {"", "{\"count\":1}", "{\"count\":1}", "{\"count\":2}"};
			for (size_t n = 0; n < lines.size() && n < states.size(); n++)
			{
				Ok(lines[n].ctx.lineState == states[n], "line " + std::to_string(n) + ": " + lines[n].ctx.lineState);
			}
			Near(lines[1].solution.xs[0], 10, "flush right after one");
			Near(lines[3].solution.xs[0], 0, "flush left after two");
		}
		Ok(PtsMergeObjects({"{\"a\":1,\"b\":2}", "", "{\"b\":3}", "[1]"}) == "{\"a\":1,\"b\":3}", "merged as Object.assign");
		Ok(PtsMergeObjects({"{}"}).empty(), "no members, no state");
	});

	Test("kashida: justified, word spaces keep their width and the kashidas fill the line, up to their max, then spaces", []
	{
		// "aaaK aaK aaaK": letters 10 wide at size 10, K a letter that may take kashida.
		const std::string pattern = "aaaK aaK aaaK";
		std::vector<PtsSolverItem> items = Items(pattern);
		for (size_t k = 0; k < items.size(); k++)
		{
			items[k].charIndex = static_cast<int>(k);
			items[k].size = 10.0;
			items[k].joining = !items[k].isSpace;
			items[k].kashida = pattern[k] == 'K';
		}
		PtsJustification justification;
		justification.kashida.enabled = true;
		justification.kashida.max = 1.0; // 10 each
		const PtsModifierStack stack = Stack({"justify"});
		// Natural 110 + 10 of spaces = 120; in 140, the three kashidas take 20.
		PtsEvaluation line = PtsEvaluateLine(stack, PtsMakeLine(items, Span(0, 140), justification), Context(Span(0, 140)));
		Ok(line.fits, "fits");
		double kashida = 0.0;
		int kashidas = 0;
		for (size_t e = 0; e < line.line.expansions.size(); e++)
		{
			const PtsExpansion& expansion = line.line.expansions[e];
			if (expansion.kind == PtsExpansion::kKashida)
			{
				kashida += line.solution.widths[e];
				kashidas++;
				Ok(expansion.priority < 0, "before word spaces");
			}
			if (expansion.kind == PtsExpansion::kSpace)
			{
				Near(line.solution.widths[e], 5, "word space");
			}
		}
		Ok(kashidas == 3, "one before each K: " + std::to_string(kashidas));
		Near(kashida, 20, "kashida");
		Near(line.solution.xs.back() + 10, 140, "fills the line");
		// In 160, kashida reaches its max of 30, and spaces take the rest.
		line = PtsEvaluateLine(stack, PtsMakeLine(items, Span(0, 160), justification), Context(Span(0, 160)));
		for (size_t e = 0; e < line.line.expansions.size(); e++)
		{
			if (line.line.expansions[e].kind == PtsExpansion::kSpace)
			{
				Near(line.solution.widths[e], 10, "word space past kashida's max");
			}
		}
		// Off: kashidas that can't stretch, unless a modifier says so (their
		// letter's size, em, for it), and no letter spacing between joining letters.
		justification.kashida.enabled = false;
		justification.letterSpacing.max = 0.5;
		const PtsSolverLine off = PtsMakeLine(items, Span(0, 140), justification);
		for (const PtsExpansion& expansion : off.expansions)
		{
			Ok(expansion.kind == PtsExpansion::kSpace ||
			   (expansion.kind == PtsExpansion::kKashida && expansion.limits.stretch == 0.0 && expansion.em == 10.0),
			   "only word spaces, and kashidas that can't stretch");
		}
	});

	Test("no letter spacing between two letters under a headline (Devanagari), only beside others", []
	{
		// "HHa HH": H a Devanagari letter; letter spacing only between H and a.
		const std::string pattern = "HHa HH";
		std::vector<PtsSolverItem> items = Items(pattern);
		for (size_t k = 0; k < items.size(); k++)
		{
			items[k].headline = pattern[k] == 'H';
		}
		PtsJustification justification;
		justification.letterSpacing.max = 0.5;
		const PtsSolverLine line = PtsMakeLine(items, Span(0, 200), justification);
		std::vector<int> letters;
		for (const PtsExpansion& expansion : line.expansions)
		{
			if (expansion.kind == PtsExpansion::kLetter)
			{
				letters.push_back(expansion.after);
			}
		}
		Ok(letters == std::vector<int>({1}), "only after the second H, before a");
	});

	Test("bidi: line levels with L1 at the end, and the order items read on the page", []
	{
		// "ab CDE fg  ": CDE right to left in a left-to-right paragraph; two trailing spaces.
		PtsParagraphLevels levels;
		levels.levels = {0, 0, 1, 1, 1, 1, 1, 0, 0, 1, 1};
		levels.trailing = std::vector<bool>(11, false);
		levels.trailing[2] = levels.trailing[6] = levels.trailing[9] = levels.trailing[10] = true;
		std::vector<PtsSolverItem> items = Items("ab CDE fg  ");
		for (size_t k = 0; k < items.size(); k++)
		{
			items[k].charIndex = static_cast<int>(k);
		}
		const PtsSolverLine line = PtsMakeLine(items, Span(0, 200), PtsWordSpacing());
		const std::vector<int> level = PtsLineLevels(line, levels);
		Ok(level == std::vector<int>({0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0}), "trailing spaces at the paragraph's level");
		const std::vector<int> order = PtsVisualOrder(level, 0);
		Ok(order == std::vector<int>({0, 1, 6, 5, 4, 3, 2, 7, 8, 9, 10}), "CDE and the spaces in it reversed");
		Ok(PtsVisualOrder({0, 0, 0}, 0).empty(), "nothing to reverse");
		Ok(PtsVisualOrder({1, 2, 2, 1}, 1) == std::vector<int>({0, 2, 1, 3}), "a left-to-right run in a right-to-left paragraph");
		// A hyphen (no character) takes the level of the item before it.
		std::vector<PtsSolverItem> hyphenated = Items("ab CD");
		for (size_t k = 0; k < hyphenated.size(); k++)
		{
			hyphenated[k].charIndex = static_cast<int>(k);
		}
		hyphenated.push_back(PtsSolverItem());
		const std::vector<int> withHyphen = PtsLineLevels(PtsMakeLine(hyphenated, Span(0, 200), PtsWordSpacing()), levels);
		Ok(withHyphen.back() == 1, "hyphen");
	});

	Test("bidi: a line solved in visual order keeps its pins where its items land on the page", []
	{
		// "ab CDE fg": pin E, logical item 5, to x 40 on the page.
		PtsParagraphLevels levels;
		levels.levels = {0, 0, 1, 1, 1, 1, 1, 0, 0};
		levels.trailing = std::vector<bool>(9, false);
		levels.trailing[2] = levels.trailing[6] = true;
		std::vector<PtsSolverItem> items = Items("ab CDE fg");
		for (size_t k = 0; k < items.size(); k++)
		{
			items[k].charIndex = static_cast<int>(k);
		}
		PtsLineContext ctx = Context(Span(0, 200));
		ctx.levels = &levels;
		const PtsModifierStack stack = {std::make_shared<PinItem>(5, 40)};
		const PtsEvaluation line = PtsEvaluateLine(stack, PtsMakeLine(items, Span(0, 200), PtsWordSpacing()), ctx);
		Ok(line.solution.visual, "solved visually");
		Ok(line.solution.kept.size() == 1 && line.solution.kept[0].index == 5, "the pin is kept, on its logical item");
		Near(line.solution.xs[5] + 5, 40, "E's center on the page");
		// On the page: a b, space, E D C, space, f g, each where the one before ends.
		const std::vector<int> page = {0, 1, 6, 5, 4, 3, 2, 7, 8};
		for (size_t v = 0; v + 1 < page.size(); v++)
		{
			const double end = line.solution.xs[page[v]] + items[page[v]].width;
			Ok(end <= line.solution.xs[page[v + 1]] + 1e-6, "in order on the page at " + std::to_string(v));
		}
		// Without levels, the pin holds on logical item 5's place in logical order.
		ctx.levels = nullptr;
		const PtsEvaluation logical = PtsEvaluateLine(stack, PtsMakeLine(items, Span(0, 200), PtsWordSpacing()), ctx);
		Ok(!logical.solution.visual, "logical");
	});

	Test("the paragraph composer keeps at most 8 nodes at a break, when line state multiplies them", []
	{
		std::string text;
		for (int n = 0; n < 80; n++)
		{
			text += n % 2 == 0 ? "a " : "bb ";
		}
		text.pop_back();
		const PtsModifierStack path = {std::make_shared<PathState>()};
		PtsParagraph paragraph = Paragraph(text, {}, 300, path);
		// Each node kept asks for its line's span once (PtsLineSpan).
		std::map<int, int> spans;
		const std::function<PtsSpan(int, int, const PtsLineStart&)> span = paragraph.span;
		paragraph.span = [&spans, span](int from, int slot, const PtsLineStart& at)
		{
			spans[from]++;
			return span(from, slot, at);
		};
		const std::vector<PtsBreak> breaks = PtsBreakParagraph(paragraph);
		Ok(!breaks.empty() && breaks.back().end == paragraph.count, "sets the paragraph");
		int most = 0;
		for (const std::pair<const int, int>& at : spans)
		{
			most = std::max(most, at.second);
		}
		Ok(most <= 8, std::to_string(most) + " nodes at one break");
		// The same breaks as without the state.
		const std::vector<PtsBreak> plain = PtsBreakParagraph(Paragraph(text, {}, 300));
		Ok(breaks.size() == plain.size(), "as many lines");
		for (size_t n = 0; n < breaks.size() && n < plain.size(); n++)
		{
			Ok(breaks[n].end == plain[n].end, "line " + std::to_string(n));
		}
	});

	Test("the paragraph composer shares lines across slots and line numbers, if no hook reads them", []
	{
		Ok(PtsSharesAcrossLines(Stack({"justify", "align-center"})), "justify and center don't read them");
		Ok(!PtsSharesAcrossLines({std::make_shared<PathState>()}), "a modifier not on the list may");
		// Short words, set loose, in slots of two widths: paths with different
		// numbers of lines meet at a break, in slots of the same width and of
		// others. A line evaluated in another slot's span would cost what it
		// does there, and change which lines are chosen.
		std::string text;
		for (int n = 0; n < 120; n++)
		{
			text += n % 3 == 0 ? "aaa " : n % 3 == 1 ? "b " : "cc ";
		}
		text.pop_back();
		for (const std::vector<std::string>& ids : std::vector<std::vector<std::string>>{{"justify"}, {"semi-justify"}})
		{
			const auto set = [&](bool sharing, int& evaluations)
			{
				PtsParagraph paragraph = Paragraph(text, ids, [](int slot) { return slot % 3 == 1 ? 200.0 : 120.0; },
												   {std::make_shared<Loose>()});
				paragraph.sharesAcrossLines = sharing;
				const std::function<PtsEvaluation(int, int, int, const PtsSpan&, const PtsLineStart&)> evaluate = paragraph.evaluate;
				paragraph.evaluate = [&evaluations, evaluate](int from, int end, int slot, const PtsSpan& span, const PtsLineStart& at)
				{
					evaluations++;
					return evaluate(from, end, slot, span, at);
				};
				return PtsBreakParagraph(paragraph);
			};
			int alone = 0;
			int shared = 0;
			const std::vector<PtsBreak> plain = set(false, alone);
			const std::vector<PtsBreak> breaks = set(true, shared);
			const std::string name = ids[0];
			Ok(!plain.empty() && breaks.size() == plain.size(), name + ": as many lines");
			for (size_t n = 0; n < breaks.size() && n < plain.size(); n++)
			{
				Ok(breaks[n].end == plain[n].end && breaks[n].slot == plain[n].slot && breaks[n].span.x1 == plain[n].span.x1,
				   name + ": line " + std::to_string(n));
			}
			Ok(shared < alone, name + ": " + std::to_string(shared) + " evaluations, " + std::to_string(alone) + " without sharing");
		}
	});

	Test("paragraph state: each paragraph's results merged over the state before it", []
	{
		const PtsModifierStack count = {std::make_shared<CountLines>()};
		const PtsParagraph paragraph = Paragraph("aaa bbb ccc ddd eee fff", {}, 75, count);
		std::vector<PtsEvaluation> lines = Replay(paragraph, PtsBreakParagraph(paragraph));
		for (PtsEvaluation& line : lines)
		{
			line.ctx.state = "{\"lines\":2,\"other\":true}";
		}
		Ok(PtsHasParagraphState(count) && !PtsHasParagraphState(Stack({"justify"})), "has paragraph state");
		const PtsState after = PtsFinishParagraph(count, lines, lines[0].ctx.state);
		Ok(after == "{\"lines\":5,\"other\":true,\"last\":2}", "counted on: " + after);
		Ok(PtsFinishParagraph(Stack({"justify"}), lines, "{\"lines\":2}") == "{\"lines\":2}", "passed on");
		Ok(PtsFinishParagraph(count, {}, "{\"lines\":2}") == "{\"lines\":2}", "no lines");
	});

	Test("line span: a modifier narrows a line's span before it is fitted, in both composers", []
	{
		const PtsModifierStack indent = {std::make_shared<IndentFirst>()};
		const PtsParagraph paragraph = Paragraph("aaa bbb ccc ddd eee", {"justify"}, 105, indent);
		for (const std::vector<PtsBreak>& breaks : {SingleLines(paragraph), PtsBreakParagraph(paragraph)})
		{
			Ok(breaks.size() == 2 && breaks[0].end == 8 && breaks[1].end == 19, "two words on the first line, three on the second");
			const std::vector<PtsEvaluation> lines = Replay(paragraph, breaks);
			Near(breaks[0].span.x0, 30, "narrowed");
			Near(breaks[1].span.x0, 0, "the second line's isn't");
			Near(lines[0].solution.xs[0], 30, "set in it");
			Near(lines[0].solution.xs[6] + 10, 105, "justified to its end");
		}
	});

	Test("place line: notes in a line's meta reach paragraph end", []
	{
		const PtsModifierStack indent = {std::make_shared<IndentFirst>()};
		const PtsParagraph paragraph = Paragraph("aaa bbb ccc ddd eee", {}, 105, indent);
		const std::vector<PtsEvaluation> lines = Replay(paragraph, PtsBreakParagraph(paragraph));
		Ok(PtsFinishParagraph(indent, lines, "") == "{\"lastMeta\":{\"placed\":1}}", PtsFinishParagraph(indent, lines, ""));
		Ok(lines[0].meta.empty(), "the lines passed in are left as they were");
	});

	Test("a lead: a modifier's text at the line's start, then its space", []
	{
		// As engine.js's makeLine: the lead's items first, then an indent.
		PtsSolverItem mark;
		mark.width = 10;
		const PtsSolverLine line = PtsMakeLine(Items("ab cd"), Span(0, 100), PtsWordSpacing(), {mark}, 5);
		Ok(line.lead == 1 && line.items.size() == 6 && line.items[0].charIndex == -1, "lead items");
		Ok(line.expansions.size() == 2 && line.expansions[0].kind == PtsExpansion::kIndent && line.expansions[0].after == 0, "indent");
		Near(line.naturalWidth, 60);
		const PtsSolution s = PtsEvaluateLine({}, line, Context(Span(0, 100))).solution;
		NearAll(s.xs, {0, 15, 25, 35, 40, 50});
		// A space alone: the indent follows no item.
		Ok(PtsMakeLine(Items("ab"), Span(0, 100), PtsWordSpacing(), {}, 5).expansions[0].after == -1, "space alone");
	});

	Test("first baseline and line start: each moves the baseline in turn; the earliest lead wins", []
	{
		class Mover : public PtsModifier
		{
		public:
			Mover(double by, const char16_t* text) : fBy(by), fText(text) {}
			const char* GetID() const override { return "mover"; }
			bool FirstBaseline(double& baseline, const PtsLineContext& ctx) const override
			{
				baseline += fBy;
				return true;
			}
			bool LineStart(PtsLead& lead, const PtsLineContext& ctx) const override
			{
				lead.text = fText;
				lead.space = 3;
				return true;
			}

		private:
			const double fBy;
			const char16_t* fText;
		};
		const PtsModifierStack stack = {std::make_shared<Mover>(-10, u"\u00b6"), std::make_shared<Mover>(-2, u"x")};
		Near(PtsFirstBaseline(stack, 100, PtsLineContext()), 88);
		PtsLead lead;
		Ok(PtsLeadOf(stack, PtsLineContext(), lead) && lead.text == u"\u00b6" && lead.space == 3, "the earliest");
		Ok(!PtsLeadOf(Stack({"justify"}), PtsLineContext(), lead), "none");
	});

	Test("best line: none fits", []
	{
		const std::vector<PtsEvaluation> lines = {Tentative(false, 0), Tentative(false, 0)};
		Ok(Best(lines, {20, 40}, 10) == -1, "none");
		Ok(Best({}, {}, 10) == -1, "no ends");
	});

	Test("the paragraph composer never does worse than the single-line composer", []
	{
		const std::function<double()> next = Random(7);
		int better = 0;
		for (int round = 0; round < 40; round++)
		{
			std::string text;
			for (int word = 0; word < 30; word++)
			{
				text += (word > 0 ? " " : "") + std::string(1 + static_cast<int>(next() * 9), 'x');
			}
			const double width = 80 + static_cast<int>(next() * 120);
			for (const std::vector<std::string>& ids : {std::vector<std::string>{"justify"},
														 std::vector<std::string>{"semi-justify"},
														 std::vector<std::string>{}})
			{
				const PtsParagraph paragraph = Paragraph(text, ids, width);
				const std::vector<PtsBreak> breaks = PtsBreakParagraph(paragraph);
				Ok(!breaks.empty() && breaks.back().end == paragraph.count, "reaches the end");
				const double single = Demerits(paragraph, SingleLines(paragraph));
				const double total = Demerits(paragraph, breaks);
				Ok(total <= single + 1e-6, "worse at width " + std::to_string(width));
				better += total < single - 1e-6 ? 1 : 0;
			}
		}
		Ok(better > 0, "never better: not looking past the longest line");
	});

	Test("semi-justify: no ragged line with room for the next word, on either composer", []
	{
		// The paragraph composer once cut lines short, leaving them ragged, so
		// that fewer lines were ragged: one ragged line costs as much as any other.
		const std::function<double()> next = Random(11);
		for (int round = 0; round < 40; round++)
		{
			std::string text;
			for (int word = 0; word < 40; word++)
			{
				text += (word > 0 ? " " : "") + std::string(1 + static_cast<int>(next() * 9), 'x');
			}
			const double width = 80 + static_cast<int>(next() * 120);
			const PtsParagraph paragraph = Paragraph(text, {"semi-justify"}, width);
			for (const std::vector<PtsBreak>& breaks : {SingleLines(paragraph), PtsBreakParagraph(paragraph)})
			{
				const std::vector<PtsEvaluation> lines = Replay(paragraph, breaks);
				for (size_t n = 0; n + 1 < lines.size(); n++)
				{
					if (lines[n].solution.dropped.empty())
					{
						continue;
					}
					const double gap = breaks[n].span.x1 - breaks[n].span.x0 - lines[n].line.naturalWidth;
					size_t end = text.find(' ', breaks[n].end);
					const double word = 10.0 * ((end == std::string::npos ? text.size() : end) - breaks[n].end);
					Ok(word + 5 * 0.8 > gap, "line " + std::to_string(n) + " at width " + std::to_string(width) + " has " +
											 std::to_string(gap) + " left, the next word " + std::to_string(word));
				}
			}
		}
	});

	Test("the paragraph composer: hyphen breaks, and the limit on hyphenated lines in a row", []
	{
		// As engine.test.mjs's "the hyphen limit stops a run of hyphenated lines".
		const std::string text(40, 'c');
		const std::vector<int> points = {8, 16, 24, 32};
		const int count = static_cast<int>(text.size());
		const auto breaks = [&](int limit)
		{
			PtsParagraph paragraph = Paragraph(text, {"justify"}, 90);
			paragraph.ends = [&points, count](int from)
			{
				std::vector<int> ends;
				for (int k : points)
				{
					if (k > from)
					{
						ends.push_back(k);
					}
				}
				ends.push_back(count);
				return ends;
			};
			paragraph.isHyphen = [&points](int end) { return std::find(points.begin(), points.end(), end) != points.end(); };
			paragraph.hyphenLimit = limit;
			const PtsParagraph plain = paragraph;
			paragraph.evaluate = [plain, &points](int from, int end, int slot, const PtsSpan& span, const PtsLineStart& at)
			{
				PtsEvaluation evaluation = plain.evaluate(from, end, slot, span, at);
				if (std::find(points.begin(), points.end(), end) != points.end())
				{
					// The hyphen, 5 wide, and the break's penalty.
					std::vector<PtsSolverItem> items(end - from, Items("c")[0]);
					PtsSolverItem hyphen;
					hyphen.width = 5.0;
					items.push_back(hyphen);
					PtsLineContext ctx = Context(span);
					PtsBreakCandidate candidate;
					candidate.kind = PtsBreakCandidate::kHyphen;
					candidate.end = end;
					candidate.penalty = 50;
					evaluation = PtsEvaluateLine(Stack({"justify"}), PtsMakeLine(items, span, PtsWordSpacing()), ctx, &candidate);
				}
				return evaluation;
			};
			std::vector<int> ends;
			for (const PtsBreak& line : PtsBreakParagraph(paragraph))
			{
				ends.push_back(line.end);
			}
			return ends;
		};
		Ok(breaks(0) == std::vector<int>({8, 16, 24, 32, 40}), "a hyphen at every point");
		Ok(breaks(2) == std::vector<int>({8, 16, 40}), "two hyphens in a row, then none");
	});

	Test("the paragraph composer: a parcel's last line never ends at a hyphen, in that slot only", []
	{
		// Twelve units, lines of one to three, costing 100, 30 and 0; ends at
		// multiples of three are hyphens, with a penalty of 10, so the best
		// lines with no parcel's end end at a hyphen in slots 0 to 2. A parcel
		// ends after the line in slot `last`. Lines are shared across slots, so
		// the same line is evaluated once for nodes in a parcel's last slot
		// and in others.
		const int count = 12;
		const double kCost[] = {0.0, 100.0, 30.0, 0.0};
		const auto isHyphen = [](int end) { return end < count && end % 3 == 0; };
		const auto paragraphFor = [&](int last)
		{
			PtsParagraph paragraph;
			paragraph.count = count;
			paragraph.ends = [](int from)
			{
				std::vector<int> ends;
				for (int k = from + 1; k <= count; k++)
				{
					ends.push_back(k);
				}
				return ends;
			};
			paragraph.naturalWidth = [](int from, int end) { return 10.0 * (end - from); };
			paragraph.span = [](int from, int slot, const PtsLineStart& at) { return Span(0, 30); };
			paragraph.evaluate = [&kCost, isHyphen](int from, int end, int slot, const PtsSpan& span, const PtsLineStart& at)
			{
				PtsEvaluation evaluation;
				evaluation.fits = end - from <= 3;
				evaluation.solution.feasible = evaluation.fits;
				evaluation.solution.cost.total = evaluation.fits ? kCost[end - from] : 1e9;
				evaluation.penalty = isHyphen(end) ? 10.0 : 0.0;
				return evaluation;
			};
			paragraph.next = [](int slot, int end) { return slot + 1; };
			paragraph.maySkip = [](int slot) { return false; };
			paragraph.overflow = [](int from, const PtsSpan& span) { return from + 1; };
			paragraph.isHyphen = isHyphen;
			paragraph.sharesAcrossLines = true;
			if (last >= 0)
			{
				paragraph.endsParcel = [last](int slot, int end) { return slot == last; };
			}
			return paragraph;
		};
		// Demerits as the composer counts them.
		const auto demerits = [&](const std::vector<int>& ends)
		{
			double total = 0.0;
			bool hyphenBefore = false;
			int from = 0;
			for (int end : ends)
			{
				const bool hyphen = isHyphen(end);
				const double p = hyphen ? 10.0 : 0.0;
				total += (10 + kCost[end - from]) * (10 + kCost[end - from]) + p * p + (hyphen && hyphenBefore ? 1250 : 0);
				hyphenBefore = hyphen;
				from = end;
			}
			return total;
		};
		// The least, over every way to break the paragraph with no hyphen in slot last.
		const auto best = [&](int last)
		{
			double least = kPtsInfinity;
			std::function<void(int, std::vector<int>&)> search = [&](int from, std::vector<int>& ends)
			{
				if (from == count)
				{
					least = std::min(least, demerits(ends));
					return;
				}
				for (int end = from + 1; end <= std::min(from + 3, count); end++)
				{
					if (static_cast<int>(ends.size()) == last && isHyphen(end))
					{
						continue;
					}
					ends.push_back(end);
					search(end, ends);
					ends.pop_back();
				}
			};
			std::vector<int> ends;
			search(0, ends);
			return least;
		};
		const auto endsOf = [](const std::vector<PtsBreak>& breaks)
		{
			std::vector<int> ends;
			for (const PtsBreak& line : breaks)
			{
				ends.push_back(line.end);
			}
			return ends;
		};
		Ok(endsOf(PtsBreakParagraph(paragraphFor(-1))) == std::vector<int>({3, 6, 9, 12}), "no parcel's end: a hyphen in each of slots 0 to 2");
		for (int last = 0; last < 4; last++)
		{
			const std::vector<int> ends = endsOf(PtsBreakParagraph(paragraphFor(last)));
			const std::string what = "a parcel ending after slot " + std::to_string(last);
			Ok(last >= static_cast<int>(ends.size()) || !isHyphen(ends[last]), what + ": no hyphen ends it");
			Near(demerits(ends), best(last), what + ": the least demerits without one");
		}
	});

	Test("the paragraph composer: with a parcel's end, lines past the tolerance where that spares the paragraph", []
	{
		// Units 1 wide in a span of 10; a line short by s costs 100(s/2)³, so
		// past the tolerance (200) when short by 3 or more, and the last line
		// nothing. Words are 7 units, so every end that isn't a multiple of 7
		// is a hyphen, with a penalty of 50. A parcel ends after the line in
		// slot `last`, which then can't end inside a word: its line, or those
		// before it, are short. The tolerance first keeps the lines before it
		// within it; once the paragraph has a loose line, any line may be as
		// loose, for the least demerits over every way to break it.
		const int count = 37;
		const auto isHyphen = [](int end) { return end < count && end % 7 != 0; };
		const auto costOf = [](int from, int end)
		{
			const double s = 10.0 - (end - from);
			return end == count ? 0.0 : 100.0 * (s / 2) * (s / 2) * (s / 2);
		};
		const auto paragraphFor = [&](int last)
		{
			PtsParagraph paragraph;
			paragraph.count = count;
			paragraph.ends = [](int from)
			{
				std::vector<int> ends;
				for (int k = from + 1; k <= count; k++)
				{
					ends.push_back(k);
				}
				return ends;
			};
			paragraph.naturalWidth = [](int from, int end) { return static_cast<double>(end - from); };
			paragraph.span = [](int from, int slot, const PtsLineStart& at) { return Span(0, 10); };
			paragraph.evaluate = [isHyphen, costOf](int from, int end, int slot, const PtsSpan& span, const PtsLineStart& at)
			{
				PtsEvaluation evaluation;
				evaluation.fits = end - from <= 10;
				evaluation.solution.feasible = evaluation.fits;
				evaluation.solution.cost.total = evaluation.fits ? costOf(from, end) : 1e9;
				evaluation.solution.cost.glue = evaluation.solution.cost.total;
				evaluation.penalty = isHyphen(end) ? 50.0 : 0.0;
				return evaluation;
			};
			paragraph.next = [](int slot, int end) { return slot + 1; };
			paragraph.maySkip = [](int slot) { return false; };
			paragraph.overflow = [](int from, const PtsSpan& span) { return from + 1; };
			paragraph.isHyphen = isHyphen;
			paragraph.sharesAcrossLines = true;
			if (last >= 0)
			{
				paragraph.endsParcel = [last](int slot, int end) { return slot == last && end < count; };
			}
			return paragraph;
		};
		const auto demerits = [&](const std::vector<int>& ends)
		{
			double total = 0.0;
			bool hyphenBefore = false;
			int from = 0;
			for (int end : ends)
			{
				const bool hyphen = isHyphen(end);
				const double p = hyphen ? 50.0 : 0.0;
				total += (10 + costOf(from, end)) * (10 + costOf(from, end)) + p * p + (hyphen && hyphenBefore ? 1250 : 0);
				hyphenBefore = hyphen;
				from = end;
			}
			return total;
		};
		// The least, over every way to break the paragraph with no hyphen in
		// slot last: by position, lines before it, and whether the last of
		// them ended at a hyphen.
		const auto best = [&](int last)
		{
			std::vector<std::vector<std::array<double, 2>>> least(
				count + 1, std::vector<std::array<double, 2>>(count + 1, {kPtsInfinity, kPtsInfinity}));
			least[0][0][0] = 0.0;
			for (int from = 0; from < count; from++)
			{
				for (int lines = 0; lines < count; lines++)
				{
					for (int before = 0; before < 2; before++)
					{
						if (least[from][lines][before] >= kPtsInfinity)
						{
							continue;
						}
						for (int end = from + 1; end <= std::min(from + 10, count); end++)
						{
							const bool hyphen = isHyphen(end);
							if (lines == last && hyphen)
							{
								continue;
							}
							const double c = costOf(from, end);
							const double d = (10 + c) * (10 + c) + (hyphen ? 2500.0 : 0.0) + (hyphen && before ? 1250.0 : 0.0);
							double& there = least[end][lines + 1][hyphen ? 1 : 0];
							there = std::min(there, least[from][lines][before] + d);
						}
					}
				}
			}
			double total = kPtsInfinity;
			for (int lines = 0; lines <= count; lines++)
			{
				total = std::min({total, least[count][lines][0], least[count][lines][1]});
			}
			return total;
		};
		const auto endsOf = [](const std::vector<PtsBreak>& breaks)
		{
			std::vector<int> ends;
			for (const PtsBreak& line : breaks)
			{
				ends.push_back(line.end);
			}
			return ends;
		};
		Ok(endsOf(PtsBreakParagraph(paragraphFor(-1))) == std::vector<int>({9, 18, 28, 37}), "no parcel's end: lines within the tolerance");
		for (int last = 0; last < 3; last++)
		{
			const std::vector<int> ends = endsOf(PtsBreakParagraph(paragraphFor(last)));
			const std::string what = "a parcel ending after slot " + std::to_string(last);
			Ok(last >= static_cast<int>(ends.size()) || !isHyphen(ends[last]), what + ": no hyphen ends it");
			Near(demerits(ends), best(last), what + ": the least demerits");
		}
	});

	Test("the paragraph composer: lines in consecutive slots, from the first", []
	{
		const PtsParagraph paragraph = Paragraph("aaa bbb ccc ddd eee fff ggg", {"justify"}, 75);
		const std::vector<PtsBreak> breaks = PtsBreakParagraph(paragraph);
		Ok(Slots(breaks) == std::vector<int>({0, 1, 2, 3}), "slots");
		Ok(breaks.size() == 4 && breaks[0].end == 8, "two words a line");
	});

	Test("the paragraph composer leaves a slot empty where nothing fits, if it may", []
	{
		PtsParagraph paragraph = Paragraph("aaa bbb ccc", {}, [](int slot) { return slot == 0 ? 20.0 : 100.0; });
		paragraph.maySkip = [](int slot) { return slot == 0; };
		const std::vector<PtsBreak> breaks = PtsBreakParagraph(paragraph);
		Ok(breaks.size() == 1 && breaks[0].slot == 1 && breaks[0].end == 11, "in the second slot");
	});

	Test("the paragraph composer goes on in the slot next says", []
	{
		PtsParagraph paragraph = Paragraph("aaa bbb ccc ddd", {}, 75);
		paragraph.next = [](int slot, int end) { return end == 8 ? 5 : slot + 1; };
		const std::vector<PtsBreak> breaks = PtsBreakParagraph(paragraph);
		Ok(Slots(breaks) == std::vector<int>({0, 5}), "next row");
	});

	// Slots 100 and up are the rows asked for again for a line holding an X,
	// as for a taller line: narrower, as beside a wrap object.
	const auto TallRows = [](PtsParagraph& paragraph, const std::string& pattern)
	{
		paragraph.span = [span = paragraph.span](int from, int slot, const PtsLineStart& at)
		{
			PtsSpan narrowed = span(from, slot, at);
			if (slot >= 100) narrowed.x1 = 40;
			return narrowed;
		};
		paragraph.next = [](int slot, int end) { return slot % 100 + 1; };
		paragraph.refit = [pattern](int slot, int from, int end, int* to)
		{
			const bool tall = pattern.substr(from, end - from).find('X') != std::string::npos;
			*to = tall && slot < 100 ? slot + 100 : slot;
			return true;
		};
	};

	Test("the paragraph composer fits a taller line again where refit says", [&TallRows]
	{
		const std::string pattern = "aaa bbb Xcc ddd";
		PtsParagraph paragraph = Paragraph(pattern, {}, 75);
		TallRows(paragraph, pattern);
		const std::vector<PtsBreak> breaks = PtsBreakParagraph(paragraph);
		Ok(Slots(breaks) == std::vector<int>({0, 101, 2}), "the X's line in its own row");
		Ok(breaks.size() == 3 && breaks[1].end == 12 && breaks[1].span.x1 == 40, "fitted there");
	});

	Test("the paragraph composer keeps a line out of a slot refit refuses it", []
	{
		const std::string pattern = "aaa bbb Xcc ddd";
		PtsParagraph paragraph = Paragraph(pattern, {}, 75);
		paragraph.refit = [pattern](int slot, int from, int end, int* to)
		{
			*to = slot;
			return slot != 1 || pattern.substr(from, end - from).find('X') == std::string::npos;
		};
		// Rows only have later tiles beside intrusions, where slots may be left empty.
		paragraph.maySkip = [](int slot) { return slot == 1; };
		const std::vector<PtsBreak> breaks = PtsBreakParagraph(paragraph);
		int from = 0;
		bool kept = !breaks.empty();
		for (const PtsBreak& line : breaks)
		{
			kept = kept && (line.slot != 1 || line.end <= 8);
			from = line.end;
		}
		Ok(kept && from == 15, "no X in the second slot");
	});

	Test("the paragraph composer leaves a slot empty for the slot skip says", []
	{
		PtsParagraph paragraph = Paragraph("aaa bbb ccc", {}, [](int slot) { return slot == 0 ? 20.0 : 100.0; });
		paragraph.maySkip = [](int slot) { return slot == 0; };
		paragraph.skip = [](int slot, int from) { return 7; };
		const std::vector<PtsBreak> breaks = PtsBreakParagraph(paragraph);
		Ok(breaks.size() == 1 && breaks[0].slot == 7, "in slot 7");
	});

	Test("the paragraph composer sets a line that fits nowhere as overflow says", []
	{
		const PtsParagraph paragraph = Paragraph("aa bbbbbbbbbbbb cc", {"justify"}, 75);
		const std::vector<PtsBreak> breaks = PtsBreakParagraph(paragraph);
		Ok(breaks.size() == 3 && breaks[0].end == 3 && breaks[1].end == 16, "the long word on its own");
		Ok(PtsBreakParagraph(Paragraph("", {}, 75)).empty(), "no items, no lines");
	});

	Test("style runs: each modifier on the runs before it; what it leaves out keeps theirs", []
	{
		// Sets characters 1 to 3 at size, and leaves the leading as it was.
		class Resize : public PtsModifier
		{
		public:
			explicit Resize(double size, bool autoLeading = false) : fSize(size), fAuto(autoLeading) {}
			const char* GetID() const override { return "resize"; }
			bool HasStyleRuns() const override { return true; }
			bool StyleRuns(std::vector<PtsStyleRun>& runs, const PtsLineContext& ctx) const override
			{
				seen.push_back(static_cast<int>(runs.size()));
				PtsStyleRun run;
				run.start = 1;
				run.end = 3;
				run.fontSize = fSize;
				run.autoLeading = fAuto;
				runs = {run};
				return true;
			}
			mutable std::vector<int> seen;
		private:
			double fSize;
			bool fAuto;
		};
		PtsStyleRun given;
		given.end = 5;
		given.fontSize = 10;
		given.leading = 12;
		const std::shared_ptr<Resize> first = std::make_shared<Resize>(20, true);
		const std::shared_ptr<Resize> second = std::make_shared<Resize>(30);
		const std::vector<PtsStyleRun> runs = PtsRestyleRuns({first, second}, {given}, 5, PtsLineContext());
		Ok(first->seen == std::vector<int>({1}) && second->seen == std::vector<int>({3}), "each gets the runs before it");
		Ok(runs.size() == 3 && runs[0].end == 1 && runs[1].end == 3 && runs[2].end == 5, "cut at 1 and 3, joined again");
		Ok(runs[1].fontSize == 30 && runs[1].autoLeading && runs[0].fontSize == 10 && runs[2].leading == 12, "sizes and leading");
		Ok(!PtsHasStyleRuns(Stack({"justify"})), "justify has none");
	});

	Test("modifier stack: ids in UTF-8, raw or escaped", []
	{
		std::vector<PtsModifierUse> stack;
		std::string error;
		Ok(PtsParseModifierStack("[{ \"id\": \"B\xC3\xB6" "dy\" }, { \"id\": \"Le\\u00e7on \\ud83d\\ude00\" }]", stack, error), error);
		Ok(stack.size() == 2 && stack[0].id == "B\xC3\xB6" "dy", "raw");
		Ok(stack.size() == 2 && stack[1].id == "Le\xC3\xA7on \xF0\x9F\x98\x80", "escaped");
	});

	Test("modifier stack: the attribute's list, read and written again", []
	{
		std::vector<PtsModifierUse> stack;
		std::string error;
		const std::string text = "[{\"id\": \"justify\"}, {\"id\": \"center-on-word-space\", \"enabled\": false, \"params\": {\"position\": 40}}]";
		Ok(PtsParseModifierStack(text, stack, error), error);
		Ok(stack.size() == 2 && stack[1].id == "center-on-word-space" && !stack[1].enabled && stack[1].params == "{\"position\":40}", "read");
		const std::string written = PtsStackText(stack);
		Ok(written == "[\n  {\"id\": \"justify\"},\n  {\"id\": \"center-on-word-space\", \"enabled\": false, \"params\": {\"position\":40}}\n]", written);
		std::vector<PtsModifierUse> again;
		Ok(PtsParseModifierStack(written, again, error) && again.size() == 2 && again[1].params == stack[1].params, "read again");
		Ok(PtsStackText({}) == "[]", "none");
		Ok(!PtsParseModifierStack("{}", stack, error) && error == "expected a list of modifiers", "not a list");
		Ok(!PtsParseModifierStack("[{}]", stack, error) && error == "a modifier has no \"id\"", "no id");
	});

	Test("modifier stack: errors say what's wrong", []
	{
		Ok(ParseError("[{ \"id\": \"a\" },]") != "", "trailing comma");
		Ok(ParseError("[{ \"id\": \"a\", \"params\": [] }]") == "the params of \"a\" aren't an object", "params not an object");
		Ok(ParseError("[{ \"id\": \"a\" },\n { \"id\": ]").find("line 2") != std::string::npos, "line number");
		Ok(ParseError("") != "", "empty");
	});

	// The fast path's stacks: the C++ modifiers, and ones for what the
	// demo's modifiers do that it must add up.
	const auto fastStacks = []
	{
		const std::shared_ptr<const PtsModifier> justify = PtsFindModifier("justify");
		const std::shared_ptr<const PtsModifier> semi = PtsFindModifier("semi-justify");
		std::vector<std::pair<std::string, PtsModifierStack>> stacks = {
			{"none", {}},
			{"justify", {justify}},
			{"semi-justify", {semi}},
			{"center", {PtsFindModifier("align-center")}},
			{"justify + center", PtsAlignmentStack(kPtsAlignJustifyCenter)},
			{"justify all", PtsAlignmentStack(kPtsAlignJustifyAll)},
			{"flush right", PtsAlignmentStack(kPtsAlignRight)},
			{"justify + center on a word space", {justify, std::make_shared<Fast::Axis>(PtsPin::kSpace, 0, 0.4)}},
			{"semi-justify + center on a letter", {semi, std::make_shared<Fast::Axis>(PtsPin::kLetter, U'e', 0.6)}},
			{"center on a letter, case", {std::make_shared<Fast::Axis>(PtsPin::kLetter, U'E', 0.5)}},
			{"rag", {std::make_shared<Fast::RagZone>()}},
			{"justify + rag", {justify, std::make_shared<Fast::RagZone>()}},
			{"gather", {std::make_shared<Fast::Gather>(), PtsFindModifier("justify")}},
			{"infinite", {std::make_shared<Fast::Infinite>(), std::make_shared<Fast::Soft>()}},
			{"infinite + rag", {std::make_shared<Fast::Infinite>(), std::make_shared<Fast::RagZone>()}},
			{"soft kashida", {std::make_shared<Fast::SoftKashida>()}},
			{"soft", {std::make_shared<Fast::Soft>()}},
			{"justify + penalty", {justify, std::make_shared<Fast::Penalty>()}},
		};
		return stacks;
	};

	Test("the fast path: every line of random paragraphs costs what it does built and solved", [&]
	{
		for (const std::pair<std::string, PtsModifierStack>& stack : fastStacks())
		{
			int measured = 0;
			for (uint32_t seed = 1; seed <= 60; seed++)
			{
				measured += PtsFastCheck::Check(stack.second, PtsFastCheck::RandomSetting(seed), stack.first);
			}
			Ok(measured > 1000, stack.first + ": " + std::to_string(measured) + " measured");
		}
	});

	Test("the fast path: the paragraph composer breaks as with lines built", [&]
	{
		for (const std::pair<std::string, PtsModifierStack>& stack : fastStacks())
		{
			for (uint32_t seed = 1; seed <= 20; seed++)
			{
				PtsFastCheck::SameBreaks(stack.second, PtsFastCheck::RandomSetting(seed, 80), stack.first);
			}
		}
	});

	Test("the fast path leaves lines to be built: the last, text both ways, a pin by index, a lead", []
	{
		const PtsModifierStack justify = Stack({"justify"});
		PtsFastCheck::Setting setting = PtsFastCheck::RandomSetting(7);
		// Text a level above the paragraph's in its middle, as numbers in Arabic.
		setting.levels = std::make_shared<PtsParagraphLevels>();
		setting.levels->levels.assign(setting.text->size(), 0);
		for (size_t c = setting.text->size() / 2; c < setting.text->size() / 2 + 3; c++)
		{
			setting.levels->levels[c] = 1;
		}
		int built = 0;
		const int measured = PtsFastCheck::Check(justify, setting, "levels", &built);
		const int middle = static_cast<int>(setting.text->size() / 2);
		std::unique_ptr<PtsFastLines> leveled = PtsFastCheck::FastOf(justify, setting);
		PtsSpan wide;
		wide.x1 = 1000;
		PtsEvaluation across;
		Ok(!leveled->Measure(middle - 2, middle + 6, {}, PtsFastCheck::ContextOf(setting, wide, middle - 2, middle + 6, PtsLineStart()),
							 PtsFastCheck::CandidateOf(setting, middle + 6), 0.0, across), "a line with text both ways: built");
		Ok(measured > 0 && built > 0, std::to_string(measured) + " measured, " + std::to_string(built) + " built");
		built = 0;
		Ok(PtsFastCheck::Check({std::make_shared<Fast::IndexPin>()}, setting, "index", &built) == 0 && built > 0, "a pin by index");
		std::unique_ptr<PtsFastLines> fast = PtsFastCheck::FastOf(justify, setting);
		PtsSpan span;
		span.x1 = 300;
		const int count = static_cast<int>(setting.items.size());
		PtsEvaluation evaluation;
		Ok(!fast->Measure(count - 3, count, {}, PtsFastCheck::ContextOf(setting, span, count - 3, count, PtsLineStart()),
						  PtsFastCheck::CandidateOf(setting, count), 0.0, evaluation), "the last line");
		Ok(!PtsFastLines::Applies({std::make_shared<PathState>()}) && PtsFastLines::Applies(justify), "not with lineEnd");
	});

	Test("the fast path: an anchor pin two candidates are equally near is left to be built", []
	{
		// Two word spaces equally near the middle: "aa bb cc" has its spaces
		// at 22.5 and 47.5 of 70.
		PtsFastCheck::Setting setting;
		setting.text = std::make_shared<std::u16string>(u"aa bb cc dd");
		setting.items = Items("aa bb cc dd");
		for (size_t k = 0; k < setting.items.size(); k++)
		{
			setting.items[k].charIndex = static_cast<int>(k);
		}
		setting.width = 200;
		const PtsModifierStack stack = {std::make_shared<Fast::Axis>(PtsPin::kSpace, 0, 0.5)};
		std::unique_ptr<PtsFastLines> fast = PtsFastCheck::FastOf(stack, setting);
		PtsSpan span;
		span.x1 = 200;
		PtsEvaluation evaluation;
		Ok(!fast->Measure(0, 9, {}, PtsFastCheck::ContextOf(setting, span, 0, 9, PtsLineStart()), PtsFastCheck::CandidateOf(setting, 9),
						  0.0, evaluation), "equally near: built");
		Ok(fast->Measure(0, 6, {}, PtsFastCheck::ContextOf(setting, span, 0, 6, PtsLineStart()), PtsFastCheck::CandidateOf(setting, 6),
						 0.0, evaluation), "one space: measured");
	});

	Test("tabs: the text after a tab starts, ends, centers or aligns its decimal at the stop", []
	{
		const auto tabs = [](std::vector<PtsTabStop> stops, double interval = 36.0)
		{
			std::shared_ptr<PtsTabs> made = std::make_shared<PtsTabs>();
			made->stops = stops;
			made->interval = interval;
			return made;
		};
		const auto stop = [](double position, PtsTabStop::Align align = PtsTabStop::kLeft)
		{
			PtsTabStop made;
			made.position = position;
			made.align = align;
			return made;
		};
		// The x of each item after setting the line, with the stops, in a span from x0.
		const auto set = [](const std::string& pattern, const std::shared_ptr<PtsTabs>& tabs, const std::vector<std::string>& ids = {},
							double x0 = 0.0)
		{
			PtsJustification justification;
			justification.tabs = tabs;
			const PtsSpan span = Span(x0, 200);
			return PtsEvaluateLine(Stack(ids), PtsMakeLine(Items(pattern), span, justification), Context(span));
		};
		Near(set("ab\tcd", tabs({stop(50)})).solution.xs[3], 50, "left");
		Near(set("ab\tcd", tabs({stop(10), stop(50)})).solution.xs[3], 50, "the first stop past the tab");
		Near(set("ab\tcd", tabs({stop(100, PtsTabStop::kRight)})).solution.xs[3], 80, "right");
		Near(set("ab\tcd", tabs({stop(100, PtsTabStop::kCenter)})).solution.xs[3], 90, "center");
		PtsTabStop decimal = stop(100, PtsTabStop::kChar);
		Near(set("a\t12.5", tabs({decimal})).solution.xs[2], 80, "on the decimal");
		Near(set("a\t125", tabs({decimal})).solution.xs[2], 70, "no decimal: its end at the stop");
		Near(set("ab\tcd\tef", tabs({stop(50), stop(100, PtsTabStop::kRight)})).solution.xs[6], 80, "two tabs, each to its stop");
		Near(set("ab\tcd", tabs({})).solution.xs[3], 36, "no stops: every interval");
		Near(set("abcd\tef", tabs({stop(30)})).solution.xs[5], 72, "past the stops: the next interval");
		Near(set("ab\tcdefgh", tabs({stop(50, PtsTabStop::kRight)})).solution.xs[3], 72, "too long for its stop: the next");
		{
			std::vector<PtsSolverItem> items = Items("ab\tcd");
			items[2].unit = 4.0;
			PtsJustification justification;
			justification.tabs = tabs({stop(300)}, 0.0);
			const PtsSolverLine line = PtsMakeLine(items, Span(0, 200), justification);
			Near(line.items[2].width, 4.0, "no stop in the span: a space of its font's");
			Ok(line.tabPins.empty(), "and no pin");
		}
		{
			const PtsSolverLine line = PtsMakeLine(Items("ab\t "), Span(0, 200), [&] { PtsJustification j; j.tabs = tabs({stop(50)}); return j; }());
			Near(line.items[2].width, 0.0, "ending the line: no width");
			Ok(line.tabPins.empty(), "and no pin");
		}
		Near(set("ab\tcd", tabs({stop(50)}), {"align-center"}).solution.xs[0], 0, "centered: the line starts at the span's start");
		{
			std::vector<PtsSolverItem> items = Items("ab\tcd");
			items[2].tabToEnd = true;
			PtsJustification justification;
			justification.tabs = tabs({stop(50)});
			const PtsSpan span = Span(0, 200);
			Near(PtsEvaluateLine({}, PtsMakeLine(items, span, justification), Context(span)).solution.xs[3], 180,
				 "a right indent tab: its text ends at the span's end");
		}
		Near(set("ab\tcd", tabs({stop(50)}), {}, 15).solution.xs[3], 50, "from the origin, not the line's start");
		{
			std::shared_ptr<PtsTabs> hanging = tabs({});
			hanging->indent = 30;
			Near(set("a\tbc", hanging).solution.xs[2], 30, "the left indent: a stop");
			hanging->stops = {stop(15)};
			Near(set("a\tbc", hanging).solution.xs[2], 15, "a stop before it first");
			hanging->stops = {stop(50)};
			Near(set("a\tbc", hanging).solution.xs[2], 30, "before a stop past it");
			Near(set("abcd\tef", hanging).solution.xs[5], 50, "past it: the stops after");
		}
		Near(set("ab\tcd", tabs({stop(50)}), {"align-center"}).solution.xs[3], 50, "centered, still at the stop");
		const PtsEvaluation justified = set("ab\tcd ef gh ij", tabs({stop(50)}), {"justify"});
		Ok(justified.fits, "justified fits");
		Near(justified.solution.xs[3], 50, "justified: the tab's text at its stop");
		Near(justified.solution.xs[13] + 10, 200, "justified: the text after the last tab to the edge");
		Ok(set("ab\tcd", nullptr).solution.xs[3] == 25, "no tabs: as wide as itself");
		PtsTabStop dotted = stop(100, PtsTabStop::kRight);
		dotted.leader = U".";
		const PtsEvaluation led = set("ab\tcd\tef", tabs({stop(50), dotted}));
		Ok(led.line.leaders.size() == 1 && led.line.leaders[0].first == 5 && led.line.leaders[0].second == U".",
		   "the leader of the stop a tab went to");
	});

	Test("tabs: a modifier's required pin that contradicts them is dropped", []
	{
		std::shared_ptr<PtsTabs> tabs = std::make_shared<PtsTabs>();
		PtsTabStop stop;
		stop.position = 50;
		tabs->stops = {stop};
		PtsJustification justification;
		justification.tabs = tabs;
		const PtsSpan span = Span(0, 200);
		// An anchor on the word space at the span's middle, required.
		const PtsModifierStack stack = {std::make_shared<Fast::Axis>(PtsPin::kSpace, 0, 0.5)};
		const PtsEvaluation evaluation =
			PtsEvaluateLine(stack, PtsMakeLine(Items("ab\tcd ef"), span, justification), Context(span));
		Ok(evaluation.fits, "fits");
		Near(evaluation.solution.xs[3], 50, "the tab's text at its stop");
		Ok(!evaluation.solution.dropped.empty(), "the anchor dropped");
	});

	Test("the fast path builds a line with a tab", []
	{
		PtsFastCheck::Setting setting;
		setting.text = std::make_shared<std::u16string>(u"aa bb\tcc dd");
		setting.items = Items("aa bb\tcc dd");
		for (size_t k = 0; k < setting.items.size(); k++)
		{
			setting.items[k].charIndex = static_cast<int>(k);
		}
		setting.width = 200;
		const PtsModifierStack justify = Stack({"justify"});
		std::unique_ptr<PtsFastLines> fast = PtsFastCheck::FastOf(justify, setting);
		PtsSpan span;
		span.x1 = 200;
		PtsEvaluation evaluation;
		Ok(!fast->Measure(0, 9, {}, PtsFastCheck::ContextOf(setting, span, 0, 9, PtsLineStart()), PtsFastCheck::CandidateOf(setting, 9),
						  0.0, evaluation), "with the tab: built");
		Ok(fast->Measure(0, 3, {}, PtsFastCheck::ContextOf(setting, span, 0, 3, PtsLineStart()), PtsFastCheck::CandidateOf(setting, 3),
						 0.0, evaluation), "before it: measured");
	});

	Test("CJK gaps: between kanji and kana, stretching to cjk.max; Japanese–Western spacing, a quarter em of the kanji (R.3)", []
	{
		// "aaAa": two kanji, a Latin letter, a kanji; size 10, the Latin 8.
		std::vector<PtsSolverItem> items = Items("aaAa");
		for (PtsSolverItem& item : items)
		{
			item.size = 10.0;
		}
		items[2].size = 8.0;
		items[0].gap = PtsSolverItem::kCjkGap; // at the line's start: none
		items[1].gap = PtsSolverItem::kCjkGap;
		items[2].gap = PtsSolverItem::kMixedBefore;
		items[3].gap = PtsSolverItem::kMixedAfter;
		const auto gapsOf = [&items](const PtsJustification& justification)
		{
			std::vector<PtsExpansion> gaps;
			for (const PtsExpansion& e : PtsMakeLine(items, Span(0, 100), justification).expansions)
			{
				if (e.kind == PtsExpansion::kCjk || e.kind == PtsExpansion::kMixed)
				{
					gaps.push_back(e);
				}
			}
			return gaps;
		};
		const std::vector<PtsExpansion> gaps = gapsOf(PtsJustification());
		Ok(gaps.size() == 3, "three gaps");
		Ok(gaps[0].kind == PtsExpansion::kCjk && gaps[0].after == 0, "kanji–kanji");
		Near(gaps[0].natural, 0.0, "nothing at first");
		Near(gaps[0].limits.stretch, 2.5, "to a quarter em");
		Near(gaps[0].limits.shrink, 0.0, "never shrinks");
		Ok(gaps[1].kind == PtsExpansion::kMixed && gaps[2].kind == PtsExpansion::kMixed, "kanji–Latin, Latin–kanji");
		for (const PtsExpansion& mixed : {gaps[1], gaps[2]})
		{
			Near(mixed.natural, 2.5, "a quarter em of the kanji");
			Near(mixed.limits.shrink, 1.25, "to an eighth");
			Near(mixed.limits.stretch, 2.5, "to a half");
		}
		Ok(gaps[1].priority < gaps[0].priority, "mixed before cjk");
		Near(PtsMakeLine(items, Span(0, 100), PtsJustification()).naturalWidth, 45.0, "the mixed spaces in its width");
		PtsJustification off;
		off.cjk.autospace = false;
		off.cjk.max = 0.5;
		const std::vector<PtsExpansion> without = gapsOf(off);
		Ok(without.size() == 1 && without[0].kind == PtsExpansion::kCjk, "without autospace, no mixed spaces");
		Near(without[0].limits.stretch, 5.0, "cjk.max");
	});

	Test("CJK gaps: Justify stretches word spaces, then mixed spaces, then the gaps; past their max, the gaps", []
	{
		// "aa aAaa": kanji, a space, kanji, Latin, kanji; all 10 wide at size 10.
		std::vector<PtsSolverItem> items = Items("aa aAaa");
		for (PtsSolverItem& item : items)
		{
			item.size = 10.0;
		}
		items[1].gap = items[6].gap = PtsSolverItem::kCjkGap;
		items[4].gap = PtsSolverItem::kMixedBefore;
		items[5].gap = PtsSolverItem::kMixedAfter;
		const auto widths = [&items](double width)
		{
			const PtsSpan span = Span(0, width);
			const PtsEvaluation e = PtsEvaluateLine(Stack({"justify"}), PtsMakeLine(items, span, PtsJustification()), Context(span));
			Near(e.solution.xs.back() + 10, width, "fills the line at " + std::to_string(width));
			std::map<PtsExpansion::Kind, std::vector<double>> out;
			for (size_t k = 0; k < e.line.expansions.size(); k++)
			{
				out[e.line.expansions[k].kind].push_back(e.solution.widths[k]);
			}
			return out;
		};
		// Natural 60 + 5 + 2.5 + 2.5 = 70. At 74: the space to its max (6.65),
		// the mixed spaces 1.175 more each, the gaps nothing.
		std::map<PtsExpansion::Kind, std::vector<double>> at = widths(74);
		NearAll(at[PtsExpansion::kSpace], {6.65});
		NearAll(at[PtsExpansion::kMixed], {3.675, 3.675});
		NearAll(at[PtsExpansion::kCjk], {0.0, 0.0});
		// At 80: the mixed spaces at their max (5), the gaps the rest.
		at = widths(80);
		NearAll(at[PtsExpansion::kMixed], {5.0, 5.0});
		NearAll(at[PtsExpansion::kCjk], {(80.0 - 76.65) / 2, (80.0 - 76.65) / 2});
		// At 68: the space shrinks first (to 4), then the mixed spaces.
		at = widths(68);
		NearAll(at[PtsExpansion::kSpace], {4.0});
		NearAll(at[PtsExpansion::kMixed], {2.0, 2.0});
	});

	Test("aki: beside brackets, commas and middle dots, not after a full stop nor at the line's ends; dots shrink first (R.4)", []
	{
		// x「y」、z。w・ : nine glyphs 10 wide at size 10, 「 with 5 before its
		// ink, 」、。 5 after, ・ 2.5 either side.
		std::vector<PtsSolverItem> items = Items("xoyccz.wd");
		for (PtsSolverItem& item : items)
		{
			item.size = 10.0;
		}
		items[1].aki = PtsAki{PtsAki::kOpen, 5.0, 0.0};
		items[3].aki = PtsAki{PtsAki::kClose, 0.0, 5.0};
		items[4].aki = PtsAki{PtsAki::kComma, 0.0, 5.0};
		items[6].aki = PtsAki{PtsAki::kStop, 0.0, 5.0};
		items[8].aki = PtsAki{PtsAki::kDot, 2.5, 2.5};
		const PtsSolverLine line = PtsMakeLine(items, Span(0, 96), PtsJustification());
		std::vector<int> after;
		std::vector<double> shrink;
		std::vector<double> priority;
		for (const PtsExpansion& e : line.expansions)
		{
			if (e.kind == PtsExpansion::kAki)
			{
				after.push_back(e.after);
				shrink.push_back(e.limits.shrink);
				priority.push_back(e.priority);
				Near(e.natural, 0.0, "nothing at first");
				Near(e.limits.stretch, 0.0, "never stretches");
			}
		}
		Ok(after == std::vector<int>({0, 3, 4, 7}), "before 「, after 」 and 、, before ・; not after 。 nor ・ at the end");
		NearAll(shrink, {5.0, 5.0, 5.0, 2.5});
		Ok(priority[3] < priority[0] && priority[0] == priority[1] && priority[1] == priority[2], "the dot's first");
		Near(line.naturalWidth, 90.0, "no width of their own");
		// In 86, 4 less than natural: the dot's 2.5, then 0.5 from each other.
		const PtsSpan span = Span(0, 86);
		const PtsEvaluation e = PtsEvaluateLine(Stack({"justify"}), PtsMakeLine(items, span, PtsJustification()), Context(span));
		Ok(e.fits, "fits by shrinking the aki");
		std::vector<double> widths;
		for (size_t k = 0; k < e.line.expansions.size(); k++)
		{
			if (e.line.expansions[k].kind == PtsExpansion::kAki)
			{
				widths.push_back(e.solution.widths[k]);
			}
		}
		NearAll(widths, {-0.5, -0.5, -0.5, -2.5});
	});

	Test("line edges: punctuation ending a line keeps its aki if it fits with word spaces shrunk, else drops or hangs it (R.5)", []
	{
		// Glyphs 10 wide at size 10, the last punctuation with 5 of aki after its ink.
		const auto line = [](const std::string& pattern, PtsAki aki)
		{
			std::vector<PtsSolverItem> items = Items(pattern);
			for (PtsSolverItem& item : items)
			{
				item.size = 10.0;
			}
			items.back().aki = aki;
			return items;
		};
		const PtsAki comma{PtsAki::kComma, 0.0, 5.0};
		const PtsAki stop{PtsAki::kStop, 0.0, 5.0};
		const auto trim = [](std::vector<PtsSolverItem>& items, double width, const PtsCjk& cjk, bool hyphenated = false)
		{
			PtsJustification justification;
			justification.cjk = cjk;
			const PtsSpan span = Span(0, width);
			return PtsTrimLineEdges(items, hyphenated, false, span, justification, Stack({"justify"}), Context(span));
		};
		const PtsCjk jlreq;
		std::vector<PtsSolverItem> items = line("aaaaaaaa,", comma);
		Ok(!trim(items, 90, jlreq) && items.back().width == 10.0, "fits: kept");
		Ok(trim(items, 86, jlreq), "only by shrinking the aki: dropped");
		Near(items.back().width, 5.0, "dropped");
		// With a word space, it shrinks first: kept while that's enough.
		items = line("aaa aaaa,", comma);
		Ok(!trim(items, 84, jlreq), "the space's 1 is enough: kept");
		Ok(trim(items, 83, jlreq) && items.back().width == 5.0, "not enough: dropped");
		// Hanging: when dropping isn't enough; a full stop or comma only.
		PtsCjk hang;
		hang.hang = true;
		items = line("aaaaaaaa.", stop);
		Ok(trim(items, 86, hang) && items.back().width == 5.0, "dropping is enough: dropped, not hung");
		items = line("aaaaaaaa.", stop);
		Ok(trim(items, 84, hang) && items.back().width == 0.0, "it isn't: hung");
		items = line("aaaaaaaa)", PtsAki{PtsAki::kClose, 0.0, 5.0});
		Ok(trim(items, 84, hang) && items.back().width == 5.0, "a closing bracket doesn't hang: the narrowest, dropped");
		// JIS X 4051: a comma always set solid, a full stop never.
		PtsCjk jis;
		jis.jis = true;
		items = line("aaaaaaaa,", comma);
		Ok(trim(items, 200, jis) && items.back().width == 5.0, "JIS: the comma solid, though it fits");
		items = line("aaaaaaaa.", stop);
		Ok(!trim(items, 86, jis), "JIS: the full stop keeps its aki");
		// A middle dot drops both quarters, its ink moved back.
		items = line("aaaaaaaa:", PtsAki{PtsAki::kDot, 2.5, 2.5});
		Ok(trim(items, 86, jlreq) && items.back().width == 5.0, "the dot solid");
		Near(items.back().inkShift, -2.5, "its ink moved back");
		Ok(items.back().aki.before == 0.0, "no aki before it left to shrink");
		// Before a hyphen, nothing.
		items = line("aaaaaaaa,", comma);
		PtsSolverItem hyphen;
		hyphen.width = 5.0;
		items.push_back(hyphen);
		Ok(!trim(items, 86, jlreq, true), "not before a hyphen");
	});

	Test("line edges: an opening bracket starting a line is set solid, half, or half on the paragraph's first line (R.5)", []
	{
		const auto line = []()
		{
			std::vector<PtsSolverItem> items = Items("(aaa");
			items[0].aki = PtsAki{PtsAki::kOpen, 5.0, 0.0};
			return items;
		};
		const auto trim = [](std::vector<PtsSolverItem>& items, PtsCjk::LineHead head, bool first)
		{
			PtsJustification justification;
			justification.cjk.lineHead = head;
			const PtsSpan span = Span(0, 100);
			return PtsTrimLineEdges(items, false, first, span, justification, Stack({"justify"}), Context(span));
		};
		std::vector<PtsSolverItem> items = line();
		Ok(trim(items, PtsCjk::kHeadSolid, true) && items[0].width == 5.0, "solid, even the paragraph's first");
		Near(items[0].inkShift, -5.0, "its ink moved back");
		items = line();
		Ok(!trim(items, PtsCjk::kHeadHalf, false) && items[0].width == 10.0, "half: kept");
		items = line();
		Ok(!trim(items, PtsCjk::kHeadFirstHalf, true), "first half: kept on the first line");
		Ok(trim(items, PtsCjk::kHeadFirstHalf, false) && items[0].width == 5.0, "and solid after");
	});

	Test("push in first: a line that fits by shrinking is kept, in both composers (R.3)", []
	{
		// The single-line composer: the longest line fits by shrinking, the
		// shorter one costs less.
		std::vector<PtsEvaluation> lines = {Tentative(true, 10), Tentative(true, 50)};
		lines[0].line.span = lines[1].line.span = Span(0, 100);
		lines[0].line.naturalWidth = 90;
		lines[1].line.naturalWidth = 104;
		const auto best = [&lines](bool pushIn)
		{
			return PtsBestLine(2, [&lines](int n) { return lines[n].line.naturalWidth; }, 100,
							   [&lines](int n) -> const PtsEvaluation& { return lines[n]; }, nullptr, 200, pushIn);
		};
		Ok(best(false) == 0, "by cost, the shorter");
		Ok(best(true) == 1, "pushing in, the longer");
		lines[1].line.naturalWidth = 99;
		Ok(best(true) == 0, "one that doesn't shrink isn't kept");
		// The paragraph composer: ten words of 20 and one of 10 fit in 252
		// only shrunk 8 of 10; without the short word, stretched 7 of 14.85.
		const std::string text = "aa aa aa aa aa aa aa aa aa aa a aaaa";
		PtsParagraph paragraph = Paragraph(text, {"justify"}, 252);
		Ok(PtsBreakParagraph(paragraph)[0].end == 30, "by cost, the word pushed out");
		paragraph.pushIn = true;
		Ok(PtsBreakParagraph(paragraph)[0].end == 32, "pushing in, it stays");
	});

	Test("the fast path: lines with CJK gaps cost what they do built", []
	{
		int failed = 0;
		for (uint32_t seed = 1; seed <= 30; seed++)
		{
			PtsFastCheck::Setting setting = PtsFastCheck::RandomSetting(seed);
			for (size_t k = 1; k < setting.items.size(); k++)
			{
				if (!setting.items[k].isSpace && !setting.items[k - 1].isSpace)
				{
					setting.items[k].gap = k % 5 == 0 ? PtsSolverItem::kMixedBefore : k % 7 == 0 ? PtsSolverItem::kMixedAfter
						: PtsSolverItem::kCjkGap;
				}
			}
			setting.justification.cjk.max = seed % 2 == 0 ? 0.25 : 0.5;
			PtsFastCheck::Check(Stack({"justify"}), setting, "cjk gaps");
			failed += PtsFastCheck::SameBreaks(Stack({"justify"}), setting, "cjk gaps") ? 0 : 1;
		}
		Ok(failed == 0, "the same breaks");
	});

	return Finish();
}

// End, PtsEngineTest.cpp.
