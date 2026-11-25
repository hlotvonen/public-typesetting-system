//========================================================================================
//
//  A paragraph's settings for the engine: its modifiers and word spacing.
//
//========================================================================================

#ifndef __PtsParagraphSettings_h__
#define __PtsParagraphSettings_h__

#include <functional>

#include "CTextEnum.h"

#include "PtsArabic.h"
#include "PtsEngine.h"
#include "PtsModifierUse.h"
#include "PtsStackEditor.h"
#include "PtsUnicode.h"

class IComposeScanner;
class IEdgeAlignDict;
class IStoryOptions;
class IPairKernDict;

class IHyphenationExceptions;
class IHyphenationService;
class ILanguage;
class IDataBase;

/** Which side of its page the spine is on: the side Align Towards Spine
	sets lines flush to, Away from Spine the other (plan-parity.md 3.6). */
enum PtsSpineSide
{
	/** A right-hand page's. */
	kPtsSpineLeft,
	/** A left-hand page's. */
	kPtsSpineRight
};

/** @return the side of the spine for the page a frame is on (a parcel's,
	GetParcelFrameUID): a left-hand page's is its right, a right-hand page's
	its left. A single-sided page, or a frame on no page, is taken as a
	right-hand page in a document bound on the left, a left-hand page in one
	bound on the right. */
PtsSpineSide PtsSpineSideOf(IDataBase* db, UID frame);

/** What reading and breaking text needs from InDesign, which
	RecomposeHelper and RebuildHelper both provide (PtsServicesOf).
*/
struct PtsTextServices
{
	/** The kerning dictionary for a kerning method, the class in the text's
		kerning attribute (GetPairKernDict). */
	std::function<IPairKernDict*(ClassID kerningMethod)> kernDictionary;
	/** The hyphenator for a language (GetHyphenator); null if there is none. */
	std::function<IHyphenationService*(const ILanguage* language)> hyphenator;
	/** The document's hyphenation exceptions, its user dictionary's words
		(GetHyphenationExceptions), and whether the hyphenator is to check
		the user dictionary too; null if there are none. */
	std::function<IHyphenationExceptions*(bool16* checkUserDictionary)> exceptions;
	/** The story's options: its Optical Margin Alignment, in the Story
		panel (GetStoryOptions); null if they can't be had. */
	std::function<const IStoryOptions*()> storyOptions;
	/** How far each glyph hangs past the margins, for an optical margin
		alignment method (GetEdgeAlignDict); not AddRef'd. */
	std::function<IEdgeAlignDict*(ClassID method)> edgeAlign;
	/** The side of the spine for the page of the parcel being composed or
		rebuilt (PtsSpineSideOf); null if not known, taken as a right-hand
		page's. Set by the composer and the line fitter, each for its
		parcel, not by PtsServicesOf. */
	std::function<PtsSpineSide()> spineSide;
};

/** The services of a RecomposeHelper or a RebuildHelper. */
template <class Helper>
PtsTextServices PtsServicesOf(Helper* helper)
{
	PtsTextServices services;
	services.kernDictionary = [helper](ClassID kerningMethod) { return helper->GetPairKernDict(kerningMethod); };
	services.hyphenator = [helper](const ILanguage* language) { return helper->GetHyphenator(language); };
	services.exceptions = [helper](bool16* checkUserDictionary) { return helper->GetHyphenationExceptions(checkUserDictionary); };
	services.storyOptions = [helper]() { return helper->GetStoryOptions(); };
	services.edgeAlign = [helper](ClassID method) { return helper->GetEdgeAlignDict(method); };
	return services;
}

/** A paragraph's Hyphenation settings, as InDesign's (IHyphenationStyle). */
struct PtsHyphenation
{
	bool enabled = false;
	/** Which hyphenation points: discretionary hyphens only, or the
		dictionary's and the algorithm's too. */
	bool discretionaryOnly = false;
	int minWord = 5;
	int minBefore = 2;
	int minAfter = 2;
	/** Consecutive hyphenated lines at most; 0 for no limit. */
	int limit = 3;
	bool capitalized = true;
	/** Not in the paragraph's last word. */
	bool notLastWord = false;
	/** Not at the end of a column's or frame's last line: Hyphenate Across
		Column off (GetPreventCrossFrameHyphen; plan-parity.md 3.7). */
	bool notAcrossParcels = false;
	/** What the Better Spacing–Fewer Hyphens slider makes of a hyphen: its
		factor's square root (GetHyphenationPenaltyFactor, 0 to 4, 1 in the
		middle), 0 to 2, as engine.js's hyphenFactor. */
	double factor = 1.0;
	/** A hyphen break's penalty: the demo's 50 times factor. */
	double penalty = 50.0;
	/** The Hyphenation Zone, in points: neither composer hyphenates a word
		in ragged text if the line before it is short by less
		(PtsInHyphenationZone). 0 for none. */
	double zone = 0.0;
};

/** A glyph of a lead (PtsLead), which has no character in the text. */
struct PtsLeadGlyph
{
	Text::GlyphID glyph;
	double width;
};

/** What the engine needs to know about a paragraph. */
/** A paragraph's InDesign alignment, if it's one that depends on the page. */
enum PtsSpineAlignment
{
	kPtsNotSpine,
	kPtsTowardsSpine,
	kPtsAwayFromSpine
};

struct PtsParagraphSettings
{
	PtsModifierStack stack;
	/** Align Towards or Away from Spine, with no modifiers on: the stack is
		then flush to one side or the other, by the page of the parcel it's
		composed in (PtsTextServices::spineSide). */
	PtsSpineAlignment spine = kPtsNotSpine;
	/** The state the paragraphs before left it, ctx.state; empty unless a
		modifier has ParagraphEnd. */
	PtsState state;
	/** Its Justification settings. */
	PtsWordSpacing wordSpacing;
	PtsLetterSpacing letterSpacing;
	PtsGlyphScaling glyphScaling;
	PtsHyphenation hyphenation;
	/** Where its lines may break at a hyphen, in order: the index in the
		paragraph of the character after the hyphen, from its settings and
		its language's hyphenator (PtsHyphenate). The line before takes a
		hyphen; one after a discretionary hyphen too, which is drawn there. */
	std::vector<int> hyphens;
	/** Text index of the paragraph's start. */
	TextIndex paragraphStart = 0;
	/** The paragraph's text, one UTF-16 unit per text index, for modifiers
		from the modifier files, and for shaping a paragraph with
		right-to-left text; empty otherwise. */
	std::u16string text;
	/** The next paragraph's text, if there is one and a modifier has
		ParagraphEnd (ctx.nextText). */
	std::u16string nextText;
	bool hasNextText = false;
	/** The parcel the paragraph is composed in (ctx.frame). */
	PtsFrame frame;
	/** Widths in the paragraph's first font, and its glyphs for a lead:
		ctx.measure, and what PtsLeadOf asks for. Null for stacks not from
		the modifier files. */
	std::function<double(const std::u16string& text)> measure;
	std::function<std::vector<PtsLeadGlyph>(const std::u16string& text)> shape;
	/** The size and leading at the paragraph's start, and its Justification settings (ctx.style). */
	PtsTextStyle style;
	/** Where its modifiers resized its text (StyleRuns), in order: start and
		end from paragraphStart, the size and the leading in points. Empty
		unless a modifier has StyleRuns. */
	std::vector<PtsStyleRun> restyled;
	/** Each character's No Break as its modifiers left it (StyleRuns), by
		text index from paragraphStart. Empty unless a modifier has
		StyleRuns: the text's own then holds (PtsRun::GetNoBreak). */
	std::vector<bool> noBreak;
	/** Its bidi levels, by text index from paragraphStart (PtsResolveLevels),
		if it is right to left or has right-to-left text; levels empty if
		not. Its lines read on the page in their order (PtsVisualOrder). */
	PtsParagraphLevels levels;
	/** Its script runs (PtsScriptRuns), with levels; empty without. Levels
		and script runs are read for text HarfBuzz shapes too (PtsIsComplex),
		all at the paragraph's level if it's in one direction. */
	std::vector<PtsScriptRun> scripts;
	/** Where a line may break between two words of a script written without
		spaces, or beside Chinese or Japanese (PtsWordBreaks), by text index
		from paragraphStart, in order: break candidates of kind "char"
		(PtsWordBreakAt). */
	std::vector<int> wordBreaks;
	/** Its language, from its start's (ILanguage::GetICULocaleString), as
		ICU has it ("en_US", "ja_JP"); empty if it has none. */
	std::string language;
	/** CSS's line-break, how strict its kinsoku is: "strict", "normal" or
		"loose" (plan-scripts.md, R.2). */
	std::string lineBreak = "strict";
	/** kTrue if it has Chinese or Japanese (PtsIsCjk): its items then get
		their gaps (R.3). */
	bool16 cjkText = kFalse;
	/** Their spacing (R.3): the demo's defaults. */
	PtsCjk cjk;
	/** Push In First (PtsParagraph::pushIn): from its kinsoku type when it
		has a kinsoku set (IMojikumiStyle), else off, as the demo's "cost". */
	bool pushIn = false;
	/** kTrue if its levels aren't all its own: text in both directions, which
		lines are then solved in visual order (PtsLineContext::levels). */
	bool16 bidi = kFalse;
	/** Its tab stops, from its Tabs (ICompositionStyle::GetTabRuler), from
		its frame's edge (frame.x, which a right-to-left paragraph's mirrored
		lines have it at too); null if it has none and no default interval. */
	std::shared_ptr<PtsTabs> tabs;
	/** Optical Margin Alignment: the Story panel's size, in points, which
		glyphs hang past the margins by (edgeAlign); 0 if it's off for the
		story, or the paragraph has Ignore Optical Margin. Each line's span is
		widened by how far its first and last glyphs hang (PtsEvaluateTile). */
	double opticalMargin = 0.0;
	IEdgeAlignDict* edgeAlign = nullptr;
	/** Kashida, from its Justification method and Kashida Width. */
	PtsKashida kashida;
	/** Gaps between words of Thai and the other scripts written without
		spaces: the default's, unless a modifier's LanguageSettings gives
		others (PtsWordGapOf). */
	PtsWordGap wordGap;
	/** Each word's joins a kashida may go at, best first (PtsKashidaWords),
		in order, by text index from paragraphStart, even with kashida off, as
		a modifier may turn it on (the Kashida modifier). Letters with Insert
		Kashidas off (IKashidaAttr) are left out. Its text (PtsText) takes the
		first a tatweel may go in; one inside a ligature it offers to break. */
	std::vector<PtsKashidaWord> kashidaWords;

	/** The axis a right-to-left paragraph's lines are mirrored about, so its
		hooks see them start at a span's x0: 2 · frame.x + frame.width. */
	double MirrorAxis() const { return 2.0 * frame.x + frame.width; }

	/** The Justification settings, as lines are made with them. */
	PtsJustification GetJustification() const
	{
		PtsJustification justification;
		justification.wordSpacing = wordSpacing;
		justification.letterSpacing = letterSpacing;
		justification.glyphScaling = glyphScaling;
		justification.kashida = kashida;
		justification.wordGap = wordGap;
		justification.cjk = cjk;
		justification.tabs = tabs;
		return justification;
	}
};

/** Gets the settings of the paragraph at index: the modifiers on in its
	PTS modifiers attribute (PtsModifiersAttr.cpp), its own or its style's,
	and the word spacing from its Justification settings. With no modifiers
	on, the modifiers for InDesign's alignment (PtsAlignmentStack); Towards
	and Away from Spine by services.spineSide. Modifiers come from the
	demo's modifier files in the plug-in's Resources/modifiers (PtsScriptHost);
	if those can't be loaded, from the C++ ones (PtsFindModifier).
	@param composeScanner IN the story's scanner.
	@param index IN a text index in the paragraph.
	@param paragraphStart IN text index of the paragraph's start.
	@param paragraphEnd IN text index after its end.
	@param frame IN the parcel it is composed in, for ctx.frame.
	With a modifier that has ParagraphEnd, the state the paragraphs before
	leave it too (PtsStateBefore), which needs their lines' text read.
	@param settings OUT the settings.
	@return kFalse if the paragraph's style couldn't be read.
*/
bool16 PtsGetParagraphSettings(IComposeScanner* composeScanner, const PtsTextServices& services,
								TextIndex index, TextIndex paragraphStart, TextIndex paragraphEnd,
								const PtsFrame& frame, PtsParagraphSettings& settings);

/** Reads the story's Optical Margin Alignment for the paragraph into
	settings.opticalMargin and settings.edgeAlign: off unless it's on in the
	Story panel and the paragraph hasn't Ignore Optical Margin. */
void PtsOpticalMargin(IComposeScanner* composeScanner, const PtsTextServices& services, TextIndex paragraphStart,
					  PtsParagraphSettings& settings);
/** Checks that each modifier in a stack can be found, with its params:
	what the composer will use.
	@param error OUT why one can't, if one can't.
*/
bool PtsCheckModifierStack(const std::vector<PtsModifierUse>& stack, std::string& error);

/** @return the ids of the modifiers there are, from the modifier files or else the C++ ones. */
std::vector<std::string> PtsModifierIDs();

/** Loads the modifier files again, the user's changed or new ones too, and
	forgets the stacks and what was composed with the old ones. The text
	using them is to be composed again (PtsRecomposeAll).
*/
void PtsReloadModifiers();

/** Opens the folder of the user's own modifier files in the Finder,
	~/Library/Application Support/PTS/modifiers, made if it isn't there.
	@return false if it couldn't be opened. */
bool PtsOpenUserModifierFolder();

/** @return the modifiers there are, as the panel shows them: id, name and
	params, from the modifier files; or else the C++ ones, without params. */
std::vector<PtsModifierInfo> PtsModifierInfos();

/** @return a parcel's content bounds as a frame: x, y, width, height. */
PtsFrame PtsFrameOf(const PMRect& bounds);

/** Runs the paragraph's StyleRuns, with its state and frame, and keeps
	where they resized its text in settings.restyled. PtsGetParagraphSettings
	does it; PtsStateBefore, once it has an earlier paragraph's state. A
	modifier's "auto" leading is the text's auto leading factor times its size.
*/
void PtsRestyle(IComposeScanner* composeScanner, PtsParagraphSettings& settings);

/** Finds where the paragraph's lines may break at a hyphen, with its
	Hyphenation settings, into settings.hyphens: after each discretionary
	hyphen, and, unless the settings allow those only, the points its
	language's hyphenator gives in each word long enough, or, for a word in
	the document's hyphenation exceptions (its user dictionary), the points
	they give, if any. A word with a discretionary hyphen breaks only there. Kept for the same text,
	settings and languages. PtsGetParagraphSettings does it; PtsStateBefore
	too, for an earlier paragraph.
	@param paragraphEnd IN text index after the paragraph's end.
*/
void PtsHyphenate(IComposeScanner* composeScanner, const PtsTextServices& services, TextIndex paragraphEnd,
				  PtsParagraphSettings& settings);

/** The settings, but for the state the paragraphs before leave it, the
	frame and the runs its modifiers restyle: for looking back over them
	(PtsStateBefore). */
bool16 PtsGetParagraphStack(IComposeScanner* composeScanner, TextIndex index, TextIndex paragraphStart,
							TextIndex paragraphEnd, PtsParagraphSettings& settings);

#endif // __PtsParagraphSettings_h__
// End, PtsParagraphSettings.h.
