//========================================================================================
//
//  Headline tests: outlines, ink along a line, a headline's band and the
//  glyphs' edges on it, and the holes a stretched line leaves, on letters
//  drawn here. Run with indesign/tests/run.sh.
//
//========================================================================================

#include "PtsHeadline.h"
#include "PtsTest.h"

using namespace PtsTest;

namespace
{
	/** A rectangle, counterclockwise (y up). */
	void Rectangle(PtsOutlineBuilder& builder, double x0, double y0, double x1, double y1)
	{
		builder.MoveTo(x0, y0);
		builder.LineTo(x1, y0);
		builder.LineTo(x1, y1);
		builder.LineTo(x0, y1);
		builder.Close();
	}

	/** A letter as क is drawn, roughly: a stem under a headline from
		headlineFrom to headlineTo, at 0.55–0.62 em. */
	PtsOutline Letter(double advance, double headlineFrom, double headlineTo)
	{
		PtsOutlineBuilder builder;
		Rectangle(builder, advance * 0.6, 0.0, advance * 0.75, 0.6);
		Rectangle(builder, headlineFrom, 0.55, headlineTo, 0.62);
		PtsOutline outline;
		outline.edges = builder.Edges();
		outline.advance = advance;
		return outline;
	}

	PtsDrawnGlyph Drawn(double x, double advance, bool left, bool right, bool space = false)
	{
		PtsDrawnGlyph glyph;
		glyph.x = x;
		glyph.advance = advance;
		glyph.edges.left = left;
		glyph.edges.right = right;
		glyph.space = space;
		return glyph;
	}
}

int main()
{
	Test("an outline's contours closed, its curves cut into eight", []
	{
		PtsOutlineBuilder builder;
		builder.MoveTo(0, 0);
		builder.LineTo(1, 0);
		builder.LineTo(1, 1);
		builder.MoveTo(2, 0); // closes the first
		builder.CurveTo(2, 1, 3, 1, 3, 0);
		const std::vector<std::array<double, 4>> edges = builder.Edges();
		Ok(edges.size() == 3 + 8 + 1, "3 + 8 + 1 edges, " + std::to_string(edges.size()));
		Near(edges[2][2], 0.0, "back to the start");
		Near(edges[2][3], 0.0);
		Near(edges[6][2], 2.5, "the curve's middle");
		Near(edges[6][3], 0.75);
	});

	Test("ink along a line, by the nonzero rule: overlapping contours one interval", []
	{
		const PtsOutline letter = Letter(0.5, -0.02, 0.52);
		const std::vector<std::pair<double, double>> headline = PtsInkAlong(letter.edges, 0.58);
		Ok(headline.size() == 1, "one interval on the headline");
		Near(headline[0].first, -0.02);
		Near(headline[0].second, 0.52);
		const std::vector<std::pair<double, double>> stem = PtsInkAlong(letter.edges, 0.3);
		Ok(stem.size() == 1, "the stem");
		Near(stem[0].first, 0.3);
		Near(stem[0].second, 0.375);
		Ok(PtsInkAlong(letter.edges, 0.7).empty(), "none above");
	});

	Test("the band: where every letter is ink from edge to edge", []
	{
		std::vector<PtsOutline> letters = {Letter(0.5, -0.02, 0.52), Letter(0.6, 0.0, 0.6), Letter(0.45, 0.01, 0.44)};
		const PtsHeadlineBand band = PtsMeasureHeadline(letters, 0.9);
		Ok(band.found, "found");
		Near(band.bottom, 0.55, "bottom");
		Near(band.top, 0.619, "top");
		// One letter whose headline stops short of its edge: no band.
		letters.push_back(Letter(0.5, 0.1, 0.5));
		Ok(!PtsMeasureHeadline(letters, 0.9).found, "not with a letter open at its edge");
		Ok(!PtsMeasureHeadline({}, 0.9).found, "not with no letters");
	});

	Test("a glyph's edges on the band; ध open on the left; none without a band", []
	{
		const PtsHeadlineBand band = PtsMeasureHeadline({Letter(0.5, 0.0, 0.5)}, 0.9);
		const PtsHeadlineEdges ka = PtsHeadlineEdgesOf(Letter(0.5, -0.02, 0.52), band);
		Ok(ka.left && ka.right, "both");
		const PtsHeadlineEdges dha = PtsHeadlineEdgesOf(Letter(0.5, 0.2, 0.5), band);
		Ok(!dha.left && dha.right, "right only");
		const PtsHeadlineEdges none = PtsHeadlineEdgesOf(Letter(0.5, 0.0, 0.5), PtsHeadlineBand());
		Ok(!none.left && !none.right, "neither");
		PtsOutline flipped = Letter(0.5, 0.0, 0.5);
		PtsFlipOutline(flipped);
		Ok(PtsInkAlong(flipped.edges, -0.58).size() == 1 && PtsInkAlong(flipped.edges, 0.58).empty(), "flipped");
	});

	Test("the script's plainest letters", []
	{
		Ok(PtsHeadlineLetters("Deva") == U"कनमत", "Devanagari");
		Ok(PtsHeadlineLetters("Guru").size() == 4 && PtsHeadlineLetters("Latn").empty(), "Gurmukhi; none for Latin");
	});

	Test("holes: between headlines, not across a word space, a mark or an open edge", []
	{
		const std::vector<std::pair<double, double>> holes = PtsHeadlineHoles(
			{
				Drawn(0.6, 0.5, true, true),		// after a hole
				Drawn(0.0, 0.5, true, true),		// first, though given second
				Drawn(0.45, 0.0, true, true),		// a mark: passed over
				Drawn(1.1, 0.25, false, false, true), // a word space
				Drawn(1.5, 0.5, true, true),		// after it: no hole
				Drawn(2.1, 0.5, false, true),		// ध, open on the left
				Drawn(2.7, 0.5, true, true),		// after ध: a hole
				Drawn(6.0, 0.5, true, true),		// too far
				Drawn(6.5005, 0.5, true, true),	// too near
			},
			0.001, 2.0);
		Ok(holes.size() == 2, "two holes, " + std::to_string(holes.size()));
		Near(holes[0].first, 0.5);
		Near(holes[0].second, 0.6);
		Near(holes[1].first, 2.6);
		Near(holes[1].second, 2.7);
	});

	Test("holes: a glyph inside another's extent leaves none; the farthest edge counts", []
	{
		const std::vector<std::pair<double, double>> holes = PtsHeadlineHoles(
			{
				Drawn(0.0, 0.6, true, false),
				Drawn(0.1, 0.3, true, true),	// inside: its right edge isn't the reach
				Drawn(0.7, 0.5, true, true),
			},
			0.001, 2.0);
		Ok(holes.empty(), "none: the reach has no headline");
	});

	return Finish();
}

// End, PtsHeadlineTest.cpp.
