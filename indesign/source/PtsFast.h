//========================================================================================
//
//  Tried lines measured from totals, without building them: the C++ port
//  of the demo's fast.js (plan-performance.md 5.6).
//
//========================================================================================

#ifndef __PtsFast_h__
#define __PtsFast_h__

#include <map>
#include <string>
#include <vector>

#include "PtsEngine.h"

/*	Plain C++ with no InDesign types, like PtsEngine, so it is tested outside
	InDesign (indesign/tests).

	The paragraph composer tries a few thousand lines a paragraph and keeps a
	few dozen. Built, each tried line is made (PtsMakeLine), glued, and
	solved; its glue is a call into QuickJS for a modifier from the files.
	Here each expansion the paragraph's items make is glued once, in one
	call for the paragraph, and its values go in running totals by slot: 2p
	for the gap before item p (letter spacing after item p - 1, a kashida
	before p), 2p + 1 for item p (its glyph's expansion, or a run of word
	spaces starting there). Slots are in the order of the solver's keys, so
	a line's expansions are a range of slots, and so are those before an
	anchor on it. A tried line's Rag, Align and Pins see a light line made
	from its sums, and PtsSolveSums solves it from them.

	A line's sums are differences of running totals, so its cost may differ
	from the solver's in its last bits, which can flip a choice between
	lines that cost the same (plan-performance.md 7.2). The tests compare
	both ways.
*/

class PtsFastLines
{
public:
	/** @return true if the stack's tried lines may be measured: none of its
		modifiers has LineEnd, which reads the built line. */
	static bool Applies(const PtsModifierStack& stack);

	/** Glues the paragraph's expansions, as PtsMakeLine makes them for its
		items with the justification and PtsEvaluateLine glues them.
		@param items IN the paragraph's, in order; charIndex into ctx.text.
		@param ctx IN the paragraph's: its text, style, measure and levels;
			glue is told it isn't the last line. */
	PtsFastLines(const PtsModifierStack& stack, const std::vector<PtsSolverItem>& items, const PtsJustification& justification,
				 const PtsLineContext& ctx);

	/** Evaluates a tried line from its sums, as PtsEvaluateLine evaluates it
		built (PtsMakeLine, without a lead): its fits, cost, fitness, dropped
		pins, penalty and allowed, and ctx; no line, no positions.
		@param from IN its first item.
		@param end IN the item after its last.
		@param tail IN items it adds after its last (a hyphen), with no character.
		@param ctx IN its hooks' ctx, span included.
		@param candidate IN its break.
		@param baseline IN its baseline, which hooks see.
		@param evaluation OUT the evaluation.
		@return false if it must be built: the paragraph's last line, whose
			glue may differ; one with text a level above the paragraph's,
			which is solved in the order it reads; one with a tab; a tail after a space; a pin
			by an item's or expansion's index; or an anchor pin with two
			candidates too near equally near to tell which it holds. */
	bool Measure(int from, int end, const std::vector<PtsSolverItem>& tail, const PtsLineContext& ctx,
				 const PtsBreakCandidate& candidate, double baseline, PtsEvaluation& evaluation,
				 const PtsSpan* lineSpan = nullptr);

	/** How many lines Measure measured, and how many it left to be built. */
	int measured = 0;
	int built = 0;

private:
	/** What a hyphen adds: its expansions' sums, its items' widths; or, ok
		false, nothing it can add. */
	struct Tail
	{
		bool ok = false;
		PtsSums sums;
		double width = 0.0;
	};

	/** A tried line, as sums: its first and last visible items (last one
		past), the slot its expansions start from, its natural width and its
		expansions' sums. */
	struct Line
	{
		int from = 0;
		int end = 0;
		int first = 0;
		int last = 0;
		int fromSlot = 0;
		double natural = 0.0;
		PtsSums total;
	};

	PtsSums SumOf(int s, int t) const;
	const Tail& TailOf(int end, const std::vector<PtsSolverItem>& tail);
	const std::vector<int>& NextAnchor(const PtsPin& pin);
	PtsSumsPoint PointAt(const Line& line, int a) const;
	/** The anchor a pin holds on the line: of its word spaces, or its items
		with the letter, the one whose natural center is nearest the share
		pin.near of its natural width (AnchorOn). @return 0 if it has none, 1
		if found, -1 if two are too near equally near to tell. */
	int Anchor(const Line& line, const PtsPin& pin, PtsSumsPoint& point);

	PtsModifierStack fStack;
	std::vector<PtsSolverItem> fItems;
	PtsJustification fJustification;
	const std::u16string* fText = nullptr;
	/** Whether a modifier has Pins, which may read a tried line's align: else it isn't asked for. */
	bool fReadsAlign = true;
	/** What glue is told: the paragraph's ctx, not the last line. */
	PtsLineContext fGlueContext;
	/** Running totals by slot: fTotals[s] has the slots before s. */
	std::vector<PtsSums> fTotals;
	/** Whether a slot holds any expansion. */
	std::vector<bool> fFilled;
	/** Running total of the items' widths. */
	std::vector<double> fWidth;
	/** The first visible item from p on (n if none), and one past the last
		visible item before p (0 if none). */
	std::vector<int> fFirstVisible;
	std::vector<int> fVisibleEnd;
	/** Before item p, how many items there are in text a level above the
		paragraph's, or tabs, whose width is the line's (PtsSetTabs): a line
		with one is built. */
	std::vector<int> fAgainst;
	std::map<int, Tail> fTails;
	/** For each kind of anchor, the next item from p that it may hold. */
	std::map<std::u32string, std::vector<int>> fAnchors;
};

#endif // __PtsFast_h__
// End, PtsFast.h.
