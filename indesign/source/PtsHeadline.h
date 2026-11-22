//========================================================================================
//
//  Devanagari's headline (and Bengali's and Gurmukhi's), from the fonts'
//  outlines: where it is, which glyphs it runs through at their edges, and
//  the holes a stretched line leaves in it. The demo's font.headline and
//  font.headlineEdges (shaper.js), and its insertHeadlines (engine.js).
//
//========================================================================================

#ifndef __PtsHeadline_h__
#define __PtsHeadline_h__

#include <array>
#include <string>
#include <utility>
#include <vector>

/*	Plain C++ with no InDesign types, like PtsEngine, so it is tested outside
	InDesign. PtsFontHeadline.cpp reads the outlines from InDesign's fonts.
	Every length here is in ems, y up from the baseline.
*/

/** A glyph's outline as straight edges {x0, y0, x1, y1}, its curves cut
	into eight each; and its advance. */
struct PtsOutline
{
	std::vector<std::array<double, 4>> edges;
	double advance = 0.0;
};

/** Makes a PtsOutline from a path's moves, lines, curves and closes. */
class PtsOutlineBuilder
{
public:
	void MoveTo(double x, double y);
	void LineTo(double x, double y);
	/** A cubic Bézier from the current point. */
	void CurveTo(double x1, double y1, double x2, double y2, double x3, double y3);
	void Close();
	/** The edges, with the last contour closed. */
	std::vector<std::array<double, 4>> Edges();

private:
	std::vector<std::array<double, 4>> fEdges;
	double fX = 0.0;
	double fY = 0.0;
	double fStartX = 0.0;
	double fStartY = 0.0;
	bool fOpen = false;
};

/** Where an outline's ink is along the horizontal line at y: its intervals
	{from, to}, left to right, by the nonzero rule, as it's filled. */
std::vector<std::pair<double, double>> PtsInkAlong(const std::vector<std::array<double, 4>>& edges, double y);

/** An outline turned over, y to −y: for one read with y down. */
void PtsFlipOutline(PtsOutline& outline);

/** The plainest letters of a script with a headline, which carry it from
	one side to the other (क न म त; Bengali's কনমত; Gurmukhi's ਕਨਰਤ, not ਮ,
	whose headline Noto Serif Gurmukhi breaks over its middle); empty for
	another script. shaper.js's HEADLINE_LETTERS. */
std::u32string PtsHeadlineLetters(const std::string& script);

/** How near a glyph's edge its ink must reach to be at it: a headline
	reaches its edges, or past them (Noto Serif Devanagari's by 0.023 em),
	and a letter open there ends well short. shaper.js's EDGE. */
const double kPtsHeadlineEdge = 0.02;

/** A headline's band: from bottom to top, y up. */
struct PtsHeadlineBand
{
	double bottom = 0.0;
	double top = 0.0;
	bool found = false;
};

/** The band where each letter (PtsHeadlineLetters) is ink from one side of
	its advance to the other, all of them: scanned from top down, a step at
	a time, to the band's top, then on to its bottom. Not found if there are
	no letters or they share no such band. shaper.js's measureHeadline. */
PtsHeadlineBand PtsMeasureHeadline(const std::vector<PtsOutline>& letters, double top, double step = 0.001);

/** Whether a glyph's ink is on the headline at its left and right edges
	(its origin and its advance), so the headline joins the letter before or
	after it: across the band's middle. Both false with no band. ध is open on
	the left. shaper.js's headlineEdges. */
struct PtsHeadlineEdges
{
	bool left = false;
	bool right = false;
};
PtsHeadlineEdges PtsHeadlineEdgesOf(const PtsOutline& glyph, const PtsHeadlineBand& band);

/** A glyph as drawn, for PtsHeadlineHoles: where it starts, its advance,
	whether the headline is at its edges, and whether it's a word space. */
struct PtsDrawnGlyph
{
	double x = 0.0;
	double advance = 0.0;
	PtsHeadlineEdges edges;
	bool space = false;
};

/** The holes in the headline of a line of glyphs, {from, to}, left to right:
	where the ink of glyphs left to right stops short of the next, the one
	with the headline at its right edge, the next at its left, no word space
	between, the hole wider than minimum and no wider than maximum. A glyph
	of no advance (a mark) is passed over. The demo draws a bar across each
	join a line stretched (insertHeadlines); InDesign keeps no such item, so
	the plug-in finds the holes where it draws (PtsFontHeadline.cpp). */
std::vector<std::pair<double, double>> PtsHeadlineHoles(std::vector<PtsDrawnGlyph> glyphs, double minimum, double maximum);

#endif // __PtsHeadline_h__

// End, PtsHeadline.h.
