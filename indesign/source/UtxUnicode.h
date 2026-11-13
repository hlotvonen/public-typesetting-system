//========================================================================================
//
//  Unicode properties for scripts and directions: characters' classes, script
//  runs and bidi levels, from ICU. The demo's scripts.js and bidi.js.
//
//========================================================================================

#ifndef __UtxUnicode_h__
#define __UtxUnicode_h__

#include <cstdint>
#include <string>
#include <vector>

/*	Plain C++ with no InDesign types, like UtxEngine, so it is tested outside
	InDesign. The data is ICU's: macOS's libicucore, which every macOS has,
	and Windows's icu.dll (Windows 10 and later). Their headers for bidi and
	scripts aren't in the platforms' SDKs, so UtxUnicode.cpp declares the few
	functions it uses, which are ICU's stable C API.
*/

/** @return true for a mark or format character (Mn, Me, Cf): one that
	Arabic joining passes over (a transparent character). */
bool UtxIsTransparent(char32_t character);

/** @return true for a letter (L). */
bool UtxIsLetter(char32_t character);

/** @return true for a letter (L) or a number (N). */
bool UtxIsLetterOrNumber(char32_t character);

/** A character's script, as an ISO 15924 tag ("Latn", "Arab"); empty for
	Common and Inherited characters (spaces, punctuation, digits, combining
	marks), which take the script of the text around them. scripts.js's
	scriptOf, except that every script is named, not only the ones the demo
	tells apart. */
std::string UtxScriptOf(char32_t character);

/** @return true for a script written right to left. */
bool UtxIsRtlScript(const std::string& script);

/** @return true for a script whose letters join, so nothing may come
	between them: no letter spacing, no hyphen. */
bool UtxIsJoiningScript(const std::string& script);

/** A run of text in one script: start and end are UTF-16 indices. */
struct UtxScriptRun
{
	int start = 0;
	int end = 0;
	std::string script;
};

/** The text's script runs, in order, covering it, resolved as scripts.js's
	scriptRuns: a character in no script takes the script of the text before
	it, at the start the first script after it, and a closing bracket its
	opening bracket's. Text in no script at all is "Zyyy". */
std::vector<UtxScriptRun> UtxScriptRuns(const std::u16string& text);

/** A paragraph's bidi levels (UAX #9), bidi.js's levels(). */
struct UtxBidiLevels
{
	/** Each UTF-16 unit's embedding level. */
	std::vector<uint8_t> levels;
	/** The paragraph's own level: 0 left to right, 1 right to left. */
	int level = 0;
};

/** The paragraph's directions. */
enum UtxDirection
{
	kUtxLeftToRight,
	kUtxRightToLeft,
	/** As its first strong character (UAX #9 P2, P3). */
	kUtxAutoDirection
};

/** Resolves the text's levels, up to rule I and L1 at its end.
	@return false if ICU couldn't; levels are then empty. */
bool UtxResolveLevels(const std::u16string& text, UtxDirection direction, UtxBidiLevels& out);

/** @return true for a character rule L1 gives the paragraph's level at a
	line's end: white space, segment separators and isolate and embedding
	controls. bidi.js's trailing(). */
bool UtxIsBidiTrailing(char32_t character);

/** The code point at a UTF-16 index, and how many units it takes. */
char32_t UtxCodePointAt(const std::u16string& text, size_t index, int* units = nullptr);

#endif // __UtxUnicode_h__

// End, UtxUnicode.h.
