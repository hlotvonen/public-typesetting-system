//========================================================================================
//
//  Unicode properties for scripts and directions, from ICU.
//
//========================================================================================

#include "PtsUnicode.h"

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

// End, PtsUnicode.cpp.
