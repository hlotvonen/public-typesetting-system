//========================================================================================
//
//  Chooses where Untext's lines break and applies them as wax lines.
//
//========================================================================================

#ifndef __UtxLineBreaker_h__
#define __UtxLineBreaker_h__

#include "IParagraphComposer.h"

/** Chooses lines as the engine's single-line or paragraph composer does
	(UtxEngine), asking the tiler for each row's tiles, and applies a wax line
	per row holding its tiles and their text spans. The lines' glyph runs are
	made by UtxLineFitter, when InDesign rebuilds them.

	@see UtxLineFitter
*/
class UtxLineBreaker
{
public:
	/** The single-line composer: composes and applies one line, at
		helper->GetStartingTextIndex(), filling the row's tiles left to right
		with the best line for each.
		@param helper IN provides the text, the tiler and the wax strand.
		@return kTrue if a line was applied.
	*/
	bool16 Recompose(IParagraphComposer::RecomposeHelper* helper);

	/** The paragraph composer: composes and applies all of the paragraph's
		lines, choosing them together (UtxBreakParagraph). Asked to start
		inside the paragraph, it backs up to the paragraph's start and returns
		kFalse, to be called again from there, as the Adobe Paragraph Composer
		does. A paragraph it can't set this way, such as one with a line taller
		than the paragraph's first item, goes to the single-line composer.
		@param helper IN provides the text, the tiler and the wax strand.
		@return kTrue if a line was applied.
	*/
	bool16 RecomposeParagraph(IParagraphComposer::RecomposeHelper* helper);
};

#endif // __UtxLineBreaker_h__
// End, UtxLineBreaker.h.
