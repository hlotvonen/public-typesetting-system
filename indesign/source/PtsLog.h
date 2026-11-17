//========================================================================================
//
//  Diagnostic log for the PTS plug-in.
//
//========================================================================================

#ifndef __PtsLog_h__
#define __PtsLog_h__

#include <chrono>

/** Appends a printf-style message to ~/Library/Logs/PTS.log. Logging is off
	until that file exists: create it to turn logging on, delete it to turn it off.
*/
void PtsLog(const char* format, ...);

/** @return kTrue if ~/Library/Logs/<name> exists, as it was up to a second
	ago. Used for switches while testing.
*/
bool16 PtsLogFlag(const char* name);

/** @return kTrue if what happens on every line composed is logged too:
	while ~/Library/Logs/PTS-verbose exists, as well as PTS.log. It
	slows composing down.
*/
bool16 PtsLogVerbose();

/** The parts of composing PtsTimer times. */
enum PtsTimed
{
	kPtsTimeRecompose,	// IParagraphComposer::Recompose, all of it
	kPtsTimeRebuild,	// IParagraphComposer::RebuildLineToFit, all of it
	kPtsTimeCanCompose,
	kPtsTimeSettings,
	kPtsTimeStateBefore,
	kPtsTimeLineStart,
	kPtsTimeRead,
	kPtsTimeTiles,
	kPtsTimeBreak,
	kPtsTimeEvaluate,
	kPtsTimeTotals,		// the paragraph's totals for the fast path (PtsFastLinesOf)
	kPtsTimeRuns,
	kPtsTimeComposed,
	kPtsTimeDamage,	// marking the paragraphs after for composing again
	kPtsTimeCount
};

/** Times a part of composing, from its making to its end, while
	~/Library/Logs/PTS-timing exists (and PTS.log). Each second with
	any composing logs the calls and time of each part. Parts inside others
	are counted in both.
*/
class PtsTimer
{
public:
	explicit PtsTimer(PtsTimed part);
	~PtsTimer();

private:
	PtsTimer(const PtsTimer&) = delete;
	PtsTimer& operator=(const PtsTimer&) = delete;

	const PtsTimed fPart;
	const bool fOn;
	std::chrono::steady_clock::time_point fStart;
};

#endif // __PtsLog_h__
// End, PtsLog.h.
