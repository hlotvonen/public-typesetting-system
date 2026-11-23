//========================================================================================
//
//  Shaper tests: Arabic, Devanagari, Thai and Latin marks shaped with
//  InDesign's HarfBuzz, outside InDesign.
//  Run with indesign/tests/run.sh, which points PTS_HARFBUZZ at InDesign's
//  WRServices; skipped if it isn't there.
//
//========================================================================================

#include "PtsShaper.h"
#include "PtsTest.h"

#include <cstdlib>

using namespace PtsTest;

namespace
{
	std::string Font()
	{
		const char* fonts = std::getenv("PTS_FONTS");
		return std::string(fonts != nullptr ? fonts : "../../fonts") + "/NotoNaskhArabic-wght.ttf";
	}

	std::vector<PtsShapedGlyph> Shape(const std::u16string& text, int start, int end, bool rtl = true)
	{
		PtsShapeRequest request;
		request.fontPath = Font();
		request.xSize = 10.0;
		request.ySize = 10.0;
		request.text = &text;
		request.start = start;
		request.end = end;
		request.rtl = rtl;
		request.script = "Arab";
		std::vector<PtsShapedGlyph> glyphs;
		PtsShape(request, glyphs);
		return glyphs;
	}

	/** Left to right, in another of the repo's fonts. */
	std::vector<PtsShapedGlyph> ShapeIn(const std::string& file, const std::string& script, const std::u16string& text)
	{
		const char* fonts = std::getenv("PTS_FONTS");
		PtsShapeRequest request;
		request.fontPath = std::string(fonts != nullptr ? fonts : "../../fonts") + "/" + file;
		request.xSize = 10.0;
		request.ySize = 10.0;
		request.text = &text;
		request.start = 0;
		request.end = static_cast<int>(text.size());
		request.rtl = false;
		request.script = script;
		std::vector<PtsShapedGlyph> glyphs;
		PtsShape(request, glyphs);
		return glyphs;
	}

	std::vector<int> Clusters(const std::vector<PtsShapedGlyph>& glyphs)
	{
		std::vector<int> clusters;
		for (const PtsShapedGlyph& glyph : glyphs)
		{
			clusters.push_back(glyph.cluster);
		}
		return clusters;
	}
}

int main()
{
	if (!PtsCanShape())
	{
		std::printf("skipped: no HarfBuzz (set PTS_HARFBUZZ to InDesign's WRServices)\n");
		return 0;
	}

	Test("right to left: glyphs left to right, the last character's first", []
	{
		const std::vector<PtsShapedGlyph> glyphs = Shape(u"سلام", 0, 4);
		Ok(Clusters(glyphs) == std::vector<int>({3, 2, 1, 0}), "clusters");
		for (const PtsShapedGlyph& glyph : glyphs)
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
		const std::vector<PtsShapedGlyph> glyphs = Shape(u"بّ", 0, 2);
		Ok(Clusters(glyphs) == std::vector<int>({1, 0, 0}), "clusters");
		Ok(glyphs.size() == 3 && glyphs[0].advance == 0.0 && (glyphs[0].dx != 0.0 || glyphs[0].dy != 0.0), "the shadda");
		Ok(glyphs.size() == 3 && glyphs[1].advance == 0.0 && glyphs[2].advance > 0.0, "the dot, then the beh");
	});

	Test("the text around a run decides its letters' forms", []
	{
		const std::u16string word = u"سلام";
		const std::u16string alone = u"م";
		const std::vector<PtsShapedGlyph> inWord = Shape(word, 2, 3);
		const std::vector<PtsShapedGlyph> byItself = Shape(alone, 0, 1);
		Ok(inWord.size() == 1 && byItself.size() == 1 && inWord[0].glyph != byItself[0].glyph, "medial meem");
		Ok(inWord.size() == 1 && inWord[0].cluster == 2, "clusters index the whole text");
	});

	Test("a collection's faces by PostScript name", []
	{
		const std::vector<std::string> names = PtsFacePostScriptNames("/System/Library/Fonts/GeezaPro.ttc");
		Ok(names.size() >= 2 && names[0] == "GeezaPro", "names: " + (names.empty() ? std::string() : names[0]));
	});

	Test("a tatweel typed at a join: the other glyphs the same, or not inside a ligature; the word's glyphs without it", []
	{
		const auto typed = [](const std::string& font, const std::u16string& text, int at, PtsTatweelShape& out)
		{
			PtsShapeRequest request;
			request.fontPath = font;
			request.xSize = 10.0;
			request.ySize = 10.0;
			request.text = &text;
			request.start = 0;
			request.end = static_cast<int>(text.size());
			request.rtl = true;
			request.script = "Arab";
			return PtsShapeWithTatweel(request, at, out);
		};
		// Noto Naskh's lam-alef is two glyphs in forms for each other; seen
		// and lam join plainly.
		const std::u16string salam = u"\u0633\u0644\u0627\u0645";
		PtsTatweelShape shape;
		Ok(typed(Font(), salam, 1, shape) && shape.same && shape.tatweel, "before lam");
		Near(shape.width, shape.plainWidth, "the same glyphs");
		Ok(typed(Font(), salam, 2, shape) && !shape.same && shape.tatweel, "inside lam-alef");
		// Left to right: meem and alef, then the tatweel's place, then lam and seen.
		Ok(shape.glyphs.size() >= 4 && shape.split >= 2 && shape.split < static_cast<int>(shape.glyphs.size()), "split");
		bool before = true;
		for (int g = 0; g < static_cast<int>(shape.glyphs.size()); g++)
		{
			before = before && (g < shape.split ? shape.glyphs[g].cluster >= 2 : shape.glyphs[g].cluster < 2);
		}
		Ok(before, "the clusters after the join left of it, in the text's indices");
		// Not at the word's edges.
		Ok(!typed(Font(), salam, 0, shape) && !typed(Font(), salam, 4, shape), "edges");

	});

	Test("Devanagari: a vowel sign drawn before its consonant shares its cluster", []
	{
		// कि: the i sign's glyph first, both in the consonant's cluster.
		const std::vector<PtsShapedGlyph> glyphs = ShapeIn("NotoSerifDevanagari-wdth-wght.ttf", "Deva", u"\u0915\u093F");
		Ok(Clusters(glyphs) == std::vector<int>({0, 0}), "one cluster, two glyphs");
	});

	Test("Thai: marks above are clusters of their own, of no advance", []
	{
		// ที่: tho thahan, sara ii, mai ek.
		const std::vector<PtsShapedGlyph> glyphs = ShapeIn("NotoSerifThai-wdth-wght.ttf", "Thai", u"\u0E17\u0E35\u0E48");
		Ok(glyphs.size() == 3 && glyphs[0].advance > 0.0, "the consonant");
		Ok(glyphs.size() == 3 && glyphs[1].advance == 0.0 && glyphs[2].advance == 0.0, "the marks");
	});

	Test("Latin: a combining acute sits on its letter", []
	{
		const std::vector<PtsShapedGlyph> glyphs = ShapeIn("NotoSerif-wdth-wght.ttf", "Latn", u"e\u0301");
		Ok(!glyphs.empty() && glyphs[0].advance > 0.0, "the letter");
		Ok(glyphs.size() == 1 || (glyphs.size() == 2 && glyphs[1].advance == 0.0), "the accent at no advance, or composed");
	});

	Test("aki: the space halt takes out of 「 」 、 。 ・ in Noto Serif JP, beside the ink; none in あ (R.4)", []
	{
		const char* fonts = std::getenv("PTS_FONTS");
		PtsShapeRequest font;
		font.fontPath = std::string(fonts != nullptr ? fonts : "../../fonts") + "/NotoSerifJP-wght.ttf";
		font.xSize = 10.0;
		font.ySize = 10.0;
		// Each shaped in context, with chws, as a run is: 「あ」、あ。あ・あ
		const std::u16string text = u"「あ」、あ。あ・あ";
		std::vector<PtsShapedGlyph> glyphs = ShapeIn("NotoSerifJP-wght.ttf", "Hani", text);
		Ok(glyphs.size() == text.size(), "a glyph each");
		const auto aki = [&](int at, double& before, double& after)
		{
			return PtsAkiOf(font, text[at], glyphs[at], before, after);
		};
		double before = 0.0;
		double after = 0.0;
		Ok(aki(0, before, after), "「");
		Near(before, 5.0, "「 before");
		Near(after, 0.0, "「 after");
		Ok(aki(2, before, after), "」");
		Near(before, 0.0, "」 before");
		Near(after, 5.0, "」 after");
		Ok(aki(5, before, after), "。");
		Near(after, 5.0, "。 after");
		Ok(aki(7, before, after), "・");
		Near(before, 2.5, "・ before");
		Near(after, 2.5, "・ after");
		Ok(!aki(1, before, after) && before == 0.0 && after == 0.0, "none in あ");
		// 」、 with chws: the font takes 」's aki out already, so 」 has none
		// left, as the demo finds (JLReq 3.1.4).
		std::vector<PtsShapedGlyph> spaced;
		PtsShapeRequest chws = font;
		chws.text = &text;
		chws.start = 0;
		chws.end = static_cast<int>(text.size());
		chws.script = "Hani";
		chws.features = {"chws"};
		PtsShape(chws, spaced);
		Ok(spaced.size() == text.size(), "a glyph each, with chws");
		Ok(!PtsAkiOf(font, text[2], spaced[2], before, after), "」 before 、 with chws: none left");
		Ok(PtsAkiOf(font, text[3], spaced[3], before, after) && std::abs(after - 5.0) < 1e-6, "、 keeps its own");
	});

	return Finish();
}

// End, PtsShaperTest.cpp.
