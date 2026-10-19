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

#endif // __UtxLineFitter_h__
// End, UtxLineFitter.h.
