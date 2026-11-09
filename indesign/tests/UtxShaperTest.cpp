//========================================================================================
//
//  Shaper tests: Arabic shaped with InDesign's HarfBuzz, outside InDesign.
//  Run with indesign/tests/run.sh, which points UTX_HARFBUZZ at InDesign's
//  WRServices; skipped if it isn't there.
//
//========================================================================================

#include "UtxShaper.h"
#include "UtxTest.h"

#include <cstdlib>

using namespace UtxTest;

namespace
{
	std::string Font()
	{
		const char* fonts = std::getenv("UTX_FONTS");
		return std::string(fonts != nullptr ? fonts : "../../fonts") + "/NotoNaskhArabic-wght.ttf";
	}

	std::vector<UtxShapedGlyph> Shape(const std::u16string& text, int start, int end, bool rtl = true)
	{
		UtxShapeRequest request;
		request.fontPath = Font();
		request.xSize = 10.0;
		request.ySize = 10.0;
		request.text = &text;
		request.start = start;
		request.end = end;
		request.rtl = rtl;
		request.script = "Arab";
		std::vector<UtxShapedGlyph> glyphs;
		UtxShape(request, glyphs);
		return glyphs;
	}

	std::vector<int> Clusters(const std::vector<UtxShapedGlyph>& glyphs)
	{
		std::vector<int> clusters;
		for (const UtxShapedGlyph& glyph : glyphs)
		{
			clusters.push_back(glyph.cluster);
		}
		return clusters;
	}
}

int main()
{
	if (!UtxCanShape())
	{
		std::printf("skipped: no HarfBuzz (set UTX_HARFBUZZ to InDesign's WRServices)\n");
		return 0;
	}

	Test("right to left: glyphs left to right, the last character's first", []
	{
		const std::vector<UtxShapedGlyph> glyphs = Shape(u"سلام", 0, 4);
		Ok(Clusters(glyphs) == std::vector<int>({3, 2, 1, 0}), "clusters");
		for (const UtxShapedGlyph& glyph : glyphs)
		{
			Ok(glyph.advance > 0.0 && glyph.advance < 10.0, "advance at 10 pt");
		}
	});

	Test("lam-alef: a ligature on the lam, or a glyph each (Noto Naskh's)", []
	{
		const std::vector<int> clusters = Clusters(Shape(u"لا", 0, 2));
		Ok(clusters == std::vector<int>({0}) || clusters == std::vector<int>({1, 0}), "clusters");
	});

	Test("a mark is a cluster of its own, of no advance; a letter may be two glyphs", []
	{
		// Noto Naskh's beh is a dotless beh and a dot, both in its cluster.
		const std::vector<UtxShapedGlyph> glyphs = Shape(u"بّ", 0, 2);
		Ok(Clusters(glyphs) == std::vector<int>({1, 0, 0}), "clusters");
		Ok(glyphs.size() == 3 && glyphs[0].advance == 0.0 && (glyphs[0].dx != 0.0 || glyphs[0].dy != 0.0), "the shadda");
		Ok(glyphs.size() == 3 && glyphs[1].advance == 0.0 && glyphs[2].advance > 0.0, "the dot, then the beh");
	});

	Test("the text around a run decides its letters' forms", []
	{
		const std::u16string word = u"سلام";
		const std::u16string alone = u"م";
		const std::vector<UtxShapedGlyph> inWord = Shape(word, 2, 3);
		const std::vector<UtxShapedGlyph> byItself = Shape(alone, 0, 1);
		Ok(inWord.size() == 1 && byItself.size() == 1 && inWord[0].glyph != byItself[0].glyph, "medial meem");
		Ok(inWord.size() == 1 && inWord[0].cluster == 2, "clusters index the whole text");
	});

	Test("a collection's faces by PostScript name", []
	{
		const std::vector<std::string> names = UtxFacePostScriptNames("/System/Library/Fonts/GeezaPro.ttc");
		Ok(names.size() >= 2 && names[0] == "GeezaPro", "names: " + (names.empty() ? std::string() : names[0]));
	});

	return Finish();
}

// End, UtxShaperTest.cpp.
