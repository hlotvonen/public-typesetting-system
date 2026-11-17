//========================================================================================
//
//  A wax line's character-to-glyph log, as InDesign's World-Ready Composer
//  leaves one, for lines with text in both directions.
//
//========================================================================================

#ifndef __PtsWaxLog_h__
#define __PtsWaxLog_h__

#include <cstdint>
#include <vector>

/*	InDesign puts the cursor in a wax line, and selects in it, through the
	line's log (IWaxLineSubLog): which glyph each character became, and which
	way it reads. With none, it takes every run as left to right, so in a
	right-to-left line the cursor goes the wrong way (plan-scripts.md, S2).
	A plug-in can't make InDesign's log, but it can switch a line's to a
	substitution log (WRServices' SubstitutionLog, SubstitutionLog.h in the
	SDK) and write its records. This makes them: plain C++, tested against
	WRServices' own SubstitutionLog (tests/PtsWaxLogTest.cpp).

	The records, from the header: an op marker (high bit) with its op and
	count in one token, then indexes into the glyph array as the ops before
	left it. A character with several glyphs is a Multiple, a character with
	none after one with one glyph is a ligature of them, any other with none
	a Delete, and each right-to-left run is reversed (Swap), which is what
	makes InDesign put a character's start at its glyph's right edge. Then
	the runs are moved (Move) into the order the line has them: left to
	right, as the World-Ready Composer's.
*/

/** A wax run, given in text order: how many glyphs each of its characters
	has, in text order, whether it is right to left, and its place in the
	line's runs. Its glyphs are its characters', in text order, or reversed
	if it is. */
struct PtsLogRun
{
	std::vector<int> glyphCounts;
	bool reversed = false;
	/** Its index in the line's runs, which the log's glyph indexes count
		through; -1 for text order. */
	int order = -1;
};

/** A substitution log's contents. */
struct PtsWaxLog
{
	std::vector<uint16_t> subs;
	/** Each character's cluster, as start and count: one each. */
	std::vector<uint16_t> clusters;
	int inputCount = 0;
	int outputCount = 0;
};

/** Makes the log of a line with these runs, in text order.
	@return false if it can't be written as a substitution log: a character
		with more than 255 glyphs, or more than 32767 glyphs in the line. */
bool PtsMakeWaxLog(const std::vector<PtsLogRun>& runs, PtsWaxLog& log);

#endif // __PtsWaxLog_h__

// End, PtsWaxLog.h.
