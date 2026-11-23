//========================================================================================
//
//  Unicode properties for scripts and directions, from ICU.
//
//========================================================================================

#include "PtsUnicode.h"

#include <algorithm>
#include <map>
#include <set>

#include <unicode/uchar.h>

// ICU's bidi and script functions, from ubidi.h and uscript.h, which the
// macOS SDK leaves out. libicucore exports them unrenamed.
extern "C"
{
	typedef struct UBiDi UBiDi;
	UBiDi* ubidi_open(void);
	void ubidi_close(UBiDi* bidi);
	void ubidi_setPara(UBiDi* bidi, const UChar* text, int32_t length, uint8_t paraLevel, uint8_t* embeddingLevels,
					   UErrorCode* error);
	const uint8_t* ubidi_getLevels(UBiDi* bidi, UErrorCode* error);
	uint8_t ubidi_getParaLevel(const UBiDi* bidi);
	const char* uscript_getShortName(int32_t script);
	UBool uscript_hasScript(UChar32 c, int32_t script);
	// From ubrk.h.
	typedef struct UBreakIterator UBreakIterator;
	UBreakIterator* ubrk_open(int type, const char* locale, const UChar* text, int32_t length, UErrorCode* status);
	void ubrk_close(UBreakIterator* iterator);
	int32_t ubrk_next(UBreakIterator* iterator);
}

namespace
{
	/** ICU's UBIDI_DEFAULT_LTR: the first strong character's direction, else left to right. */
	const uint8_t kDefaultLeftToRight = 0xfe;
	/** ICU's USCRIPT_COMMON, USCRIPT_INHERITED and USCRIPT_UNKNOWN. */
	const int32_t kScriptCommon = 0;
	const int32_t kScriptInherited = 1;
	const int32_t kScriptUnknown = 103;

	/** A character in the Inherited script: a combining mark, which always
		takes the script before it. */
	bool IsInherited(char32_t character)
	{
		return u_getIntPropertyValue(static_cast<UChar32>(character), UCHAR_SCRIPT) == kScriptInherited;
	}

	/** Brackets whose closer takes its opener's script, as scripts.js's. */
	char16_t CloserOf(char16_t opener)
	{
		switch (opener)
		{
		case u'(': return u')';
		case u'[': return u']';
		case u'{': return u'}';
		case u'«': return u'»';
		case u'‹': return u'›';
		case u'“': return u'”';
		case u'‘': return u'’';
		default: return 0;
		}
	}

	bool IsCloser(char16_t character)
	{
		return character == u')' || character == u']' || character == u'}' || character == u'»' ||
			character == u'›' || character == u'”' || character == u'’';
	}
}

bool PtsIsTransparent(char32_t character)
{
	const int8_t type = u_charType(static_cast<UChar32>(character));
	return type == U_NON_SPACING_MARK || type == U_ENCLOSING_MARK || type == U_FORMAT_CHAR;
}

bool PtsIsLetter(char32_t character)
{
	return u_isalpha(static_cast<UChar32>(character)); // general category L
}

char32_t PtsToUpper(char32_t character)
{
	return static_cast<char32_t>(u_toupper(static_cast<UChar32>(character)));
}

char32_t PtsToLower(char32_t character)
{
	return static_cast<char32_t>(u_tolower(static_cast<UChar32>(character)));
}

bool PtsIsLetterOrNumber(char32_t character)
{
	return u_isalpha(static_cast<UChar32>(character)) || (U_GET_GC_MASK(static_cast<UChar32>(character)) & U_GC_N_MASK) != 0;
}

std::string PtsScriptOf(char32_t character)
{
	if (character < 0x80)
	{
		return ((character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z')) ? "Latn" : "";
	}
	const int32_t script = u_getIntPropertyValue(static_cast<UChar32>(character), UCHAR_SCRIPT);
	if (script == kScriptCommon || script == kScriptInherited)
	{
		return "";
	}
	const char* name = script == kScriptUnknown ? nullptr : uscript_getShortName(script);
	return name != nullptr ? name : "Zzzz";
}

bool PtsIsJoiningScript(const std::string& script)
{
	static const std::set<std::string> joining = {"Arab", "Syrc", "Nkoo", "Adlm", "Mand", "Mong", "Rohg"};
	return joining.count(script) > 0;
}

char32_t PtsCodePointAt(const std::u16string& text, size_t index, int* units)
{
	const char16_t unit = text[index];
	if (unit >= 0xd800 && unit < 0xdc00 && index + 1 < text.size() && text[index + 1] >= 0xdc00 && text[index + 1] < 0xe000)
	{
		if (units != nullptr)
		{
			*units = 2;
		}
		return 0x10000 + ((static_cast<char32_t>(unit) - 0xd800) << 10) + (text[index + 1] - 0xdc00);
	}
	if (units != nullptr)
	{
		*units = 1;
	}
	return unit;
}

std::vector<PtsScriptRun> PtsScriptRuns(const std::u16string& text)
{
	// By code point: its index, its own script and the one it resolves to.
	struct Char
	{
		size_t index;
		int units;
		char32_t code;
		std::string resolved;
		bool set;
	};
	std::vector<Char> chars;
	for (size_t i = 0; i < text.size();)
	{
		int units = 1;
		const char32_t code = PtsCodePointAt(text, i, &units);
		chars.push_back(Char{i, units, code, std::string(), false});
		i += units;
	}
	struct Open
	{
		char16_t closer;
		size_t at;
	};
	std::vector<Open> open;
	std::string current;
	bool hasCurrent = false;
	for (size_t k = 0; k < chars.size(); k++)
	{
		const char32_t code = chars[k].code;
		const std::string own = PtsScriptOf(code);
		if (!own.empty())
		{
			current = own;
			hasCurrent = true;
		}
		else if (!IsInherited(code) && code < 0x10000)
		{
			const char16_t unit = static_cast<char16_t>(code);
			if (CloserOf(unit) != 0)
			{
				open.push_back(Open{CloserOf(unit), k});
			}
			else if (IsCloser(unit))
			{
				for (size_t b = open.size(); b-- > 0;)
				{
					if (open[b].closer != unit)
					{
						continue;
					}
					const Char& opener = chars[open[b].at];
					open.resize(b);
					if (opener.set)
					{
						chars[k].resolved = opener.resolved;
						chars[k].set = true;
						current = opener.resolved;
						hasCurrent = true;
					}
					break;
				}
				if (chars[k].set)
				{
					continue;
				}
			}
		}
		chars[k].resolved = current;
		chars[k].set = hasCurrent;
	}
	// Text before the first script takes the first script after it.
	std::string first = "Zyyy";
	for (const Char& c : chars)
	{
		if (c.set)
		{
			first = c.resolved;
			break;
		}
	}
	for (Char& c : chars)
	{
		if (c.set)
		{
			break;
		}
		c.resolved = first;
		c.set = true;
	}
	std::vector<PtsScriptRun> runs;
	for (const Char& c : chars)
	{
		if (!runs.empty() && runs.back().script == c.resolved)
		{
			runs.back().end += c.units;
			continue;
		}
		PtsScriptRun run;
		run.start = static_cast<int>(c.index);
		run.end = static_cast<int>(c.index) + c.units;
		run.script = c.resolved;
		runs.push_back(run);
	}
	return runs;
}

bool PtsResolveLevels(const std::u16string& text, PtsDirection direction, PtsBidiLevels& out)
{
	out.levels.clear();
	out.level = direction == kPtsRightToLeft ? 1 : 0;
	if (text.empty())
	{
		return true;
	}
	UBiDi* bidi = ubidi_open();
	if (bidi == nullptr)
	{
		return false;
	}
	UErrorCode error = U_ZERO_ERROR;
	const uint8_t level = direction == kPtsAutoDirection ? kDefaultLeftToRight : (direction == kPtsRightToLeft ? 1 : 0);
	ubidi_setPara(bidi, reinterpret_cast<const UChar*>(text.data()), static_cast<int32_t>(text.size()), level, nullptr, &error);
	const uint8_t* levels = U_SUCCESS(error) ? ubidi_getLevels(bidi, &error) : nullptr;
	if (U_SUCCESS(error) && levels != nullptr)
	{
		out.levels.assign(levels, levels + text.size());
		out.level = ubidi_getParaLevel(bidi) & 1;
	}
	ubidi_close(bidi);
	return !out.levels.empty();
}

bool PtsIsBidiTrailing(char32_t character)
{
	switch (u_charDirection(static_cast<UChar32>(character)))
	{
	case U_SEGMENT_SEPARATOR:
	case U_WHITE_SPACE_NEUTRAL:
	case U_BLOCK_SEPARATOR:
	case U_LEFT_TO_RIGHT_ISOLATE:
	case U_RIGHT_TO_LEFT_ISOLATE:
	case U_FIRST_STRONG_ISOLATE:
	case U_POP_DIRECTIONAL_ISOLATE:
	case U_BOUNDARY_NEUTRAL:
	case U_LEFT_TO_RIGHT_EMBEDDING:
	case U_RIGHT_TO_LEFT_EMBEDDING:
	case U_LEFT_TO_RIGHT_OVERRIDE:
	case U_RIGHT_TO_LEFT_OVERRIDE:
	case U_POP_DIRECTIONAL_FORMAT:
		return true;
	default:
		return false;
	}
}

bool PtsIsMark(char32_t character)
{
	const int8_t type = u_charType(static_cast<UChar32>(character));
	return type == U_NON_SPACING_MARK || type == U_COMBINING_SPACING_MARK || type == U_ENCLOSING_MARK;
}

bool PtsHasHeadline(const std::string& script)
{
	return script == "Deva" || script == "Beng" || script == "Guru";
}

bool PtsContinuesSyllable(const std::u16string& text, int at)
{
	if (at <= 0 || at >= static_cast<int>(text.size()) || !PtsIsLetter(PtsCodePointAt(text, at)))
	{
		return false;
	}
	const auto isVirama = [](char16_t c)
	{
		return c == 0x094D || c == 0x09CD || c == 0x0A4D || c == 0x0ACD || c == 0x0B4D || c == 0x0C4D || c == 0x0CCD ||
			   c == 0x0D4D || c == 0x1039 || c == 0x17D2;
	};
	int before = at - 1;
	if (text[before] == 0x200D && before > 0)
	{
		before--; // a zero width joiner after the virama
	}
	return isVirama(text[before]);
}

bool PtsIsComplex(char32_t character)
{
	return (character >= 0x0300 && character <= 0x036F) ||	// combining marks
		(character >= 0x0483 && character <= 0x0489) ||		// Cyrillic's combining marks
		(character >= 0x2DE0 && character <= 0x2DFF) ||		// Cyrillic Extended-A, combining letters
		(character >= 0xA66F && character <= 0xA67D) ||		// Cyrillic Extended-B's combining marks
		(character >= 0xA69E && character <= 0xA69F) ||
		(character >= 0x0900 && character <= 0x0DFF) ||		// Devanagari to Sinhala
		(character >= 0x0E00 && character <= 0x0EFF) ||		// Thai, Lao
		(character >= 0x1000 && character <= 0x109F) ||		// Myanmar
		(character >= 0x1100 && character <= 0x11FF) ||		// Hangul's conjoining jamo
		(character >= 0xA960 && character <= 0xA97F) ||		// Hangul Jamo Extended-A
		(character >= 0xD7B0 && character <= 0xD7FF) ||		// Hangul Jamo Extended-B
		(character >= 0x1780 && character <= 0x17FF) ||		// Khmer
		(character >= 0x19E0 && character <= 0x19FF) ||		// Khmer symbols
		(character >= 0x1AB0 && character <= 0x1AFF) ||		// combining marks extended
		(character >= 0x1DC0 && character <= 0x1DFF) ||		// combining marks supplement
		(character >= 0x20D0 && character <= 0x20FF) ||		// combining marks for symbols
		(character >= 0xA8E0 && character <= 0xA8FF) ||		// Devanagari Extended
		(character >= 0xA9E0 && character <= 0xA9FF) ||		// Myanmar Extended-B
		(character >= 0xAA60 && character <= 0xAA7F) ||		// Myanmar Extended-A
		(character >= 0xFE20 && character <= 0xFE2F);		// combining half marks
}

bool PtsIsUnspaced(char32_t character)
{
	if (character < 0x0E00)
	{
		return false; // the scripts before Thai, quickly
	}
	const std::string script = PtsScriptOf(character);
	return script == "Thai" || script == "Laoo" || script == "Khmr" || script == "Mymr";
}

bool PtsIsHan(char32_t character)
{
	return (character >= 0x3400 && character <= 0x4DBF) ||		// Extension A
		(character >= 0x4E00 && character <= 0x9FFF) ||			// the unified ideographs
		(character >= 0xF900 && character <= 0xFAFF) ||			// compatibility ideographs
		(character >= 0x20000 && character <= 0x3134F);			// Extensions B to G
}

bool PtsIsOpening(char32_t character)
{
	const int8_t type = u_charType(static_cast<UChar32>(character));
	return type == U_START_PUNCTUATION || type == U_INITIAL_PUNCTUATION;
}

bool PtsIsClosing(char32_t character)
{
	const int8_t type = u_charType(static_cast<UChar32>(character));
	return type == U_END_PUNCTUATION || type == U_FINAL_PUNCTUATION;
}

PtsCjkClass PtsCjkClassOf(char32_t character)
{
	// ICU's USCRIPT_HAN, USCRIPT_HANGUL, USCRIPT_HIRAGANA and USCRIPT_KATAKANA.
	const int32_t kHan = 17, kHangul = 18, kHiragana = 20, kKatakana = 22;
	const UChar32 c = static_cast<UChar32>(character);
	const int8_t type = u_charType(c);
	const bool letter = type == U_UPPERCASE_LETTER || type == U_LOWERCASE_LETTER || type == U_TITLECASE_LETTER ||
		type == U_MODIFIER_LETTER || type == U_OTHER_LETTER;
	const bool cjk = uscript_hasScript(c, kHan) || uscript_hasScript(c, kHiragana) || uscript_hasScript(c, kKatakana);
	if ((letter || type == U_LETTER_NUMBER) && cjk)
	{
		return kPtsCjkLetter;
	}
	if ((letter || type == U_DECIMAL_DIGIT_NUMBER) && !cjk && !uscript_hasScript(c, kHangul) &&
		!(character >= 0xFF00 && character <= 0xFFEF))
	{
		return kPtsWestern;
	}
	return kPtsNeither;
}

bool PtsIsHangul(char32_t character)
{
	return (character >= 0xAC00 && character <= 0xD7A3) || (character >= 0x1100 && character <= 0x11FF) ||
		(character >= 0x3130 && character <= 0x318F) || (character >= 0xA960 && character <= 0xA97F) ||
		(character >= 0xD7B0 && character <= 0xD7FF) || (character >= 0xFFA0 && character <= 0xFFDC);
}

bool PtsIsCjk(char32_t character)
{
	if (character < 0x2E80)
	{
		return false;
	}
	if (PtsIsHangul(character))
	{
		return false;
	}
	return PtsIsHan(character) ||
		(character >= 0x2E80 && character <= 0x2FDF) ||			// radicals
		(character >= 0x2FF0 && character <= 0x2FFF) ||			// ideographic description
		(character >= 0x3000 && character <= 0x303F) ||			// CJK symbols and punctuation
		(character >= 0x3040 && character <= 0x30FF) ||			// Hiragana, Katakana
		(character >= 0x3100 && character <= 0x312F) ||			// Bopomofo
		(character >= 0x3190 && character <= 0x33FF) ||			// Kanbun to CJK compatibility, enclosed
		(character >= 0xFE30 && character <= 0xFE4F) ||			// CJK compatibility forms
		(character >= 0xFF00 && character <= 0xFFEF);			// halfwidth and fullwidth forms
}

bool PtsInsideBreakAt(char32_t a, char32_t b, bool korean)
{
	const bool startsSyllable = (b >= 0xAC00 && b <= 0xD7A3) || (b >= 0x1100 && b <= 0x115F) ||
		(b >= 0x3130 && b <= 0x318F) || (b >= 0xA960 && b <= 0xA97F);
	if (PtsIsHangul(a))
	{
		return startsSyllable || PtsIsHan(b);
	}
	return PtsIsHan(a) && ((startsSyllable && b >= 0xAC00) || (korean && PtsIsHan(b)));
}

std::vector<int> PtsWordBreaks(const std::u16string& text, const std::string& language, const std::string& strictness)
{
	std::vector<int> breaks;
	const bool cjk = std::any_of(text.begin(), text.end(), [](char16_t c) { return PtsIsCjk(c) || (c >= 0xD840 && c <= 0xD884); });
	if (!cjk && std::none_of(text.begin(), text.end(), [](char16_t c) { return PtsIsUnspaced(c); }))
	{
		return breaks;
	}
	// CSS's strictness as ICU's keyword, which it takes without a language too.
	const std::string locale = language + "@lb=" + (strictness == "normal" || strictness == "loose" ? strictness : "strict");
	const bool korean = language == "ko" || language.compare(0, 3, "ko-") == 0 || language.compare(0, 3, "ko_") == 0;
	const int kLineBreaks = 2; // UBRK_LINE
	UErrorCode status = U_ZERO_ERROR;
	UBreakIterator* iterator = ubrk_open(kLineBreaks, locale.c_str(), reinterpret_cast<const UChar*>(text.data()),
										 static_cast<int32_t>(text.size()), &status);
	if (iterator == nullptr || U_FAILURE(status))
	{
		if (iterator != nullptr)
		{
			ubrk_close(iterator);
		}
		return breaks;
	}
	const auto isMark = [](char32_t c)
	{
		const int8_t type = u_charType(static_cast<UChar32>(c));
		return type == U_NON_SPACING_MARK || type == U_COMBINING_SPACING_MARK || type == U_ENCLOSING_MARK;
	};
	for (int32_t at = ubrk_next(iterator); at > 0 && at < static_cast<int32_t>(text.size()); at = ubrk_next(iterator))
	{
		// Between two letters of those scripts, never before a mark.
		const char32_t after = PtsCodePointAt(text, at);
		if (isMark(after))
		{
			continue;
		}
		int back = at - 1;
		if (back > 0 && text[back] >= 0xDC00 && text[back] <= 0xDFFF && text[back - 1] >= 0xD800 && text[back - 1] <= 0xDBFF)
		{
			back--;
		}
		char32_t before = PtsCodePointAt(text, back);
		if (PtsIsUnspaced(before) && PtsIsUnspaced(after))
		{
			breaks.push_back(at);
			continue;
		}
		// Beside Chinese or Japanese: the character before is the one under
		// any marks (UAX #14's LB9). Breaks beside Hangul are a space's or
		// inside ones (PtsInsideBreakAt), else none, as linebreak.js's.
		while (back > 0 && isMark(before))
		{
			before = text[--back];
		}
		if ((PtsIsCjk(before) || PtsIsCjk(after)) && !PtsIsHangul(before) && !PtsIsHangul(after) &&
			!(korean && PtsIsHan(before) && PtsIsHan(after)))
		{
			breaks.push_back(at);
		}
	}
	ubrk_close(iterator);
	return breaks;
}

// End, PtsUnicode.cpp.
