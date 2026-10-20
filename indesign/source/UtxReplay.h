//========================================================================================
//
//  Where a line starts in its paragraph, from the lines before it.
//
//========================================================================================

#ifndef __UtxReplay_h__
#define __UtxReplay_h__

#include "IParagraphComposer.h"

#include "UtxText.h"

class IWaxIterator;

/** Where a wax line's first line starts in its paragraph (plan-develop.md
	3.12). Its line index counts the tiles holding text in the paragraph's
	wax lines before it. If a modifier keeps line state (UtxHasLineState),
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
bool16 UtxFindLineStart(const IWaxIterator* iterator, IComposeScanner* composeScanner,
						const UtxTextServices& services, TextIndex paragraphStart, TextIndex lineStart,
						const UtxParagraphSettings& settings, UtxLineStart& at);

/** Sets a paragraph's lines again from its wax lines, each as rebuilding it
	sets it, with the line index and line state the ones before it leave.
	@param lines OUT the lines, in order.
	@return kFalse if its wax lines don't cover the paragraph.
*/
bool16 UtxReplayParagraph(const IWaxIterator* iterator, IComposeScanner* composeScanner,
						  const UtxTextServices& services, TextIndex paragraphStart, TextIndex paragraphEnd,
						  const UtxParagraphSettings& settings, std::vector<UtxEvaluation>& lines);

/** The state the paragraphs before a paragraph leave it, ctx.state: the
	state after the nearest earlier paragraph whose modifiers have
	ParagraphEnd (UtxHasParagraphState), the paragraphs between passing it
	on. Each such paragraph's state after is remembered; those not yet are
	found by setting their lines again (UtxReplayParagraph), from the
	furthest one remembered, or the story's start.
	@param paragraphStart IN text index of the paragraph's start.
	@param frame IN the parcel it is composed in: the earlier paragraphs are
		taken to be in it too, for ctx.frame.
	@return the state; empty at the story's start.
*/
UtxState UtxStateBefore(IComposeScanner* composeScanner, const UtxTextServices& services, TextIndex paragraphStart,
						const UtxFrame& frame);

/** After a paragraph's last line is applied: if its modifiers have
	ParagraphEnd, remembers the state it leaves, and if that changed,
	damages the text up to the end of the next paragraph that reads it, so
	InDesign composes that again, and so on down the story.
	@param helper IN the helper that applied the line, now at the next paragraph.
	@param settings IN the paragraph's settings, with the state it started with.
*/
void UtxParagraphComposed(IParagraphComposer::RecomposeHelper* helper, const UtxTextServices& services,
						  TextIndex paragraphStart, TextIndex paragraphEnd, const UtxParagraphSettings& settings);

/** @return a read-only iterator over the story's wax lines, which the caller
	deletes; null if there is none. For a rebuild, whose helper has none. */
const IWaxIterator* UtxNewWaxIterator(IComposeScanner* composeScanner);

/** Forgets the line starts and paragraph states found: they are kept by
	the modifiers' addresses, which new ones, loaded again, may have. */
void UtxForgetReplays();

#endif // __UtxReplay_h__
// End, UtxReplay.h.
