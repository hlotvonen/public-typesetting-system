//========================================================================================
//
//  Unicode tests: script runs, bidi levels, Arabic joining and kashida
//  points, as the demo's scripts, bidi and arabic tests. Run with
//  indesign/tests/run.sh.
//
//========================================================================================

#include "UtxArabic.h"
#include "UtxTest.h"
#include "UtxUnicode.h"

using namespace UtxTest;

namespace
{
	/** "script text" for each run, as scripts.test.mjs's runs(). */
	std::vector<std::u16string> Runs(const std::u16string& text)
	{
		std::vector<std::u16string> out;
		for (const UtxScriptRun& run : UtxScriptRuns(text))
		{
			out.push_back(std::u16string(run.script.begin(), run.script.end()) + u" " + text.substr(run.start, run.end - run.start));
		}
		return out;
	}

	/** Each kashida point's letter and priority, as arabic.test.mjs's points(). */
	std::vector<std::pair<char16_t, int>> Points(const std::u16string& text)
	{
		std::vector<std::pair<char16_t, int>> out;
		for (const UtxKashidaPoint& point : UtxKashidaPoints(text))
		{
			out.push_back({text[point.charIndex], point.priority});
		}
		return out;
	}

	std::string Levels(const std::u16string& text, UtxDirection direction, int* level = nullptr)
	{
		UtxBidiLevels levels;
		if (!UtxResolveLevels(text, direction, levels))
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
		Ok(UtxIsLetterOrNumber(U'a') && UtxIsLetterOrNumber(U'\u00e9') && UtxIsLetterOrNumber(U'\u0628'), "letters");
		Ok(UtxIsLetterOrNumber(U'7') && UtxIsLetterOrNumber(U'\u0663') && UtxIsLetterOrNumber(U'\u00bd'), "numbers");
		Ok(!UtxIsLetterOrNumber(U'-') && !UtxIsLetterOrNumber(U' ') && !UtxIsLetterOrNumber(U'\u2014') &&
		   !UtxIsLetterOrNumber(U'\u0301'), "not dashes, spaces or marks");
	});

	Test("a character's own script; none for spaces, punctuation, digits and marks", []
	{
		Ok(UtxScriptOf(U'a') == "Latn", "a");
		Ok(UtxScriptOf(U'ب') == "Arab", "beh");
		Ok(UtxScriptOf(U'א') == "Hebr", "alef");
		Ok(UtxScriptOf(U'Ω') == "Grek", "omega");
		Ok(UtxScriptOf(U'क') == "Deva", "ka");
		for (char32_t character : {U' ', U'.', U'1', U'،', U'ّ', U'￼'})
		{
			Ok(UtxScriptOf(character).empty(), "neutral " + std::to_string(character));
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
		const std::vector<UtxScriptRun> runs = UtxScriptRuns(u"a𝐀ب");
		Ok(runs.size() == 2 && runs[0].start == 0 && runs[0].end == 3 && runs[1].start == 3 && runs[1].end == 4, "runs");
	});

	Test("right-to-left and joining scripts", []
	{
		Ok(UtxIsRtlScript("Arab") && UtxIsRtlScript("Hebr") && !UtxIsRtlScript("Latn"), "rtl");
		Ok(UtxIsJoiningScript("Arab") && !UtxIsJoiningScript("Hebr") && !UtxIsJoiningScript("Latn"), "joining");
	});

	Test("bidi levels: digits in Arabic, Arabic in English, the paragraph's own level", []
	{
		int level = -1;
		Ok(Levels(u"عام 2026", kUtxRightToLeft, &level) == "11112222" && level == 1, "digits: " + Levels(u"عام 2026", kUtxRightToLeft));
		Ok(Levels(u"say سلام now", kUtxLeftToRight, &level) == "000011110000" && level == 0, "Arabic in English");
		Ok(Levels(u"  «سلام» hello", kUtxAutoDirection, &level).substr(0, 2) == "11" && level == 1, "auto: the first strong is Arabic");
		Ok(Levels(u"123", kUtxAutoDirection, &level) == "000" && level == 0, "auto with no strong character");
		Ok(UtxIsBidiTrailing(U' ') && UtxIsBidiTrailing(U'⁧') && !UtxIsBidiTrailing(U'a') && !UtxIsBidiTrailing(U'.'), "L1's characters");
	});

	Test("joining types and groups, from Unicode's ArabicShaping.txt", []
	{
		std::string types;
		for (char32_t character : {U'ب', U'ا', U'ـ', U'ء', U'ّ', U'‍', U' ', U'a'})
		{
			types += UtxJoiningType(character);
		}
		Ok(types == "DRCUTTUU", "types " + types);
		Ok(UtxJoiningGroupOf(U'س') == kUtxGroupSeen && UtxJoiningGroupOf(U'ش') == kUtxGroupSeen && UtxJoiningGroupOf(U'ى') == kUtxGroupYeh &&
		   UtxJoiningGroupOf(U'ة') == kUtxGroupTehMarbuta && UtxJoiningGroupOf(U'ک') == kUtxGroupGaf, "groups");
		Ok(UtxJoiningGroupOf(U'ء') == kUtxGroupNone, "hamza has none");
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
		const std::vector<UtxKashidaPoint> points = UtxKashidaPoints(u"لمّا");
		Ok(points.size() == 1 && points[0].charIndex == 3 && points[0].priority == 3, "after the shadda, before alef");
		Ok(points[0].start == 0 && points[0].end == 4, "its word");
	});

	Test("kashida points: a join the font doesn't allow gives way to the word's next best", []
	{
		// محمد: best before the final dal (2), then the last of the others (6).
		const std::u16string text = u"\u0645\u062d\u0645\u062f \u0645\u062d\u0645\u062f";
		const std::vector<UtxKashidaPoint> all = UtxKashidaPoints(text);
		Ok(all.size() == 2 && all[0].charIndex == 3 && all[1].charIndex == 8, "before each dal");
		const std::vector<UtxKashidaPoint> next = UtxKashidaPoints(text, [](int c) { return c != 3; });
		Ok(next.size() == 2 && next[0].charIndex == 2 && next[0].priority == 6 && next[1].charIndex == 8, "the first word's next best");
		const std::vector<UtxKashidaPoint> none = UtxKashidaPoints(text, [](int) { return false; });
		Ok(none.empty(), "none allowed");
		const std::vector<UtxKashidaWord> words = UtxKashidaWords(text);
		Ok(words.size() == 2 && words[0].start == 0 && words[0].end == 4 && words[1].start == 5 && words[1].end == 9, "words");
		Ok(words[0].joins.size() == 3 && words[0].joins[0].charIndex == 3 && words[0].joins[1].charIndex == 2 && words[0].joins[2].charIndex == 1,
		   "best first, the last of equals first");
	});

	return Finish();
}

// End, UtxUnicodeTest.cpp.
