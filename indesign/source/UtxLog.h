//========================================================================================
//
//  Diagnostic log for the Untext plug-in.
//
//========================================================================================

#ifndef __UtxLog_h__
#define __UtxLog_h__

#include <chrono>

/** Appends a printf-style message to ~/Library/Logs/Untext.log. Logging is off
	until that file exists: create it to turn logging on, delete it to turn it off.
*/
void UtxLog(const char* format, ...);

/** @return kTrue if ~/Library/Logs/<name> exists, as it was up to a second
	ago. Used for switches while testing.
*/
bool16 UtxLogFlag(const char* name);

/** @return kTrue if what happens on every line composed is logged too:
	while ~/Library/Logs/Untext-verbose exists, as well as Untext.log. It
	slows composing down.
*/
bool16 UtxLogVerbose();

/** The parts of composing UtxTimer times. */
enum UtxTimed
{
	kUtxTimeRecompose,	// IParagraphComposer::Recompose, all of it
	kUtxTimeRebuild,	// IParagraphComposer::RebuildLineToFit, all of it
	kUtxTimeCanCompose,
	kUtxTimeSettings,
	kUtxTimeStateBefore,
	kUtxTimeLineStart,
	kUtxTimeRead,
	kUtxTimeTiles,
	kUtxTimeBreak,
	kUtxTimeEvaluate,
	kUtxTimeTotals,		// the paragraph's totals for the fast path (UtxFastLinesOf)
	kUtxTimeRuns,
	kUtxTimeComposed,
	kUtxTimeDamage,	// marking the paragraphs after for composing again
	kUtxTimeCount
};

/** Times a part of composing, from its making to its end, while
	~/Library/Logs/Untext-timing exists (and Untext.log). Each second with
	any composing logs the calls and time of each part. Parts inside others
	are counted in both.
*/
class UtxTimer
{
public:
	explicit UtxTimer(UtxTimed part);
	~UtxTimer();

private:
	UtxTimer(const UtxTimer&) = delete;
	UtxTimer& operator=(const UtxTimer&) = delete;

	const UtxTimed fPart;
	const bool fOn;
	std::chrono::steady_clock::time_point fStart;
};

#endif // __UtxLog_h__
// End, UtxLog.h.
