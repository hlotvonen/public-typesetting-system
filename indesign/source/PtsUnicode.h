//========================================================================================
//
//  Unicode properties for scripts and directions: characters' classes, script
//  runs and bidi levels, from ICU. The demo's scripts.js and bidi.js.
//
//========================================================================================

#ifndef __PtsUnicode_h__
#define __PtsUnicode_h__

#include <cstdint>
#include <string>
#include <vector>

/*	Plain C++ with no InDesign types, like PtsEngine, so it is tested outside
	InDesign. The data is ICU's: macOS's libicucore, which every macOS has,
	and Windows's icu.dll (Windows 10 and later). Their headers for bidi and
	scripts aren't in the platforms' SDKs, so PtsUnicode.cpp declares the few
	functions it uses, which are ICU's stable C API.
*/

/** @return true for a mark or format character (Mn, Me, Cf): one that
	Arabic joining passes over (a transparent character). */
bool PtsIsTransparent(char32_t character);

/** @return true for a letter (L). */
bool PtsIsLetter(char32_t character);

/** @return true for a letter (L) or a number (N). */
bool PtsIsLetterOrNumber(char32_t character);

/** @return the character's simple uppercase mapping, one to one (ß stays
	ß), or the character. */
char32_t PtsToUpper(char32_t character);

/** @return the character's simple lowercase mapping, one to one, or the character. */
char32_t PtsToLower(char32_t character);

/** A character's script, as an ISO 15924 tag ("Latn", "Arab"); empty for
	Common and Inherited characters (spaces, punctuation, digits, combining
	marks), which take the script of the text around them. scripts.js's
	scriptOf, except that every script is named, not only the ones the demo
	tells apart. */
std::string PtsScriptOf(char32_t character);

/** @return true for a script whose letters join, so nothing may come
	between them: no letter spacing, no hyphen. */
bool PtsIsJoiningScript(const std::string& script);

/** @return true for a mark (general category M): nonspacing, spacing or enclosing. */
bool PtsIsMark(char32_t character);

/** @return true for a script whose letters hang from a headline that joins
	them into words (Devanagari, Bengali, Gurmukhi), so nothing may come
	between them. scripts.js's hasHeadline. */
bool PtsHasHeadline(const std::string& script);

/** Whether the letter at text[at] belongs to the syllable before it, joined
	to it by an unseen virama, perhaps with a zero width joiner (स्|व): one
	cluster, never split, as Unicode's grapheme clusters keep it (UAX #29,
	GB9c), though HarfBuzz gives each its own. The viramas of Devanagari,
	Bengali, Gurmukhi, Gujarati, Oriya, Telugu, Kannada and Malayalam, and
	Myanmar's and Khmer's stackers; not Tamil's or Sinhala's, which show.
	scripts.js's continuesSyllable. */
bool PtsContinuesSyllable(const std::u16string& text, int at);

/** A run of text in one script: start and end are UTF-16 indices. */
struct PtsScriptRun
{
	int start = 0;
	int end = 0;
	std::string script;
};

/** The text's script runs, in order, covering it, resolved as scripts.js's
	scriptRuns: a character in no script takes the script of the text before
	it, at the start the first script after it, and a closing bracket its
	opening bracket's. Text in no script at all is "Zyyy". */
std::vector<PtsScriptRun> PtsScriptRuns(const std::u16string& text);

/** A paragraph's bidi levels (UAX #9), bidi.js's levels(). */
struct PtsBidiLevels
{
	/** Each UTF-16 unit's embedding level. */
	std::vector<uint8_t> levels;
	/** The paragraph's own level: 0 left to right, 1 right to left. */
	int level = 0;
};

/** The paragraph's directions. */
enum PtsDirection
{
	kPtsLeftToRight,
	kPtsRightToLeft,
	/** As its first strong character (UAX #9 P2, P3). */
	kPtsAutoDirection
};

/** Resolves the text's levels, up to rule I and L1 at its end.
	@return false if ICU couldn't; levels are then empty. */
bool PtsResolveLevels(const std::u16string& text, PtsDirection direction, PtsBidiLevels& out);

/** @return true for a character rule L1 gives the paragraph's level at a
	line's end: white space, segment separators and isolate and embedding
	controls. bidi.js's trailing(). */
bool PtsIsBidiTrailing(char32_t character);

/** @return true for a character PTS sets with HarfBuzz though it reads
	left to right: the Indic scripts, Thai, Lao, Myanmar and Khmer, and the
	combining marks, Cyrillic's too (plan-scripts.md, Q.1); and Hangul's
	conjoining jamo, which HarfBuzz composes into syllables (R.1). Hebrew and Arabic are known by
	their direction. */
bool PtsIsComplex(char32_t character);

/** @return true for a character of a script written without spaces
	between its words: Thai, Lao, Khmer, Myanmar, their marks too.
	scripts.js's isUnspacedScript, by the character. */
bool PtsIsUnspaced(char32_t character);

/** @return true for a character of Chinese or Japanese, not Hangul: the
	ideographs (Han), kana, Bopomofo, the CJK symbols and punctuation, the
	enclosed and compatibility characters, and the fullwidth forms
	(plan-scripts.md, R.2). Between two of them a line may break, as UAX #14
	allows it. */
bool PtsIsCjk(char32_t character);

/** What kind of character it is for the spacing around it (R.3):
	kPtsCjkLetter, a kanji (hanzi), kana or a mark that goes with them (々,
	ー), not their punctuation nor Hangul; kPtsWestern, a letter or digit set
	as Latin is, not full width; else kPtsNeither. scripts.js's cjkClassAt. */
enum PtsCjkClass { kPtsNeither, kPtsCjkLetter, kPtsWestern };
PtsCjkClass PtsCjkClassOf(char32_t character);

/** @return true for an opening bracket or quote (Ps, Pi), or a closing one
	(Pe, Pf), by its general category. */
bool PtsIsOpening(char32_t character);
bool PtsIsClosing(char32_t character);

/** @return true for a Han ideograph, which Korean writes as Hanja. */
bool PtsIsHan(char32_t character);

/** @return true for a Hangul syllable or jamo, of any form. */
bool PtsIsHangul(char32_t character);

/** Where a line may break inside text without spaces between its words:
	ICU's line breaks (UAX #14), which find such words with its
	dictionaries. Between two characters PtsIsUnspaced, as the demo's
	segmenter (D.1); and wherever either side is PtsIsCjk and neither is
	Hangul, at strictness, as linebreak.js's (R.2): in Korean (ko), not
	between two ideographs, which are inside breaks there (PtsInsideBreakAt).
	language: a BCP 47 tag or empty. strictness: CSS's line-break,
	"strict", "normal" or "loose".
	@return UTF-16 indices, in order; empty if ICU couldn't. */
std::vector<int> PtsWordBreaks(const std::u16string& text, const std::string& language = std::string(),
							   const std::string& strictness = "strict");

/** Whether a line may break inside a word between a and b only as a
	fallback (engine.js's inside breaks): between two Hangul syllables, a
	syllable and an ideograph (Hanja) either way; and, in Korean, between
	two ideographs. As linebreak.js marks them. b starts a syllable or is
	an ideograph. */
bool PtsInsideBreakAt(char32_t a, char32_t b, bool korean);

/** The code point at a UTF-16 index, and how many units it takes. */
char32_t PtsCodePointAt(const std::u16string& text, size_t index, int* units = nullptr);

#endif // __PtsUnicode_h__

// End, PtsUnicode.h.
