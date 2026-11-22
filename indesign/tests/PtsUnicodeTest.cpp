//========================================================================================
//
//  Unicode tests: script runs, bidi levels, Arabic joining and kashida
//  points, as the demo's scripts, bidi and arabic tests. Run with
//  indesign/tests/run.sh.
//
//========================================================================================

#include <algorithm>

#include "PtsArabic.h"
#include "PtsTest.h"
#include "PtsUnicode.h"

using namespace PtsTest;

namespace
{
	/** "script text" for each run, as scripts.test.mjs's runs(). */
	std::vector<std::u16string> Runs(const std::u16string& text)
	{
		std::vector<std::u16string> out;
		for (const PtsScriptRun& run : PtsScriptRuns(text))
		{
			out.push_back(std::u16string(run.script.begin(), run.script.end()) + u" " + text.substr(run.start, run.end - run.start));
		}
		return out;
	}

	/** Each kashida point's letter and priority, as arabic.test.mjs's points(). */
	std::vector<std::pair<char16_t, int>> Points(const std::u16string& text)
	{
		std::vector<std::pair<char16_t, int>> out;
		for (const PtsKashidaPoint& point : PtsKashidaPoints(text))
		{
			out.push_back({text[point.charIndex], point.priority});
		}
		return out;
	}

	std::string Levels(const std::u16string& text, PtsDirection direction, int* level = nullptr)
	{
		PtsBidiLevels levels;
		if (!PtsResolveLevels(text, direction, levels))
		{
			return "failed";
		}
		if (level != nullptr)
		{
			*level = levels.level;
		}
		std::string out;
		for (uint8_t value : levels.levels)
		{
			out += static_cast<char>('0' + value);
		}
		return out;
	}
}

int main()
{
	Test("letters and numbers, which a dash between breaks", []
	{
		Ok(PtsIsLetterOrNumber(U'a') && PtsIsLetterOrNumber(U'\u00e9') && PtsIsLetterOrNumber(U'\u0628'), "letters");
		Ok(PtsIsLetterOrNumber(U'7') && PtsIsLetterOrNumber(U'\u0663') && PtsIsLetterOrNumber(U'\u00bd'), "numbers");
		Ok(!PtsIsLetterOrNumber(U'-') && !PtsIsLetterOrNumber(U' ') && !PtsIsLetterOrNumber(U'\u2014') &&
		   !PtsIsLetterOrNumber(U'\u0301'), "not dashes, spaces or marks");
	});

	Test("All Caps and Lowercase: each letter's own capital or lowercase, one to one", []
	{
		Ok(PtsToUpper(U'a') == U'A' && PtsToUpper(U'\u00e9') == U'\u00c9' && PtsToUpper(U'A') == U'A', "capitals");
		Ok(PtsToUpper(U'\u00df') == U'\u00df' && PtsToUpper(U'1') == U'1', "\u00df and digits stay");
		Ok(PtsToLower(U'A') == U'a' && PtsToLower(U'\u00c9') == U'\u00e9' && PtsToLower(U'a') == U'a', "lowercase");
	});

	Test("a character's own script; none for spaces, punctuation, digits and marks", []
	{
		Ok(PtsScriptOf(U'a') == "Latn", "a");
		Ok(PtsScriptOf(U'ب') == "Arab", "beh");
		Ok(PtsScriptOf(U'א') == "Hebr", "alef");
		Ok(PtsScriptOf(U'Ω') == "Grek", "omega");
		Ok(PtsScriptOf(U'क') == "Deva", "ka");
		for (char32_t character : {U' ', U'.', U'1', U'،', U'ّ', U'￼'})
		{
			Ok(PtsScriptOf(character).empty(), "neutral " + std::to_string(character));
		}
	});

	Test("script runs: text in no script takes the script before it, or at the start the first after it", []
	{
		Ok(Runs(u"Call me, Ishmael.") == std::vector<std::u16string>{u"Latn Call me, Ishmael."}, "Latin");
		Ok(Runs(u"“Call” سلام عليكم، x") == std::vector<std::u16string>{u"Latn “Call” ", u"Arab سلام عليكم، ", u"Latn x"}, "mixed");
		Ok(Runs(u"2026 عام") == std::vector<std::u16string>{u"Arab 2026 عام"}, "digits first");
		Ok(Runs(u"1, 2") == std::vector<std::u16string>{u"Zyyy 1, 2"}, "no script");
		Ok(Runs(u"").empty(), "empty");
	});

	Test("script runs: a mark stays with its letter; a closing bracket takes its opener's script", []
	{
		Ok(Runs(u"لمّا") == std::vector<std::u16string>{u"Arab لمّا"}, "shadda");
		Ok(Runs(u"سلام (Latin) سلام") == std::vector<std::u16string>{u"Arab سلام (", u"Latn Latin", u"Arab ) سلام"}, "Latin in Arabic");
		Ok(Runs(u"a (ب) c") == std::vector<std::u16string>{u"Latn a (", u"Arab ب", u"Latn ) c"}, "Arabic in Latin");
	});

	Test("script runs: indices are UTF-16 units", []
	{
		const std::vector<PtsScriptRun> runs = PtsScriptRuns(u"a𝐀ب");
		Ok(runs.size() == 2 && runs[0].start == 0 && runs[0].end == 3 && runs[1].start == 3 && runs[1].end == 4, "runs");
	});

	Test("joining scripts", []
	{
		Ok(PtsIsJoiningScript("Arab") && !PtsIsJoiningScript("Hebr") && !PtsIsJoiningScript("Latn"), "joining");
	});

	Test("bidi levels: digits in Arabic, Arabic in English, the paragraph's own level", []
	{
		int level = -1;
		Ok(Levels(u"عام 2026", kPtsRightToLeft, &level) == "11112222" && level == 1, "digits: " + Levels(u"عام 2026", kPtsRightToLeft));
		Ok(Levels(u"say سلام now", kPtsLeftToRight, &level) == "000011110000" && level == 0, "Arabic in English");
		Ok(Levels(u"  «سلام» hello", kPtsAutoDirection, &level).substr(0, 2) == "11" && level == 1, "auto: the first strong is Arabic");
		Ok(Levels(u"123", kPtsAutoDirection, &level) == "000" && level == 0, "auto with no strong character");
		Ok(PtsIsBidiTrailing(U' ') && PtsIsBidiTrailing(U'⁧') && !PtsIsBidiTrailing(U'a') && !PtsIsBidiTrailing(U'.'), "L1's characters");
	});

	Test("joining types and groups, from Unicode's ArabicShaping.txt", []
	{
		std::string types;
		for (char32_t character : {U'ب', U'ا', U'ـ', U'ء', U'ّ', U'‍', U' ', U'a'})
		{
			types += PtsJoiningType(character);
		}
		Ok(types == "DRCUTTUU", "types " + types);
		Ok(PtsJoiningGroupOf(U'س') == kPtsGroupSeen && PtsJoiningGroupOf(U'ش') == kPtsGroupSeen && PtsJoiningGroupOf(U'ى') == kPtsGroupYeh &&
		   PtsJoiningGroupOf(U'ة') == kPtsGroupTehMarbuta && PtsJoiningGroupOf(U'ک') == kPtsGroupGaf, "groups");
		Ok(PtsJoiningGroupOf(U'ء') == kPtsGroupNone, "hamza has none");
	});

	Test("kashida points: the best join of each word by priority, the last of equals", []
	{
		typedef std::vector<std::pair<char16_t, int>> P;
		Ok(Points(u"سلام") == P{{u'ل', 1}}, "after seen");
		Ok(Points(u"محمد") == P{{u'د', 2}}, "before final dal");
		Ok(Points(u"كتاب") == P{{u'ا', 3}}, "before final alef");
		Ok(Points(u"بير") == P{{u'ي', 4}}, "before medial beh-like before reh");
		Ok(Points(u"حقوق") == P{{u'و', 5}}, "before final waw");
		Ok(Points(u"بيت") == P{{u'ت', 6}}, "any other join, the last");
		Ok(Points(u"الإنسان والسلام") == P{{u'ا', 1}, {u'ل', 1}}, "after the seen in each");
	});

	Test("kashida points: never inside lam-alef, between letters that don't join, or outside Arabic", []
	{
		Ok(Points(u"لا").empty(), "lam-alef");
		Ok(Points(u"دار").empty(), "dal and reh join nothing after them");
		Ok(Points(u"Call me").empty(), "Latin");
	});

	Test("kashida points: marks stay with their letter, so kashida goes after them", []
	{
		const std::vector<PtsKashidaPoint> points = PtsKashidaPoints(u"لمّا");
		Ok(points.size() == 1 && points[0].charIndex == 3 && points[0].priority == 3, "after the shadda, before alef");
		Ok(points[0].start == 0 && points[0].end == 4, "its word");
	});

	Test("kashida points: a join the font doesn't allow gives way to the word's next best", []
	{
		// محمد: best before the final dal (2), then the last of the others (6).
		const std::u16string text = u"\u0645\u062d\u0645\u062f \u0645\u062d\u0645\u062f";
		const std::vector<PtsKashidaPoint> all = PtsKashidaPoints(text);
		Ok(all.size() == 2 && all[0].charIndex == 3 && all[1].charIndex == 8, "before each dal");
		const std::vector<PtsKashidaPoint> next = PtsKashidaPoints(text, [](int c) { return c != 3; });
		Ok(next.size() == 2 && next[0].charIndex == 2 && next[0].priority == 6 && next[1].charIndex == 8, "the first word's next best");
		const std::vector<PtsKashidaPoint> none = PtsKashidaPoints(text, [](int) { return false; });
		Ok(none.empty(), "none allowed");
		const std::vector<PtsKashidaWord> words = PtsKashidaWords(text);
		Ok(words.size() == 2 && words[0].start == 0 && words[0].end == 4 && words[1].start == 5 && words[1].end == 9, "words");
		Ok(words[0].joins.size() == 3 && words[0].joins[0].charIndex == 3 && words[0].joins[1].charIndex == 2 && words[0].joins[2].charIndex == 1,
		   "best first, the last of equals first");
	});

	Test("shaped with HarfBuzz: Indic, Thai and the others, combining marks, Cyrillic's, Hangul's jamo; not Greek, Cyrillic, Armenian letters or Hangul syllables", []
	{
		for (char32_t character : {U'\u0915', U'\u0E01', U'\u0301', U'\u0483', U'\u2DE0', U'\uA66F', U'\u1100', U'\u11A8', U'\uD7B0'})
		{
			Ok(PtsIsComplex(character), "complex " + std::to_string(character));
		}
		for (char32_t character : {U'a', U'\u03B1', U'\u1F00', U'\u0436', U'\u0561', U'\u10D0', U'\uA640', U'\uD55C', U'\u3131'})
		{
			Ok(!PtsIsComplex(character), "plain " + std::to_string(character));
		}
	});

	Test("word breaks: between the words of Thai, Lao, Khmer and Burmese, as the demo's segmenter", []
	{
		// As linebreak.test.mjs: ภาษา|ไทย|ง่าย|มาก |ภาษา|ไทย, the break after the space not one.
		const std::u16string thai = u"ภาษาไทยง่ายมาก ภาษาไทย";
		const std::vector<int> breaks = PtsWordBreaks(thai, "th");
		Ok(breaks == std::vector<int>({4, 7, 11, 19}), "Thai words");
		for (const std::u16string& text : {std::u16string(u"ພາສາລາວງ່າຍ"), std::u16string(u"ខ្ញុំស្រលាញ់ភាសា"), std::u16string(u"မြန်မာဘာသာစကား")})
		{
			const std::vector<int> found = PtsWordBreaks(text);
			Ok(!found.empty(), "some breaks");
			Ok(std::all_of(found.begin(), found.end(), [&text](int at) { return !PtsIsTransparent(text[at]) && text[at] != 0x17D2 && text[at] != 0x1039; }),
			   "never before a mark");
		}
		Ok(PtsWordBreaks(u"Call me Ishmael. ภาษา").empty(), "none in spaced text, nor where a space is");
		Ok(PtsIsUnspaced(U'\u0E01') && PtsIsUnspaced(U'\u0E34') && !PtsIsUnspaced(U'a') && !PtsIsUnspaced(U'\u0915'), "unspaced scripts");
	});

	Test("syllables: a letter after an unseen virama continues the one before; not after Tamil's", []
	{
		const std::u16string text = u"\u0938\u094D\u0935\u0924"; // स्वत
		Ok(PtsContinuesSyllable(text, 2), "व after स्");
		Ok(!PtsContinuesSyllable(text, 3) && !PtsContinuesSyllable(text, 1) && !PtsContinuesSyllable(text, 0), "not त, not the virama, not the first");
		Ok(PtsContinuesSyllable(u"\u0915\u094D\u200D\u0937", 3), "with a zero width joiner");
		Ok(!PtsContinuesSyllable(u"\u0B95\u0BCD\u0B95", 2), "Tamil's pulli shows");
		Ok(PtsContinuesSyllable(u"\u1780\u17D2\u1780", 2) && PtsContinuesSyllable(u"\u1000\u1039\u1000", 2), "Khmer's and Myanmar's stackers");
		Ok(PtsHasHeadline("Deva") && PtsHasHeadline("Beng") && PtsHasHeadline("Guru") && !PtsHasHeadline("Gujr"), "headline scripts");
	});

	return Finish();
}

// End, PtsUnicodeTest.cpp.
