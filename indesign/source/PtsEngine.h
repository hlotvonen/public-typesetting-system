//========================================================================================
//
//  The engine's line loop, from the demo's engine.js: lines, modifiers, the
//  single-line composer's choice of break and the paragraph composer.
//
//========================================================================================

#ifndef __PtsEngine_h__
#define __PtsEngine_h__

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "PtsSolver.h"

/*	Plain C++ with no InDesign types, like PtsSolver, so it is tested outside
	InDesign (indesign/tests). It follows engine.js, but only as far as the
	plug-in has got: word spaces, letter spacing and glyph scaling (no width
	axis yet), no hyphenation, and modifiers written in C++ beside the
	demo's in QuickJS (plan-develop.md, section 6, steps 14 and 15).
*/

/** Word spacing as fractions of the space width, like InDesign's
	Justification settings. Only desired applies to every line; modifiers
	that justify read min and max. */
struct PtsWordSpacing
{
	double min = 0.8;
	double desired = 1.0;
	double max = 1.33;
};

/** Letter spacing as fractions of the space width, like InDesign's
	Justification settings: added between letters, in the space width of
	the letter before. */
struct PtsLetterSpacing
{
	double min = 0.0;
	double desired = 0.0;
	double max = 0.0;
};

/** Glyph scaling, each glyph's horizontal scale, like InDesign's
	Justification settings. */
struct PtsGlyphScaling
{
	double min = 1.0;
	double desired = 1.0;
	double max = 1.0;
};

/** Kashida, Arabic's lengthened joins (plan-scripts.md, milestone C): off
	unless enabled; each may stretch up to max ems of its letter's size. */
struct PtsKashida
{
	bool enabled = false;
	double max = 1.0;
};

/** How far a gap between words of a script written without spaces (Thai)
	may stretch, in ems of the letter after it, and whether the gaps between
	its clusters stretch too (Thai Distributed). engine.js's style.wordGap,
	DEFAULT_WORD_GAP. */
struct PtsWordGap
{
	double max = 0.25;
	bool distribute = false;
};

/** Chinese and Japanese spacing and line edges (JLReq 3.2.6, 3.8): with autospace, a
	quarter em of the kanji or kana between it and a Latin letter or digit
	beside it, shrinking to an eighth and stretching to a half; max, how far
	the gap between two kanji or kana may stretch, in ems of the letter after
	it. engine.js's style.cjk, DEFAULT_CJK, the spacing part. */
struct PtsCjk
{
	bool autospace = true;
	double max = 0.25;
	/** Punctuation's aki at a line's edges (JLReq 3.1.5, 3.1.9): an opening
		bracket starting a line set solid (its aki dropped), half (kept), or
		kept on the paragraph's first line only; a closing bracket, comma,
		full stop or middle dot ending one keeping its aki, or dropping all
		of it when the line won't fit otherwise (JLReq's), or JIS X 4051's
		(full stops keep theirs, the others are set solid); and with hang, a
		comma or full stop hanging past the line's end when it won't fit set
		solid. engine.js's cjk.lineHead, lineEnd and hang. */
	enum LineHead { kHeadSolid, kHeadHalf, kHeadFirstHalf };
	LineHead lineHead = kHeadSolid;
	bool jis = false;
	bool hang = false;
};

/** A paragraph's Justification settings, which make a line's expansions. */
struct PtsJustification
{
	PtsWordSpacing wordSpacing;
	PtsLetterSpacing letterSpacing;
	PtsGlyphScaling glyphScaling;
	PtsKashida kashida;
	PtsWordGap wordGap;
	PtsCjk cjk;
	/** Its tab stops; null for none, a tab then set at its own width. */
	std::shared_ptr<const PtsTabs> tabs;
};

/** A break penalty this high forbids the break, as in TeX. */
const double kPtsForbidden = 10000;

/** Where a tentative line ends (engine.js's break candidate). */
struct PtsBreakCandidate
{
	/** After a run of spaces, at the paragraph's end, at a forced line break
		(InDesign's; the demo has none), inside a word because nothing else
		fits, at a hyphenation point, the line taking a hyphen, after a dash
		between two words, or after a tab. */
	enum Kind { kSpace, kEnd, kLineEnd, kInside, kHyphen, kDash, kTab, kChar };

	Kind kind = kSpace;
	/** The item after the line's last. */
	int end = 0;
	/** Where the next line starts in the paragraph's text. */
	int charIndex = 0;
	/** The break's own penalty, before the modifiers'. */
	double penalty = 0.0;
};

/** A modifier's state from line to line, ctx.lineState, or from paragraph
	to paragraph, ctx.state: a JSON object's text, empty for {}. It goes
	through JSON, so it holds what JSON can. */
typedef std::string PtsState;

/** Where a line starts in its paragraph: its index, and the state the lines
	before it left. */
struct PtsLineStart
{
	int lineIndex = 0;
	PtsState lineState;
	/** How many lines in a row before it ended at a hyphen. */
	int hyphens = 0;
	/** Whether an Indent to Here on a line before puts its start at indent:
		the last one's x as its line is set (PtsIndentAfter), in the
		parcel's coordinates, mirrored right to left. The line starts there
		in place of the paragraph's start indent. */
	bool indented = false;
	double indent = 0.0;
};

/** InDesign's Indent to Here (kTextChar_IndentToHere). */
const char32_t kPtsIndentToHere = 0x0007;

/** A frame, or a column of one: where a story's lines go. */
struct PtsFrame
{
	double x = 0.0;
	double y = 0.0;
	double width = 0.0;
	double height = 0.0;
};

/** Text a modifier sets at the start of a line, such as a paragraph mark,
	and fixed space after it (plan.md's lineStart). */
struct PtsLead
{
	std::u16string text;
	double space = 0.0;
};

/** What a modifier's hooks know about the line they are asked about. */
/** The paragraph's type, ctx.style: the size and leading at its start, and
	its word spacing. */
/** A paragraph's indents, in points, which its lines' spans leave out:
	left and right from every line, firstLine more from the first line's
	left (InDesign's First Line Left Indent; may be negative). */
struct PtsIndents
{
	double left = 0.0;
	double right = 0.0;
	double firstLine = 0.0;
};

struct PtsTextStyle
{
	double fontSize = 0.0;
	double leading = 0.0;
	bool autoLeading = false;
	PtsWordSpacing wordSpacing;
	PtsLetterSpacing letterSpacing;
	PtsGlyphScaling glyphScaling;
	PtsIndents indents;
	/** The paragraph's direction: true for right to left (InDesign's
		Paragraph Direction). Hooks see it as ctx.style.direction, "ltr" or "rtl". */
	bool rtl = false;
};

/** A run of a paragraph's text in one size and leading, as styleRuns
	(plan.md) gets and returns them: start and end index ctx.text. */
struct PtsStyleRun
{
	int start = 0;
	int end = 0;
	/** In points; 0 for the text's own, where a modifier leaves it out. */
	double fontSize = 0.0;
	/** In points, unless autoLeading; 0 and not auto for the text's own. */
	double leading = 0.0;
	bool autoLeading = false;
	/** No Break (InDesign's), or as a modifier set it: no break between two
		of its characters (engine.js's run.noBreak). */
	bool noBreak = false;
};

/** A paragraph's bidi levels (UAX #9), by its text's UTF-16 index: what the
	engine needs to put its lines in the order they read on the page. As
	engine.js's options.bidi gives them. */
struct PtsParagraphLevels
{
	/** Each UTF-16 unit's embedding level, up to rule I. */
	std::vector<uint8_t> levels;
	/** The paragraph's own: 0 left to right, 1 right to left. */
	int level = 0;
	/** Whether each takes the paragraph's level at a line's end (rule L1). */
	std::vector<bool> trailing;
};

struct PtsLineContext
{
	/** The line's index in its paragraph. */
	int lineIndex = 0;
	/** Where the line starts in text (UTF-16); 0 for the paragraph's hooks. */
	int startChar = 0;
	/** What the lines before it left, through LineEnd. */
	PtsState lineState;
	/** What the paragraphs before left, through ParagraphEnd. */
	PtsState state;
	bool isLastLine = false;
	PtsSpan span;
	/** The paragraph's text, UTF-16 as in InDesign and JavaScript, which
		items' charIndex index into; null if not known. */
	const std::u16string* text = nullptr;
	/** The next paragraph's text; null if there is none. */
	const std::u16string* nextText = nullptr;
	/** The frame the line is in. */
	PtsFrame frame;
	/** The width of some text in the paragraph's style; null if not known. */
	std::function<double(const std::u16string& text)> measure;
	/** The paragraph's type; its fontSize 0 if not known. */
	PtsTextStyle style;
	/** The paragraph's bidi levels, if it has text in both directions;
		null if not. Lines are then solved in the order they read on the
		page (PtsSolveVisually), so pins hold where their items end up. */
	const PtsParagraphLevels* levels = nullptr;
	/** Which PtsEvaluateLine call it is for, unique to it; 0 if none. Its
		hooks are given the same line and ctx, as the demo's hooks for a
		tentative line are, so scripts make them once (PtsScript.cpp). */
	unsigned long long evaluation = 0;
};

struct PtsEvaluation;

/** A line tried, as Rag, Align and Pins see it (modifiers/README.md;
	plan-performance.md 5.8): what the engine could work out from the
	paragraph's totals, without its items or expansions. */
struct PtsLightLine
{
	PtsSpan span;
	/** Its width at natural spacing, trailing spaces left out. */
	double naturalWidth = 0.0;
	/** How far its expansions may shrink and stretch in all, as glue left
		them; stretch is kPtsInfinity if any one's is. */
	double shrink = 0.0;
	double stretch = 0.0;
	/** Its word spaces' natural width and finite stretch, and those of the
		expansions that may overstretch (word spaces, Thai's and Japanese's
		gaps), for Justify's Rag past (util.js's ragCost). */
	double spaceNatural = 0.0;
	double spaceStretch = 0.0;
	double softNatural = 0.0;
	double softStretch = 0.0;
	/** Where the next line starts in the text; -1 if not known. */
	int endChar = -1;
	/** The Align result, for Pins: asked for when first read (GetAlign),
		as the demo's LightLine does, so a stack whose pins don't read it
		isn't asked for it on every line tried. 0 until then. */
	mutable double align = 0.0;
	/** Whether align is known; else askAlign gives it. */
	mutable bool alignKnown = true;
	std::function<double()> askAlign;

	double GetAlign() const
	{
		if (!alignKnown)
		{
			alignKnown = true; // first, so the Align hooks asked see 0, not themselves
			align = askAlign ? askAlign() : align;
		}
		return align;
	}
	/** What the Rag hooks before gave: NaN, and false, if none did. */
	double ragZone = std::numeric_limits<double>::quiet_NaN();
	double ragTarget = std::numeric_limits<double>::quiet_NaN();
	bool ragLastLine = false;
	double baseline = 0.0;
};

/** What a Rag hook gives: each NaN, or lastLine -1, where it says nothing. */
struct PtsRag
{
	double zone = std::numeric_limits<double>::quiet_NaN();
	double target = std::numeric_limits<double>::quiet_NaN();
	int lastLine = -1;
};

/** A paragraph's direction, as a modifier's Direction hook asks for it;
	auto is its first strong letter's (Unicode's rules P2 and P3). */
enum PtsParagraphDirection
{
	kPtsParagraphLeftToRight,
	kPtsParagraphRightToLeft,
	kPtsParagraphAuto
};

/** What a modifier's languageSettings hook gives (engine.js's
	LANGUAGE_SETTINGS), each setting unset (NaN, -1, empty) where it gives
	none: wordGap's max and distribute; lineBreak ("strict", "normal",
	"loose"); and cjk's autospace, max, lineHead (PtsCjk::LineHead),
	lineEnd (jis: 1 for "jis", 0 for "jlreq"), hang and adjust (pushIn: 1
	for "push-in-first", 0 for "cost"). Booleans as -1, 0 or 1. */
struct PtsLanguageSettings
{
	double wordGapMax = std::numeric_limits<double>::quiet_NaN();
	int wordGapDistribute = -1;
	std::string lineBreak;
	int autospace = -1;
	double cjkMax = std::numeric_limits<double>::quiet_NaN();
	int lineHead = -1;
	int jis = -1;
	int hang = -1;
	int pushIn = -1;
};

/** A modifier: hooks that change how lines are set (plan.md), as far as the
	engine calls them. */
class PtsModifier
{
public:
	virtual ~PtsModifier() {}

	/** @return the id it is chosen by, e.g. "justify". */
	virtual const char* GetID() const = 0;

	/** Changes one expansion, a space: how far it may shrink and stretch.
		ctx says only what is the same on every line: the text, the style,
		measure and isLastLine. */
	virtual void Glue(PtsExpansion& space, const PtsLineContext& ctx) const {}

	/** Glue on each of a line's spaces, in order: one call for all, which a
		modifier from the files makes one call into its script. */
	virtual void GlueEach(std::vector<PtsExpansion>& spaces, const PtsLineContext& ctx) const
	{
		for (PtsExpansion& space : spaces)
		{
			this->Glue(space, ctx);
		}
	}

	/** How a ragged line's leftover room costs: its zone, its target and
		whether the last line's costs too.
		@return false if the modifier doesn't say. */
	virtual bool Rag(const PtsLightLine& line, const PtsLineContext& ctx, PtsRag& rag) const { return false; }

	/** Where a line no pin holds goes: 0 at the span's start, 1 at its end.
		@return false if the modifier doesn't say. */
	virtual bool Align(const PtsLightLine& line, const PtsLineContext& ctx, double* align) const { return false; }

	/** Adds the modifier's pins, as one group. */
	virtual void Pins(const PtsLightLine& line, const PtsLineContext& ctx, std::vector<PtsPinGroup>& groups) const {}

	/** @return what breaking at the candidate costs, added to its penalty;
		kPtsForbidden or more forbids it, unless nothing else fits. */
	virtual double BreakPenalty(const PtsBreakCandidate& candidate, const PtsLineContext& ctx) const { return 0.0; }

	/** @return true if it has LineEnd, so a line's lineState depends on the lines before it. */
	virtual bool HasLineEnd() const { return false; }

	/** After a line is solved, with its positions: state for the next line,
		merged over the other modifiers'. */
	virtual PtsState LineEnd(const PtsEvaluation& evaluation, const PtsLineContext& ctx) const { return PtsState(); }

	/** Narrows the span a line goes in, before it is fitted.
		@param span IN-OUT the span, as the modifiers before left it.
		@param remaining IN the items still to be set, from the line's first.
		@return true if the modifier has the hook. */
	virtual bool LineSpan(PtsSpan& span, const std::vector<PtsSolverItem>& remaining, const PtsLineContext& ctx) const { return false; }

	/** The paragraph's direction, over its style's. ctx has no line.
		@return true if the modifier says one. */
	virtual bool Direction(PtsParagraphDirection& direction, const PtsLineContext& ctx) const { return false; }

	/** Settings for the paragraph's language (engine.js's languageSettings):
		those it gives, the rest left unset. ctx has no line.
		@return true if it gives any. */
	virtual bool LanguageSettings(PtsLanguageSettings& settings, const PtsLineContext& ctx) const { return false; }

	/** Moves the paragraph's first baseline, before its first line, e.g.
		onto the previous paragraph's last line.
		@param baseline IN-OUT the baseline, as the modifiers before left it.
		@param ctx IN the paragraph's: line 0, no line state, no span.
		@return true if the modifier has the hook. */
	virtual bool FirstBaseline(double& baseline, const PtsLineContext& ctx) const { return false; }

	/** Text to set at the start of the line, after LineSpan.
		@return true if it defines one. */
	virtual bool LineStart(PtsLead& lead, const PtsLineContext& ctx) const { return false; }

	/** @return true if it has PlaceLine. */
	virtual bool HasPlaceLine() const { return false; }

	/** After the paragraph's lines are chosen, before ParagraphEnd: may write
		the line's meta, which ParagraphEnd reads, and its items' baseline
		shifts. Also run on each line as it is drawn (PtsLineFitter). */
	virtual void PlaceLine(PtsEvaluation& line, const PtsLineContext& ctx) const {}

	/** @return true if it has ParagraphEnd, so it reads ctx.state too. */
	virtual bool HasParagraphEnd() const { return false; }

	/** @return true if it has StyleRuns. */
	virtual bool HasStyleRuns() const { return false; }

	/** Before the paragraph is set: restyles its runs, which cover its text
		in order. ctx has no line.
		@return false to keep them as they were. */
	virtual bool StyleRuns(std::vector<PtsStyleRun>& runs, const PtsLineContext& ctx) const { return false; }

	/** After a paragraph's last line: state for the next paragraphs.
		@param lines IN the paragraph's lines, solved, in order. */
	virtual PtsState ParagraphEnd(const std::vector<PtsEvaluation>& lines, const PtsLineContext& ctx) const { return PtsState(); }
};

/** A paragraph's modifiers, in stack order. */
typedef std::vector<std::shared_ptr<const PtsModifier>> PtsModifierStack;

/** @return the modifier with that id, or null if there is none. */
std::shared_ptr<const PtsModifier> PtsFindModifier(const std::string& id);

/** InDesign's paragraph alignments. */
enum PtsAlignment
{
	kPtsAlignLeft,
	kPtsAlignCenter,
	kPtsAlignRight,
	kPtsAlignJustifyLeft,
	kPtsAlignJustifyCenter,
	kPtsAlignJustifyRight,
	kPtsAlignJustifyAll
};

/** The modifiers that set lines as an InDesign alignment does: the fallback
	for a paragraph with no modifiers on. Justify, Center, and two that only
	this fallback uses: flush right, and justify with the last line too.
	Flush left is no modifiers. */
PtsModifierStack PtsAlignmentStack(PtsAlignment alignment);

/** Lets an expansion shrink and stretch as far as its limits allow, in all
	its parts. stretch false leaves it shrinking only. */
void PtsApplyLimits(PtsExpansion& expansion, bool shrink = true, bool stretch = true);

/** A line of items set in span, with its expansions at their desired
	widths, each with its limits: its word spaces, then, if the
	justification uses them, letter spacing between letters (not between two
	joining letters), each glyph as an expansion holding itself (glyph
	scaling), and a kashida before each item that may take one. With a lead,
	its items go first (charIndex -1), then an "indent" expansion of the
	lead's space, as engine.js's makeLine has them. */
PtsSolverLine PtsMakeLine(const std::vector<PtsSolverItem>& items, const PtsSpan& span, const PtsJustification& justification,
						  const std::vector<PtsSolverItem>& lead = {}, double leadSpace = 0.0);

/** A line with word spaces only. */
PtsSolverLine PtsMakeLine(const std::vector<PtsSolverItem>& items, const PtsSpan& span, const PtsWordSpacing& wordSpacing,
						  const std::vector<PtsSolverItem>& lead = {}, double leadSpace = 0.0);

/** @return the horizontal scale the solution sets a glyph expansion's
	glyph at: the desired scale and the scaling part's change, over the
	glyph's width. engine.js's describe, without the width axis.
	@param index IN the expansion's index in its line. */
double PtsGlyphScale(const PtsSolution& solution, size_t index, double width, const PtsGlyphScaling& glyphScaling);

/** The paragraph's first baseline: proposed, as each modifier's
	FirstBaseline moves it in turn. */
double PtsFirstBaseline(const PtsModifierStack& stack, double proposed, const PtsLineContext& ctx);

/** @return true if a modifier says the paragraph's direction: the
	earliest that does, in direction. */
bool PtsDirectionOf(const PtsModifierStack& stack, const PtsLineContext& ctx, PtsParagraphDirection& direction);

/** The paragraph's word gaps, from wordGap: each setting the earliest
	modifier's LanguageSettings that gives it, else wordGap's own. */
PtsWordGap PtsWordGapOf(const PtsModifierStack& stack, const PtsLineContext& ctx, const PtsWordGap& wordGap);

/** The paragraph's language settings, each the earliest modifier's
	LanguageSettings that gives it, setting by setting, as engine.js merges
	them; unset where none does. */
PtsLanguageSettings PtsLanguageSettingsOf(const PtsModifierStack& stack, const PtsLineContext& ctx);

/** @return the lead the earliest modifier with LineStart defines, if any. */
bool PtsLeadOf(const PtsModifierStack& stack, const PtsLineContext& ctx, PtsLead& lead);

/** A tentative line: the line after its modifiers' glue, and its solution. */
struct PtsEvaluation
{
	PtsSolverLine line;
	PtsSolution solution;
	/** The solver can set it. */
	bool fits = false;
	/** Its break's penalty, with the modifiers', and whether that allows it. */
	double penalty = 0.0;
	bool allowed = true;
	/** What its hooks were told. */
	PtsLineContext ctx;
	/** Free-form notes from PlaceLine, as JSON object text: plan.md's line.meta. */
	PtsState meta;
	/** Each item's baseline shift from PlaceLine, in points, up positive;
		empty if none has one. Drawn only: the line keeps its height. */
	std::vector<double> shifts;
};

/** Each of a line's items' level, rule L1 applied: an item's character's
	level; a lead's and a tail's items the paragraph's; an item with no
	character (a hyphen) the item's before; trailing spaces and L1's
	characters at the end the paragraph's. engine.js's lineLevels. */
std::vector<int> PtsLineLevels(const PtsSolverLine& line, const PtsParagraphLevels& levels);

/** The order a line's items read on the page, from their levels (rule L2):
	from the highest level down to one above the paragraph's, each run at
	that level or higher reversed. Empty if nothing is. engine.js's visualOrder. */
std::vector<int> PtsVisualOrder(const std::vector<int>& level, int base);

/** Solves a line in the order its items read on the page, so pins hold
	where the items end up: its items, expansions and item pins in that
	order, positions back to each item. An expansion holding items goes where
	they are; one between two items still side by side, between them; one
	between two that aren't, at a run's edge, beside the item with the lower
	level, on the run's side. engine.js's solveVisually.
	@return false if an expansion's items aren't side by side on the page:
		then solve it in logical order. */
bool PtsSolveVisually(const PtsSolverLine& line, const std::vector<PtsPinGroup>& groups, bool isLastLine,
					  const std::vector<int>& order, const std::vector<int>& level, PtsSolution& solution);

/** Glue, align, rag, pins and solve for one tentative line, and its
	break's penalty if the candidate is given: each of its expansions glued
	with ctx's isLastLine; align, rag and pins on its light line; anchor
	pins turned into pins on the word space or item they hold. With
	ctx.levels, a line with text in both directions is solved in visual
	order (PtsSolveVisually). */
PtsEvaluation PtsEvaluateLine(const PtsModifierStack& stack, const PtsSolverLine& line, const PtsLineContext& ctx,
							  const PtsBreakCandidate* candidate = nullptr);

/** @return a new PtsLineContext::evaluation, for one evaluation's hooks. */
unsigned long long PtsNewEvaluation();

/** Glues a line's expansions, as PtsEvaluateLine does: each told where it
	is in the text (charIndex) and, a letter gap, its unit; each modifier's
	GlueEach; a ligature's kashida a hook breaks (unligate) its word's extra
	width; then the line's natural width again. */
void PtsGlueLine(const PtsModifierStack& stack, PtsSolverLine& line, const PtsLineContext& ctx);

/** The modifiers' Rag, Align and Pins on a light line, as PtsEvaluateLine
	calls them: rag settings and align onto it, the pins after groups.
	Align is asked for when a Pins reads it (PtsLightLine::GetAlign), after
	the Rag hooks, and after the Pins if withAlign and none did: for a line
	built, whose align places it. */
void PtsLightHooks(const PtsModifierStack& stack, PtsLightLine& light, const PtsLineContext& ctx,
				   std::vector<PtsPinGroup>& groups, bool withAlign = true);

/** The candidate's penalty with the modifiers' (BreakPenalty, told
	evaluation.ctx) onto evaluation, and whether that allows it. */
void PtsBreakPenalty(const PtsModifierStack& stack, const PtsBreakCandidate& candidate, PtsEvaluation& evaluation);

/** @return true if text[c] is the letter, as a letter anchor matches one:
	the code point there (a surrogate pair whole), its case folded unless
	matchCase. */
bool PtsIsLetter(const std::u16string& text, int c, char32_t letter, bool matchCase);

/** The span a line goes in: the slot's, as the modifiers' LineSpan narrow
	it, each from the one before.
	@param remaining IN the items still to be set, from the line's first. */
PtsSpan PtsLineSpan(const PtsModifierStack& stack, const PtsSpan& slot, const std::vector<PtsSolverItem>& remaining,
					const PtsLineContext& ctx);

/** Runs the modifiers' LineEnd on a tentative line.
	@return the next line's lineState: their results merged in order. */
PtsState PtsFinishLine(const PtsModifierStack& stack, const PtsEvaluation& evaluation);

/** Where the last Indent to Here on a tentative line is set: the x the
	paragraph's lines after it start at (PtsLineStart::indent), from its
	solution, which a line measured from totals doesn't have (PtsFastLines):
	one with an Indent to Here is built. engine.js's entry.indent.
	@return false if the line has none. */
bool PtsIndentAfter(const PtsEvaluation& evaluation, double& x);

/** @return true if a modifier in the stack has LineEnd: then setting a line
	needs the lines before it in its paragraph. */
bool PtsHasLineState(const PtsModifierStack& stack);

/** Runs the modifiers' PlaceLine on one chosen line, in order: its meta and shifts. */
void PtsPlaceLine(const PtsModifierStack& stack, PtsEvaluation& line);

/** Runs the modifiers' PlaceLine on each of a paragraph's lines, then their
	ParagraphEnd after its last line, with ctx as engine.js gives it: the
	last line's, with the line state it left.
	@param lines IN the paragraph's lines, solved, in order.
	@param before IN the state the paragraph started with.
	@return the next paragraph's state: their results merged over before, so
		a paragraph whose modifiers have no ParagraphEnd passes it on. In
		engine.js, where every paragraph has the same stack, the results
		replace it, which comes to the same. */
PtsState PtsFinishParagraph(const PtsModifierStack& stack, std::vector<PtsEvaluation> lines, const PtsState& before);

/** @return true if a modifier in the stack has ParagraphEnd: then setting
	its lines needs the paragraphs before. A modifier that reads ctx.state
	is taken to have one, as all the demo's do. */
bool PtsHasParagraphState(const PtsModifierStack& stack);

/** The single-line composer's choice among a line's possible ends, in
	order: the longest allowed break that fits, or the allowed one before it,
	whichever costs less with its penalty. A forbidden break is still taken
	if no other fits. Ends inside a word (isInside: between Hangul
	syllables) are taken only when no word fits, or when that line stretches
	past the tolerance and the longest allowed one inside the next word
	costs less: engine.js's bestLine. With pushIn, a line that fits by
	shrinking is kept over the one before.
	@param count IN how many ends there are.
	@param naturalWidth IN the natural width of the line up to end n, to
		guess where to start looking.
	@param width IN the span's width.
	@param evaluate IN the tentative line up to end n.
	@param isInside IN whether end n is inside a word; none are if null.
	@param tolerance IN TeX's \tolerance, for the line's glue.
	@param pushIn IN Push In First (PtsParagraph::pushIn).
	@return the chosen end's index, or -1 if none fits.
*/
int PtsBestLine(int count, const std::function<double(int)>& naturalWidth, double width,
				const std::function<const PtsEvaluation&(int)>& evaluate,
				const std::function<bool(int)>& isInside = nullptr, double tolerance = 200, bool pushIn = false);

/** Punctuation's aki dropped at a line's edges (plan-scripts.md, R.5;
	engine.js's makeLine, headTrimOf and endWays), by justification.cjk: an
	opening bracket starting the line, by lineHead, its item narrower and its
	ink moved back (PtsSolverItem::inkShift); and punctuation ending it, not
	before a hyphen, set the widest way that fits with the line's word
	spaces shrunk as far as they may, as glued (JLReq 3.8.3), else the
	narrowest: keeping its aki, dropping it (a middle dot both its quarters,
	its ink moved back), or a comma or full stop hanging (all its width), by
	lineEnd and hang. The demo makes a twin candidate for each way and
	allows only that one (endsAsAllowed); here it's chosen as the line is
	built. Not for a line a modifier's lead starts.
	@param items IN-OUT the line's items, then its tail.
	@param hyphenated IN its tail is a hyphen.
	@param first IN it starts the paragraph.
	@param span IN the span it's set in.
	@return true if any item was trimmed. */
bool PtsTrimLineEdges(std::vector<PtsSolverItem>& items, bool hyphenated, bool first, const PtsSpan& span,
					  const PtsJustification& justification, const PtsModifierStack& stack, const PtsLineContext& ctx);

/** Sets the width of each tab on the line (PtsSolverItem::isTab) from its
	tab stops (line.tabs), at natural spacing from the span's start, and pins
	each tab, required, where it is then, and the line's start at the span's
	(line.tabPins), as InDesign sets tabs (plan-typesetting.md 2.3): each
	goes to the first stop past where it starts (past every stop, the next
	of the left stops interval apart) that the text after it, up to the next
	tab or the line's end, fits before, which then starts there, ends there,
	or has its middle or its first alignOn there, as the stop aligns. A tab
	no stop in the span takes is a space as wide as its font's (unit), with
	no pin; one ending the line, trailing as spaces, has no width. PtsMakeLine
	and PtsGlueLine call it, after glue too, which may change natural. On a
	line with tabs, PtsEvaluateLine makes the modifiers' required pins
	preferred, so one that contradicts the tabs' is dropped. Without tabs, it
	does nothing. */
void PtsSetTabs(PtsSolverLine& line);

/** InDesign's Hyphenation Zone, in ragged text, which both its composers
	keep, though its documentation gives it to the single-line one only
	(indesign-quirks.md): whether a line set as line, the one ending before a word,
	is short by less than zone, so the word isn't hyphenated. It is ragged if
	its spacing took less than half the room it was short by at natural
	spacing: a justified line takes it all, and has no zone.
	@param line IN the line ending before the word, solved.
	@param zone IN the zone, in points; 0 for none. */
bool PtsInHyphenationZone(const PtsEvaluation& line, double zone);

/** One of a paragraph's lines, as the paragraph composer chose it. Its first
	item is the previous line's end. */
struct PtsBreak
{
	/** The slot it is set in: a tile of one of the paragraph's rows. */
	int slot = 0;
	/** The item after its last. */
	int end = 0;
	/** The span it is set in: its slot's, narrowed by LineSpan. */
	PtsSpan span;
};

/** What the paragraph composer asks about a paragraph. Positions are item
	indices, from 0 to count; a line goes from a position to one of its ends,
	in a slot. Slots are counted from 0, the paragraph's first. */
struct PtsParagraph
{
	int count = 0;
	/** The ends a line from a position may have, in order. */
	std::function<std::vector<int>(int from)> ends;
	/** The natural width of a line, to guess where to start looking. */
	std::function<double(int from, int end)> naturalWidth;
	/** The span of a line from a position in a slot, as the line with that
		index and line state (PtsLineSpan). */
	std::function<PtsSpan(int from, int slot, const PtsLineStart& at)> span;
	/** The tentative line from a position to an end, in a slot's span, as the
		line with that index and line state. */
	std::function<PtsEvaluation(int from, int end, int slot, const PtsSpan& span, const PtsLineStart& at)> evaluate;
	/** The next line's line state after a tentative line (PtsFinishLine);
		none if null. */
	std::function<PtsState(const PtsEvaluation& evaluation)> finish;
	/** The slot after a line ending at end in slot: the next one, or the
		next row's first after a forced line break. */
	std::function<int(int slot, int end)> next;
	/** True if a slot nothing fits in may be left empty, the line going in
		the next slot. */
	std::function<bool(int slot)> maySkip;
	/** The slot after a slot left empty, for a line from a position; it
		must be greater than slot. Null: slot + 1. */
	std::function<int(int slot, int from)> skip;
	/** Whether a tentative line may go in the slot it was fitted in, and
		where: in another slot, *to, when it is taller than the slot's row was
		asked for, as the line height retry (plan.md) does; it is then fitted
		again there. Null: every line goes in its slot.
		@return false if it may not go in slot at all.
	*/
	std::function<bool(int slot, int from, int end, int* to)> refit;
	/** Where a line ends that fits nowhere, in a span whose slot can't be
		left empty. After from. */
	std::function<int(int from, const PtsSpan& span)> overflow;
	/** Whether a line ending at end ends at a hyphen; none do if null. */
	std::function<bool(int end)> isHyphen;
	/** Whether end is inside a word, between two Hangul syllables, which
		ends(from) may give: a line ends there only when its first word
		doesn't fit, or every line from its start stretches past the
		tolerance (engine.js's inside breaks). None are if null. */
	std::function<bool(int end)> isInside;
	/** Whether the line ending at end in slot is the last of its parcel (a
		column or a frame), the next line going in another or overset: with
		Hyphenate Across Column off, such a line never ends at a hyphen, as in
		Adobe's composers (plan-parity.md 3.7, probe H1). Asked per node, for
		the slot the line is tried in, not in the evaluation, which nodes in
		other slots share. None is if null. */
	std::function<bool(int slot, int end)> endsParcel;
	/** Hyphenated lines in a row at most; 0 for no limit. */
	int hyphenLimit = 0;
	/** The Hyphenation Zone, in points (PtsInHyphenationZone); 0 for none. */
	double hyphenationZone = 0.0;
	/** TeX's \tolerance. */
	double tolerance = 200;
	/** Push in first (JLReq 3.8.2, InDesign's Push In First): the longest
		allowed line that fits by shrinking is the only one tried, nothing
		pushed out to the next line. engine.js's cjk.adjust "push-in-first". */
	bool pushIn = false;
	/** The first line's index and line state: not the paragraph's first
		line if composing starts later in it. */
	PtsLineStart start;
	/** Whether a tentative line is the same from any slot with the same span
		and as any line but the first, given its line state: no hook reads a
		line's index or baseline (PtsSharesAcrossLines). The paragraph
		composer then evaluates it once for the nodes at its position. */
	bool sharesAcrossLines = false;
};

/** @return true if no modifier in the stack reads a line's index or
	baseline while lines are composed: each is a built-in one known not to,
	by a list. A modifier from a user's file may, so it turns sharing off. */
bool PtsSharesAcrossLines(const PtsModifierStack& stack);

/** The paragraph composer: Knuth and Plass's total-fit line breaking, as in
	TeX. Finds the breaks with the least total demerits over the paragraph.
	Nodes are breaks reached in a given slot, as a given line, with a given
	run of hyphenated lines, fitness and line state, since all of them change
	what the next line can be. A hyphenated line after another costs TeX's
	\doublehyphendemerits more, a last line after one \finalhyphendemerits.
	@return the lines, or none if no breaks reach the paragraph's end.
*/
std::vector<PtsBreak> PtsBreakParagraph(const PtsParagraph& paragraph);

/** @return true if a modifier in the stack has StyleRuns. */
bool PtsHasStyleRuns(const PtsModifierStack& stack);

/** Each modifier's StyleRuns in order, each on the runs before it, as
	engine.js does. What a modifier's runs leave out keeps the runs' before
	it: text no run covers, and a run's size or leading left at 0. Runs with
	the same size and leading side by side are joined.
	@param given IN the text's own runs, covering its length characters in order.
	@return runs covering the text in order, each with a size and leading.
*/
std::vector<PtsStyleRun> PtsRestyleRuns(const PtsModifierStack& stack, const std::vector<PtsStyleRun>& given, int length,
										const PtsLineContext& ctx);

#endif // __PtsEngine_h__
// End, PtsEngine.h.
