//========================================================================================
//
//  Devanagari's headline in InDesign's fonts: where it is and which glyphs
//  it runs through at their edges, read from their outlines once per font
//  (PtsHeadline.h does the geometry). And the adornment that draws it
//  across the joins a line stretched (kPtsHeadlineAdornmentBoss).
//
//========================================================================================

#ifndef __PtsFontHeadline_h__
#define __PtsFontHeadline_h__

#include <string>

#include "CTextEnum.h"
#include "TextDrawPriority.h"

#include "PtsHeadline.h"

class IFontInstance;
class IPMFont;

/** A glyph's advance, in ems, and whether the headline is at its edges. */
struct PtsGlyphHeadline
{
	double advance = 0.0;
	PtsHeadlineEdges edges;
};

/** The headline's band in a font for a script (Deva, Beng or Guru), in ems,
	measured once per font and axis values (PtsMeasureHeadline). Not found if
	the font has none of the script's plainest letters, or they share none.
	@param font IN the font.
	@param axes IN its axis values, axisCount of them; nil for none.
	@param instance IN the font at those values, at any size and scale, to
		read outlines from.
*/
PtsHeadlineBand PtsFontHeadlineBand(const IPMFont* font, const Fixed* axes, int32 axisCount, IFontInstance* instance,
									const std::string& script);

/** A glyph's advance and edges on the script's band, cached as the band is. */
PtsGlyphHeadline PtsFontGlyphHeadline(const IPMFont* font, const Fixed* axes, int32 axisCount, IFontInstance* instance,
									  const std::string& script, Text::GlyphID glyph);

/** Where a stretched line's headline is drawn (the adornment's draw
	priority): just after the text, as underlines and strikethroughs are
	drawn beside it. */
#define kPtsHeadlinePriority Text::DrawPriority(Text::kTAPassPriText + 0.51)

#endif // __PtsFontHeadline_h__

// End, PtsFontHeadline.h.
