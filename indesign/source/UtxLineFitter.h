//========================================================================================
//
//  Makes the glyph runs of a line Untext composed.
//
//========================================================================================

#ifndef __UtxLineFitter_h__
#define __UtxLineFitter_h__

#include "IParagraphComposer.h"

/** Makes a wax line's glyph runs from its tiles and their text spans, which
	is all InDesign keeps of a composed line. This is the only place glyph
	positions are worked out, so a line looks the same when it is first
	composed and when it is rebuilt, for example after a document is opened.

	@see UtxLineBreaker
*/
class UtxLineFitter
{
public:
	/** Makes the runs for helper->GetWaxLine().
		@param helper IN provides the wax line and the text.
		@return kTrue if the runs were made.
	*/
	bool16 RebuildLineToFit(IParagraphComposer::RebuildHelper* helper);
};

/** Logs a wax line's runs: each one's class, position, width, characters
	and glyphs, how its characters map to its glyphs, and its World-Ready
	data (IWaxGlyphsME). The probe's log of the Adobe composers' runs, and,
	with Untext-verbose, of Untext's own in a paragraph with right-to-left
	text, to compare them (tests S1, S2 in plan-scripts.md). */
void UtxLogWaxRuns(const IWaxLine* waxLine);

#endif // __UtxLineFitter_h__
// End, UtxLineFitter.h.
