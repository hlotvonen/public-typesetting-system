//========================================================================================
//
//  Where a line starts in its paragraph, from the lines before it.
//
//========================================================================================

#ifndef __PtsReplay_h__
#define __PtsReplay_h__

#include "IParagraphComposer.h"

#include "PtsText.h"

class IWaxIterator;

/** Where a wax line's first line starts in its paragraph (plan-develop.md
	3.12). Its line index counts the tiles holding text in the paragraph's
	wax lines before it. If a modifier keeps line state (PtsHasLineState),
	those lines are set again in order, each as rebuilding it sets it, for
	the state they leave. Replays are remembered by everything they depend
	on, so rebuilding a paragraph's lines in turn sets each earlier line once.
	@param iterator IN over the story's wax lines; null if there is none.
	@param composeScanner IN the story's scanner.
	@param services IN gives the kerning dictionaries.
	@param paragraphStart IN text index of the paragraph's start.
	@param lineStart IN text index of the wax line's start.
	@param settings IN the paragraph's settings.
	@param at OUT the first line's index and line state.
	@return kFalse if the wax lines before it don't lead to lineStart; at is
		then the paragraph's first line's.
*/
bool16 PtsFindLineStart(const IWaxIterator* iterator, IComposeScanner* composeScanner,
						const PtsTextServices& services, TextIndex paragraphStart, TextIndex lineStart,
						const PtsParagraphSettings& settings, PtsLineStart& at);

/** Sets a paragraph's lines again from its wax lines, each as rebuilding it
	sets it, with the line index and line state the ones before it leave.
	@param lines OUT the lines, in order.
	@return kFalse if its wax lines don't cover the paragraph.
*/
bool16 PtsReplayParagraph(const IWaxIterator* iterator, IComposeScanner* composeScanner,
						  const PtsTextServices& services, TextIndex paragraphStart, TextIndex paragraphEnd,
						  const PtsParagraphSettings& settings, std::vector<PtsEvaluation>& lines);

/** The state the paragraphs before a paragraph leave it, ctx.state: the
	state after the nearest earlier paragraph whose modifiers have
	ParagraphEnd (PtsHasParagraphState), the paragraphs between passing it
	on. Each such paragraph's state after is remembered; those not yet are
	found by setting their lines again (PtsReplayParagraph), from the
	furthest one remembered, or the story's start.
	@param paragraphStart IN text index of the paragraph's start.
	@param frame IN the parcel it is composed in: the earlier paragraphs are
		taken to be in it too, for ctx.frame.
	@return the state; empty at the story's start.
*/
PtsState PtsStateBefore(IComposeScanner* composeScanner, const PtsTextServices& services, TextIndex paragraphStart,
						const PtsFrame& frame);

/** After a paragraph's last line is applied: if its modifiers have
	ParagraphEnd, remembers the state it leaves, and if that changed,
	damages the text up to the end of the next paragraph that reads it, so
	InDesign composes that again, and so on down the story.
	@param helper IN the helper that applied the line, now at the next paragraph.
	@param settings IN the paragraph's settings, with the state it started with.
*/
void PtsParagraphComposed(IParagraphComposer::RecomposeHelper* helper, const PtsTextServices& services,
						  TextIndex paragraphStart, TextIndex paragraphEnd, const PtsParagraphSettings& settings);

/** @return a read-only iterator over the story's wax lines, which the caller
	deletes; null if there is none. For a rebuild, whose helper has none. */
const IWaxIterator* PtsNewWaxIterator(IComposeScanner* composeScanner);

/** Forgets the line starts and paragraph states found: they are kept by
	the modifiers' addresses, which new ones, loaded again, may have. */
void PtsForgetReplays();

#endif // __PtsReplay_h__
// End, PtsReplay.h.
