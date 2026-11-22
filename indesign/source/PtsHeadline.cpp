//========================================================================================
//
//  Devanagari's headline from the fonts' outlines: see PtsHeadline.h.
//
//========================================================================================

#include "PtsHeadline.h"

#include <algorithm>
#include <cmath>
#include <limits>

void PtsOutlineBuilder::MoveTo(double x, double y)
{
	this->Close();
	fX = fStartX = x;
	fY = fStartY = y;
	fOpen = true;
}

void PtsOutlineBuilder::LineTo(double x, double y)
{
	fEdges.push_back({fX, fY, x, y});
	fX = x;
	fY = y;
}

void PtsOutlineBuilder::CurveTo(double x1, double y1, double x2, double y2, double x3, double y3)
{
	const double x0 = fX;
	const double y0 = fY;
	for (int n = 1; n <= 8; n++)
	{
		const double t = n / 8.0;
		const double u = 1.0 - t;
		this->LineTo(u * u * u * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * x3,
					 u * u * u * y0 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y3);
	}
}

void PtsOutlineBuilder::Close()
{
	if (fOpen && (fX != fStartX || fY != fStartY))
	{
		this->LineTo(fStartX, fStartY);
	}
	fOpen = false;
}

std::vector<std::array<double, 4>> PtsOutlineBuilder::Edges()
{
	this->Close();
	return fEdges;
}

std::vector<std::pair<double, double>> PtsInkAlong(const std::vector<std::array<double, 4>>& edges, double y)
{
	std::vector<std::pair<double, int>> crossings;
	for (const std::array<double, 4>& e : edges)
	{
		if ((e[1] <= y) == (e[3] <= y))
		{
			continue;
		}
		crossings.push_back({e[0] + (y - e[1]) / (e[3] - e[1]) * (e[2] - e[0]), e[3] > e[1] ? 1 : -1});
	}
	std::sort(crossings.begin(), crossings.end(),
			  [](const std::pair<double, int>& a, const std::pair<double, int>& b) { return a.first < b.first; });
	std::vector<std::pair<double, double>> ink;
	int winding = 0;
	double from = 0.0;
	for (const std::pair<double, int>& crossing : crossings)
	{
		const int was = winding;
		winding += crossing.second;
		if (was == 0 && winding != 0)
		{
			from = crossing.first;
		}
		else if (was != 0 && winding == 0)
		{
			ink.push_back({from, crossing.first});
		}
	}
	return ink;
}

void PtsFlipOutline(PtsOutline& outline)
{
	for (std::array<double, 4>& e : outline.edges)
	{
		e[1] = -e[1];
		e[3] = -e[3];
	}
}

std::u32string PtsHeadlineLetters(const std::string& script)
{
	if (script == "Deva")
	{
		return U"कनमत"; // क न म त
	}
	if (script == "Beng")
	{
		return U"কনমত"; // ক ন ম ত
	}
	if (script == "Guru")
	{
		return U"ਕਨਰਤ"; // ਕ ਨ ਰ ਤ
	}
	return U"";
}

PtsHeadlineBand PtsMeasureHeadline(const std::vector<PtsOutline>& letters, double top, double step)
{
	PtsHeadlineBand band;
	if (letters.empty() || !(step > 0.0))
	{
		return band;
	}
	const double near = kPtsHeadlineEdge;
	auto across = [near](const PtsOutline& letter, double y)
	{
		for (const std::pair<double, double>& ink : PtsInkAlong(letter.edges, y))
		{
			if (ink.first <= near && ink.second >= letter.advance - near)
			{
				return true;
			}
		}
		return false;
	};
	const int steps = static_cast<int>(std::ceil(top / step));
	for (int n = steps; n >= 0; n--)
	{
		const double y = n * step;
		const bool all = std::all_of(letters.begin(), letters.end(), [&](const PtsOutline& letter) { return across(letter, y); });
		if (all)
		{
			if (!band.found)
			{
				band.top = y;
				band.found = true;
			}
			band.bottom = y;
		}
		else if (band.found)
		{
			break;
		}
	}
	return band;
}

PtsHeadlineEdges PtsHeadlineEdgesOf(const PtsOutline& glyph, const PtsHeadlineBand& band)
{
	PtsHeadlineEdges edges;
	if (!band.found)
	{
		return edges;
	}
	const double near = kPtsHeadlineEdge;
	for (const std::pair<double, double>& ink : PtsInkAlong(glyph.edges, (band.bottom + band.top) / 2.0))
	{
		edges.left = edges.left || (ink.first <= near && ink.second > near);
		edges.right = edges.right || (ink.first < glyph.advance - near && ink.second >= glyph.advance - near);
	}
	return edges;
}

std::vector<std::pair<double, double>> PtsHeadlineHoles(std::vector<PtsDrawnGlyph> glyphs, double minimum, double maximum)
{
	std::stable_sort(glyphs.begin(), glyphs.end(), [](const PtsDrawnGlyph& a, const PtsDrawnGlyph& b) { return a.x < b.x; });
	std::vector<std::pair<double, double>> holes;
	double reach = -std::numeric_limits<double>::infinity();
	bool headline = false; // at reach
	for (const PtsDrawnGlyph& glyph : glyphs)
	{
		const double end = glyph.x + glyph.advance;
		if (glyph.space)
		{
			reach = std::max(reach, end);
			headline = false;
			continue;
		}
		if (!(glyph.advance > 0.0))
		{
			continue;
		}
		const double hole = glyph.x - reach;
		if (headline && glyph.edges.left && hole > minimum && hole <= maximum)
		{
			holes.push_back({reach, glyph.x});
		}
		if (end > reach)
		{
			reach = end;
			headline = glyph.edges.right;
		}
		else if (end == reach)
		{
			headline = headline || glyph.edges.right;
		}
	}
	return holes;
}

// End, PtsHeadline.cpp.
