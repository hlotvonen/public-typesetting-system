//========================================================================================
//
//  Wax log tests: the records PtsMakeWaxLog writes, read by WRServices' own
//  SubstitutionLog (InDesign's, linked from its Frameworks folder by run.sh),
//  as InDesign reads a line's log to put the cursor in it.
//
//========================================================================================

#include "PtsTest.h"
#include "PtsWaxLog.h"

#include "SubstitutionLog.h"
#include "WRMem.h"

#include <cstdlib>

using namespace PtsTest;

namespace
{
	void* Allocate(size_t size, void*) { return std::malloc(size); }
	void Free(void* pointer, void*) { std::free(pointer); }

	/** WRServices' SubstitutionLog with log's records. */
	struct Loaded
	{
		SubstitutionLog log;

		explicit Loaded(const PtsWaxLog& made)
		{
			for (uint16_t token : made.subs)
			{
				log.Append(static_cast<SubstitutionLog::Token>(token));
			}
			for (size_t k = 0; k + 1 < made.clusters.size(); k += 2)
			{
				log.AppendCluster(made.clusters[k], static_cast<SLCount>(made.clusters[k + 1]));
			}
			log.SetInputCount(made.inputCount);
			log.SetOutputCount(made.outputCount);
		}

		/** "glyph inner direction component" for a character, as InDesign maps it. */
		std::string Map(int c) const
		{
			I2OMapping mapping(c, 0);
			log.InputToOutput(mapping);
			return std::to_string(mapping.fOutput.index) + " " + std::to_string(mapping.fOutput.inner) + " " +
				std::to_string(mapping.fDir ? 1 : 0) + " " + std::to_string(mapping.fComponentIndex);
		}
	};

	PtsLogRun Run(std::vector<int> counts, bool reversed)
	{
		PtsLogRun run;
		run.glyphCounts = counts;
		run.reversed = reversed;
		return run;
	}
}

int main()
{
	static WRMemObj memory = {Allocate, Free, nullptr};
	InitWRMem(&memory);

	Test("a right-to-left run: reversed, each character's start at its glyph's right edge", []
	{
		// Characters: one glyph; two (a dotless beh and its dot); lam and
		// alef, one ligature glyph; one glyph. Then the line's end, left to right.
		PtsWaxLog made;
		Ok(PtsMakeWaxLog({Run({1, 2, 1, 0, 1}, true), Run({1}, false)}, made), "made");
		// The records WRServices makes for the same, by its own calls.
		SubstitutionLog expected;
		expected.RecordMultiple(2, 1);
		expected.StartLigature(2);
		expected.LigatureComponent(3);
		expected.LigatureComponent(4);
		expected.EndLigature(2);
		expected.RecordReverse(5, 0);
		Ok(made.subs == std::vector<uint16_t>(expected.Subs().PeekArray(), expected.Subs().PeekArray() + expected.GetSubsSize()),
		   "the records SubstitutionLog makes");
		Ok(made.inputCount == 6 && made.outputCount == 6, "6 characters, 6 glyphs");
		Loaded loaded(made);
		Ok(loaded.log.Verify(6, 6) == SubstitutionLog::kConsistent, "consistent");
		Ok(loaded.Map(0) == "4 100 1 0", "the first character: the rightmost glyph, from its right: " + loaded.Map(0));
		Ok(loaded.Map(1) == "3 100 1 0", "two glyphs, the right one first: " + loaded.Map(1));
		Ok(loaded.Map(2) == "1 100 1 0", "lam: the ligature: " + loaded.Map(2));
		Ok(loaded.Map(3) == "1 50 1 1", "alef: its second half: " + loaded.Map(3));
		Ok(loaded.Map(4) == "0 100 1 0", "the last: the leftmost glyph: " + loaded.Map(4));
		Ok(loaded.Map(5) == "5 0 0 0", "the line's end, left to right: " + loaded.Map(5));
		SLIndex start = -1;
		SLCount count = 0;
		loaded.log.GetCluster(3, start, count);
		Ok(start == 3 && count == 1, "a cluster each");
	});

	Test("runs in text order: left to right, right to left, left to right", []
	{
		PtsWaxLog made;
		Ok(PtsMakeWaxLog({Run({1, 1}, false), Run({1, 1, 1}, true), Run({1}, false)}, made), "made");
		Loaded loaded(made);
		Ok(loaded.log.Verify(6, 6) == SubstitutionLog::kConsistent, "consistent");
		Ok(loaded.Map(0) == "0 0 0 0" && loaded.Map(1) == "1 0 0 0", "left to right as it is");
		Ok(loaded.Map(2) == "4 100 1 0" && loaded.Map(3) == "3 100 1 0" && loaded.Map(4) == "2 100 1 0",
		   "the right-to-left run reversed in its place");
		Ok(loaded.Map(5) == "5 0 0 0", "then left to right again");
	});

	Test("runs moved into the line's order: a right-to-left line, its runs left to right", []
	{
		// In text order: A, right to left, three characters, the second with
		// two glyphs; B, digits, left to right; C, right to left. On the
		// page, from the left: C, B, A.
		PtsLogRun a = Run({1, 2, 1}, true);
		a.order = 2;
		PtsLogRun b = Run({1, 1}, false);
		b.order = 1;
		PtsLogRun c = Run({1, 1}, true);
		c.order = 0;
		PtsWaxLog made;
		Ok(PtsMakeWaxLog({a, b, c}, made), "made");
		Loaded loaded(made);
		Ok(loaded.log.Verify(7, 8) == SubstitutionLog::kConsistent, "consistent");
		Ok(loaded.Map(5) == "1 100 1 0" && loaded.Map(6) == "0 100 1 0", "C first, reversed");
		Ok(loaded.Map(3) == "2 0 0 0" && loaded.Map(4) == "3 0 0 0", "then B, as it is");
		Ok(loaded.Map(0) == "7 100 1 0" && loaded.Map(1) == "6 100 1 0" && loaded.Map(2) == "4 100 1 0",
		   "then A, reversed: " + loaded.Map(0) + ", " + loaded.Map(1) + ", " + loaded.Map(2));
		// The glyphs, as InDesign reads them back: each to its character.
		SLInnerPosition inner = 0;
		Ok(loaded.log.OutputToInput(2, inner) == 3 && loaded.log.OutputToInput(5, inner) == 1, "glyphs to characters");
	});

	Test("a character with no glyph and none to join: deleted, at the next glyph", []
	{
		PtsWaxLog made;
		Ok(PtsMakeWaxLog({Run({0, 2, 0, 1}, false)}, made), "made");
		Loaded loaded(made);
		Ok(loaded.log.Verify(4, 3) == SubstitutionLog::kConsistent, "consistent");
		Ok(loaded.Map(0) == "0 0 0 0", "the first, deleted");
		Ok(loaded.Map(1) == "0 0 0 0", "two glyphs");
		Ok(loaded.Map(3) == "2 0 0 0", "after the deleted one");
	});

	Test("a kashida's tatweels are the letter's glyphs too", []
	{
		// A letter, then one with its glyph and two tatweels, then a letter.
		PtsWaxLog made;
		Ok(PtsMakeWaxLog({Run({1, 3, 1}, true)}, made), "made");
		Loaded loaded(made);
		Ok(loaded.log.Verify(3, 5) == SubstitutionLog::kConsistent, "consistent");
		Ok(loaded.Map(0) == "4 100 1 0" && loaded.Map(1) == "3 100 1 0" && loaded.Map(2) == "0 100 1 0", "mapped past the tatweels");
	});

	Test("too much for a substitution log: not made", []
	{
		PtsWaxLog made;
		Ok(!PtsMakeWaxLog({Run({300}, false)}, made), "300 glyphs for one character");
		Ok(PtsMakeWaxLog({}, made) && made.subs.empty() && made.inputCount == 0, "an empty line: an empty log");
	});

	return Finish();
}

// End, PtsWaxLogTest.cpp.
