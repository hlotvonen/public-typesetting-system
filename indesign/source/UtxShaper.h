//========================================================================================
//
//  Shaping with HarfBuzz, InDesign's own, for text in scripts that need it.
//
//========================================================================================

#ifndef __UtxShaper_h__
#define __UtxShaper_h__

#include <cstdint>
#include <string>
#include <vector>

/*	Plain C++ with no InDesign types, so it is tested outside InDesign
	(tests/UtxShaperTest.cpp). HarfBuzz is the one in InDesign's World-Ready
	framework (WRServices), which exports its API (plan-scripts.md, P.1). Its
	functions are looked up when first needed, not linked, so the plug-in
	still loads if a later InDesign stops exporting them: UtxShape then
	says it can't, and the text is set as before (IFontInstance::ApplyFeatures).
*/

/** A glyph HarfBuzz gave: its id in the font, the UTF-16 index of the
	first character of its cluster in the text given, and its advance and
	offsets in points, y up. In the order HarfBuzz gives them: left to
	right, so a right-to-left run's last character's glyphs first. */
struct UtxShapedGlyph
{
	uint32_t glyph = 0;
	int cluster = 0;
	double advance = 0.0;
	double dx = 0.0;
	double dy = 0.0;
};

/** What to shape and how. */
struct UtxShapeRequest
{
	/** The font's file, and in a collection the PostScript name of the face
		in it; with no name, the file's first face. */
	std::string fontPath;
	std::string postScriptName;
	/** A variable font's design coordinates, in its axes' order; empty for its default. */
	std::vector<float> axes;
	/** Points per em across, with horizontal scaling; and up. */
	double xSize = 0.0;
	double ySize = 0.0;
	/** The text the run is in, for context: the paragraph's, as UTF-16; and
		the run in it, from start to end. */
	const std::u16string* text = nullptr;
	int start = 0;
	int end = 0;
	bool rtl = false;
	/** ISO 15924 ("Arab"); empty to let HarfBuzz guess. */
	std::string script;
	/** An OpenType language tag ("ARA "); empty for the script's default. */
	std::string language;
	/** HarfBuzz feature strings, such as "liga=0". */
	std::vector<std::string> features;
};

/** @return true if InDesign's HarfBuzz is there to shape with. */
bool UtxCanShape();

/** Shapes request.text from start to end with HarfBuzz, each character in a
	cluster of its own unless it joins a ligature (monotone characters).
	@param out OUT the glyphs, left to right.
	@return false if HarfBuzz or the font's face couldn't be had; out is then empty.
*/
bool UtxShape(const UtxShapeRequest& request, std::vector<UtxShapedGlyph>& out);

/** @return the PostScript name of each face in a font file, in order; empty
	if it can't be read. For a collection's face index. */
std::vector<std::string> UtxFacePostScriptNames(const std::string& fontPath);

#endif // __UtxShaper_h__

// End, UtxShaper.h.
