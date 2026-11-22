//========================================================================================
//
//  Devanagari's headline in InDesign's fonts, and the adornment that draws
//  it across the joins a line stretched: see PtsFontHeadline.h.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

// Interface includes:
#include "IFontInstance.h"
#include "IFontMgr.h"
#include "IGraphicsPort.h"
#include "IPMFont.h"
#include "IRenderingObject.h"
#include "ITextAdornment.h"
#include "IWaxGlyphs.h"
#include "IWaxGlyphsME.h"
#include "IWaxLine.h"
#include "IWaxRenderData.h"
#include "IWaxRun.h"

// General includes:
#include "CPMUnknown.h"
#include "GraphicsData.h"
#include "IOutlineInfo.h"

// Project includes:
#include "PtsFontHeadline.h"
#include "PtsID.h"
#include "PtsLog.h"

namespace
{
	/** A font's headlines, by script, and its glyphs' outlines, advances and
		edges, all in ems, y up. */
	struct FontHeadline
	{
		std::map<std::string, PtsHeadlineBand> bands;
		std::map<Text::GlyphID, PtsOutline> outlines;
		std::map<std::pair<std::string, Text::GlyphID>, PtsGlyphHeadline> glyphs;
		/** Whether the font's outlines come y down: 0 not known yet, read from
			the first letters with a headline. */
		int yDown = 0;
	};

	/** By PostScript name and axis values. Drawing can be on another thread
		(a PDF exported in the background), so the cache is locked. */
	std::mutex gMutex;
	std::map<std::string, FontHeadline> gFonts;

	std::string KeyOf(const IPMFont* font, const Fixed* axes, int32 axisCount)
	{
		std::string key = font->GetPostScriptName();
		for (int32 a = 0; axes != nil && a < axisCount; a++)
		{
			key += "|" + std::to_string(axes[a]);
		}
		return key;
	}

	/** Collects a glyph's outline from InDesign, back from the instance's
		size and scale to ems through its matrix's inverse. */
	class OutlineCollector : public IOutlineInfo
	{
	public:
		OutlineCollector(const PMMatrix& matrix)
		{
			const double a = ::ToDouble(matrix[0]);
			const double b = ::ToDouble(matrix[1]);
			const double c = ::ToDouble(matrix[2]);
			const double d = ::ToDouble(matrix[3]);
			const double det = a * d - b * c;
			fValid = det != 0.0;
			if (fValid)
			{
				fInverse[0] = d / det;
				fInverse[1] = -b / det;
				fInverse[2] = -c / det;
				fInverse[3] = a / det;
			}
		}

		bool IsValid() const { return fValid; }
		PtsOutlineBuilder& Builder() { return fBuilder; }

		virtual void BeginPath() {}
		virtual void EndPath() {}
		virtual void moveto(const PMReal& x, const PMReal& y) { fBuilder.MoveTo(X(x, y), Y(x, y)); }
		virtual void lineto(const PMReal& x, const PMReal& y) { fBuilder.LineTo(X(x, y), Y(x, y)); }
		virtual void curveto(const PMReal& x1, const PMReal& y1, const PMReal& x2, const PMReal& y2, const PMReal& x3, const PMReal& y3)
		{
			fBuilder.CurveTo(X(x1, y1), Y(x1, y1), X(x2, y2), Y(x2, y2), X(x3, y3), Y(x3, y3));
		}
		virtual void closepath() { fBuilder.Close(); }

	private:
		double X(const PMReal& x, const PMReal& y) const { return fInverse[0] * ::ToDouble(x) + fInverse[2] * ::ToDouble(y); }
		double Y(const PMReal& x, const PMReal& y) const { return fInverse[1] * ::ToDouble(x) + fInverse[3] * ::ToDouble(y); }

		PtsOutlineBuilder fBuilder;
		double fInverse[4] = {1.0, 0.0, 0.0, 1.0};
		bool fValid = false;
	};

	/** A glyph's advance in ems: its width at the instance's size and scale. */
	double AdvanceOf(IFontInstance* instance, Text::GlyphID glyph)
	{
		const double a = ::ToDouble(instance->GetPMMatrix()[0]);
		return a != 0.0 ? ::ToDouble(instance->GetGlyphWidth(glyph)) / a : 0.0;
	}

	/** A glyph's outline, read once; turned over if the font's are y down. */
	const PtsOutline& OutlineOf(FontHeadline& font, IFontInstance* instance, Text::GlyphID glyph)
	{
		std::map<Text::GlyphID, PtsOutline>::iterator found = font.outlines.find(glyph);
		if (found != font.outlines.end())
		{
			return found->second;
		}
		PtsOutline outline;
		OutlineCollector collector(instance->GetPMMatrix());
		if (collector.IsValid())
		{
			instance->GetOutlineInfo(&collector, glyph, 0.0, 0.0, IFontInstance::kNormalOutlines);
			outline.edges = collector.Builder().Edges();
		}
		outline.advance = AdvanceOf(instance, glyph);
		if (font.yDown > 0)
		{
			PtsFlipOutline(outline);
		}
		return font.outlines.emplace(glyph, outline).first->second;
	}

	/** The highest and lowest y of an outline's edges. */
	std::pair<double, double> ExtentOf(const PtsOutline& outline)
	{
		double low = 0.0;
		double high = 0.0;
		for (const std::array<double, 4>& e : outline.edges)
		{
			low = std::min({low, e[1], e[3]});
			high = std::max({high, e[1], e[3]});
		}
		return std::make_pair(low, high);
	}

	const PtsHeadlineBand& BandOf(FontHeadline& font, const std::string& name, IFontInstance* instance, const std::string& script)
	{
		std::map<std::string, PtsHeadlineBand>::iterator found = font.bands.find(script);
		if (found != font.bands.end())
		{
			return found->second;
		}
		std::vector<Text::GlyphID> glyphs;
		for (char32_t letter : PtsHeadlineLetters(script))
		{
			const Text::GlyphID glyph = instance->GetGlyphID(UTF32TextChar(static_cast<uint32>(letter)));
			if (glyph != kInvalidGlyphID && glyph != 0 && glyph != instance->GetNotDefinedGlyph())
			{
				glyphs.push_back(glyph);
			}
		}
		std::vector<PtsOutline> letters;
		for (Text::GlyphID glyph : glyphs)
		{
			letters.push_back(OutlineOf(font, instance, glyph));
		}
		if (font.yDown == 0 && !letters.empty())
		{
			// The letters stand on the baseline, under their headline: y up,
			// most of their ink is above 0.
			double sum = 0.0;
			for (const PtsOutline& letter : letters)
			{
				const std::pair<double, double> extent = ExtentOf(letter);
				sum += extent.first + extent.second;
			}
			font.yDown = sum < 0.0 ? 1 : -1;
			if (font.yDown > 0)
			{
				for (std::pair<const Text::GlyphID, PtsOutline>& outline : font.outlines)
				{
					PtsFlipOutline(outline.second);
				}
				for (PtsOutline& letter : letters)
				{
					PtsFlipOutline(letter);
				}
			}
		}
		double top = 0.0;
		for (const PtsOutline& letter : letters)
		{
			top = std::max(top, ExtentOf(letter).second);
		}
		const PtsHeadlineBand band = PtsMeasureHeadline(letters, top);
		if (band.found)
		{
			PtsLog("Headline of %s (%s): %.3f to %.3f em, from %d letters\n", name.c_str(), script.c_str(), band.bottom, band.top,
				   static_cast<int>(letters.size()));
		}
		else if (!letters.empty())
		{
			PtsLog("Headline of %s (%s): none found in %d letters\n", name.c_str(), script.c_str(), static_cast<int>(letters.size()));
		}
		return font.bands.emplace(script, band).first->second;
	}

	PtsGlyphHeadline GlyphOf(FontHeadline& font, const std::string& name, IFontInstance* instance, const std::string& script,
							 Text::GlyphID glyph)
	{
		const std::pair<std::string, Text::GlyphID> key(script, glyph);
		std::map<std::pair<std::string, Text::GlyphID>, PtsGlyphHeadline>::iterator found = font.glyphs.find(key);
		if (found != font.glyphs.end())
		{
			return found->second;
		}
		PtsGlyphHeadline result;
		const PtsHeadlineBand& band = BandOf(font, name, instance, script);
		if (band.found)
		{
			const PtsOutline& outline = OutlineOf(font, instance, glyph);
			result.advance = outline.advance;
			result.edges = PtsHeadlineEdgesOf(outline, band);
		}
		else
		{
			result.advance = AdvanceOf(instance, glyph);
		}
		return font.glyphs.emplace(key, result).first->second;
	}

	/** The scripts with a headline, the order the drawing tries them in. */
	const char* const kHeadlineScripts[] = {"Deva", "Beng", "Guru"};
}

/*
*/
PtsHeadlineBand PtsFontHeadlineBand(const IPMFont* font, const Fixed* axes, int32 axisCount, IFontInstance* instance,
									const std::string& script)
{
	if (font == nil || instance == nil)
	{
		return PtsHeadlineBand();
	}
	const std::string key = KeyOf(font, axes, axisCount);
	std::lock_guard<std::mutex> lock(gMutex);
	return BandOf(gFonts[key], key, instance, script);
}

/*
*/
PtsGlyphHeadline PtsFontGlyphHeadline(const IPMFont* font, const Fixed* axes, int32 axisCount, IFontInstance* instance,
									  const std::string& script, Text::GlyphID glyph)
{
	if (font == nil || instance == nil)
	{
		return PtsGlyphHeadline();
	}
	const std::string key = KeyOf(font, axes, axisCount);
	std::lock_guard<std::mutex> lock(gMutex);
	return GlyphOf(gFonts[key], key, instance, script, glyph);
}

/** Draws Devanagari's headline (Bengali's, Gurmukhi's) across the joins a
	line stretched (the Headline modifier), as the demo's bars
	(insertHeadlines): PtsLineFitter puts it on each run with one. InDesign's
	wax keeps no item for a bar, so it finds them where it draws: the holes
	in the headline between the run's glyphs, as they're drawn
	(PtsHeadlineHoles), at the band's height, in the text's colour.
*/
class PtsHeadlineAdornment : public CPMUnknown<ITextAdornment>
{
public:
	PtsHeadlineAdornment(IPMUnknown* boss) : CPMUnknown<ITextAdornment>(boss)
	{
	}

	/** Nothing: the bars are inside the run's text, under the line's top. */
	virtual void GetInkBounds(PMRect* inkBounds, const PMRect& runInkBounds, IWaxRun* waxRun, IWaxRenderData* renderData,
							  IWaxGlyphs* waxGlyphs, const ITextAdornmentData* data)
	{
	}

	virtual void Draw(GraphicsData* gd, int32 iShapeFlags, IWaxRun* waxRun, IWaxRenderData* renderData, IWaxGlyphs* waxGlyphs,
					  const ITextAdornmentData* data);

	virtual Text::DrawPriority GetDrawPriority() { return kPtsHeadlinePriority; }

	/** Nothing to split: the adornment has no data. */
	virtual ITextAdornmentData* SplitAt(int32 offsetInRun, IWaxRun* waxRun, IWaxRun* newWaxRun, ITextAdornmentData* data)
	{
		return nil;
	}
};

CREATE_PMINTERFACE(PtsHeadlineAdornment, kPtsHeadlineAdornmentImpl)

/*
*/
void PtsHeadlineAdornment::Draw(GraphicsData* gd, int32 iShapeFlags, IWaxRun* waxRun, IWaxRenderData* renderData,
								IWaxGlyphs* waxGlyphs, const ITextAdornmentData* data)
{
	if (gd == nil || waxRun == nil || renderData == nil || waxGlyphs == nil || waxGlyphs->HasPerGlyphMatrix())
	{
		return; // not a run of text, or on a path
	}
	IGraphicsPort* gPort = gd->GetGraphicsPort();
	InterfacePtr<IPMFont> font(renderData->QueryFont());
	InterfacePtr<IFontMgr> fontMgr(GetExecutionContextSession(), UseDefaultIID());
	if (gPort == nil || font == nil || fontMgr == nil)
	{
		return;
	}
	int32 axisCount = 0;
	const Fixed* axes = renderData->GetDesignAxes(&axisCount);
	std::vector<Fixed> designVector;
	for (int32 a = 0; axes != nil && a < axisCount; a++)
	{
		designVector.push_back(axes[a]);
	}
	const PMMatrix& matrix = renderData->GetFontMatrix();
	const PMString name(font->GetPostScriptName().c_str(), PMString::kDontTranslateDuringCall);
	InterfacePtr<IFontInstance> instance(fontMgr->QueryFontInstance(name, matrix, kDontKnowScript, IFontMgr::kWD_LeftToRight,
																	 IFontMgr::kNormal, designVector.empty() ? nil : &designVector[0]));
	if (instance == nil)
	{
		instance.reset(fontMgr->QueryFontInstance(font, matrix));
	}
	if (instance == nil)
	{
		return;
	}
	std::string script;
	PtsHeadlineBand band;
	for (const char* candidate : kHeadlineScripts)
	{
		band = PtsFontHeadlineBand(font, axes, axisCount, instance, candidate);
		if (band.found)
		{
			script = candidate;
			break;
		}
	}
	if (!band.found)
	{
		return;
	}

	// The glyphs where they're drawn: each after the advances before it,
	// moved by its offset and HarfBuzz's (IWaxGlyphsME). A space with a width
	// parts two words; one of none is passed over.
	const double xScale = ::ToDouble(matrix[0]);
	const double yScale = std::abs(::ToDouble(matrix[3]));
	const int32 count = waxGlyphs->GetGlyphCount();
	const Text::GlyphID* ids = waxGlyphs->PeekGlyphArray();
	const float* widths = waxGlyphs->PeekWidthsArray();
	if (count <= 0 || ids == nil || widths == nil || xScale <= 0.0 || yScale <= 0.0)
	{
		return;
	}
	InterfacePtr<IWaxGlyphsME> marks(waxRun, UseDefaultIID());
	const Text::GlyphID space = renderData->GetSpaceGlyphID();
	std::vector<PtsDrawnGlyph> drawn;
	double pen = ::ToDouble(waxRun->GetXPosition());
	for (int32 g = 0; g < count; g++)
	{
		PtsDrawnGlyph glyph;
		glyph.x = pen + waxGlyphs->GetXOffsetAt(g) + (marks != nil ? marks->GetXOffsetAt(g) : 0.0f);
		if (ids[g] == space)
		{
			glyph.advance = widths[g];
			glyph.space = widths[g] > 0.0f;
		}
		else if (ids[g] != kInvalidGlyphID)
		{
			const PtsGlyphHeadline headline = PtsFontGlyphHeadline(font, axes, axisCount, instance, script, ids[g]);
			glyph.advance = headline.advance * xScale;
			glyph.edges = headline.edges;
		}
		drawn.push_back(glyph);
		pen += widths[g];
	}
	// Holes up to 3 ems: the Headline modifier's widest join, 2 ems, and
	// tracking's.
	const std::vector<std::pair<double, double>> holes = PtsHeadlineHoles(drawn, 0.002 * xScale, 3.0 * xScale);
	if (holes.empty())
	{
		return;
	}
	const IWaxLine* waxLine = waxRun->GetWaxLine();
	IDataBase* db = waxLine != nil ? waxLine->GetDataBase() : nil;
	if (db == nil)
	{
		return;
	}
	InterfacePtr<IRenderingObject> colour(db, renderData->GetColorUID(kFalse), UseDefaultIID());
	if (colour == nil)
	{
		return; // no fill: nor has the text
	}
	// Into the letters a little, so no seam shows where they meet.
	const double overlap = 0.005 * xScale;
	const double baseline = ::ToDouble(waxRun->GetYPosition());
	gPort->gsave();
	colour->Install(gPort, renderData, IRenderingObject::kInstallFill);
	gPort->newpath();
	for (const std::pair<double, double>& hole : holes)
	{
		gPort->rectpath(hole.first - overlap, baseline - band.top * yScale, hole.second - hole.first + 2.0 * overlap,
						(band.top - band.bottom) * yScale);
	}
	gPort->fill();
	gPort->grestore();
}

// End, PtsFontHeadline.cpp.
