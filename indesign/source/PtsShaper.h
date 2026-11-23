//========================================================================================
//
//  Shaping with HarfBuzz, InDesign's own, for text in scripts that need it.
//
//========================================================================================

#ifndef __PtsShaper_h__
#define __PtsShaper_h__

#include <cstdint>
#include <string>
#include <vector>

/*	Plain C++ with no InDesign types, so it is tested outside InDesign
	(tests/PtsShaperTest.cpp). HarfBuzz is the one in InDesign's World-Ready
	framework (WRServices), which exports its API (plan-scripts.md, P.1). Its
	functions are looked up when first needed, not linked, so the plug-in
	still loads if a later InDesign stops exporting them: PtsShape then
	says it can't, and the text is set as before (IFontInstance::ApplyFeatures).
*/

/** A glyph HarfBuzz gave: its id in the font, the UTF-16 index of the
	first character of its cluster in the text given, and its advance and
	offsets in points, y up. In the order HarfBuzz gives them: left to
	right, so a right-to-left run's last character's glyphs first. */
struct PtsShapedGlyph
{
	uint32_t glyph = 0;
	int cluster = 0;
	double advance = 0.0;
	double dx = 0.0;
	double dy = 0.0;
};

/** What to shape and how. */
struct PtsShapeRequest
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
bool PtsCanShape();

/** Shapes request.text from start to end with HarfBuzz, each character in a
	cluster of its own unless it joins a ligature (monotone characters).
	@param out OUT the glyphs, left to right.
	@return false if HarfBuzz or the font's face couldn't be had; out is then empty.
*/
bool PtsShape(const PtsShapeRequest& request, std::vector<PtsShapedGlyph>& out);

/** A word shaped as if a tatweel were typed before one of its letters, for
	kashida (plan-scripts.md, C.1): HarfBuzz 2.8, InDesign's, has no
	SAFE_TO_INSERT_TATWEEL, which matched this at every join of the demo's
	Arabic sample in five fonts. */
struct PtsTatweelShape
{
	/** The word's other glyphs are as without it (ids, clusters, vertical
		offsets): a tatweel, so a kashida, may go there. Not inside a
		ligature, a contextual form or cursive attachment that spans the join. */
	bool same = false;
	/** The font has a tatweel, shaped there on its own. */
	bool tatweel = false;
	/** The word's glyphs with it, less the tatweel, left to right, each
		cluster an index in the text given; and how many are left of where
		the tatweel was. */
	std::vector<PtsShapedGlyph> glyphs;
	int split = 0;
	/** The word's advance without the tatweel, and as shaped plainly. */
	double width = 0.0;
	double plainWidth = 0.0;
};

/** Shapes request.text from start to end, a word, with a tatweel typed
	before text[at], and as it is. Remembered, by the font, the request and
	the word. @return false if it couldn't be shaped. */
bool PtsShapeWithTatweel(const PtsShapeRequest& request, int at, PtsTatweelShape& out);

/** Punctuation's aki (JLReq 3.9; plan-scripts.md, R.4): the space beside
	its ink in its advance, before and after it, which the font's halt
	feature takes out. The character shaped on its own with halt in font
	(its file, face, axes, sizes and language; the rest of it unread), and
	shaped as it was in its run: the same glyph, narrower, its ink moved back
	by the aki before it. engine.js's markAki. Remembered, by the font and the
	character.
	@return false if it has none, or it couldn't be shaped; before and after
		are then 0. */
bool PtsAkiOf(const PtsShapeRequest& font, char16_t character, const PtsShapedGlyph& shaped, double& before, double& after);

/** @return the PostScript name of each face in a font file, in order; empty
	if it can't be read. For a collection's face index. */
std::vector<std::string> PtsFacePostScriptNames(const std::string& fontPath);

#endif // __PtsShaper_h__

// End, PtsShaper.h.
