//========================================================================================
//
//  Glue and pins → item positions: the C++ port of the demo's solver.js.
//
//========================================================================================

#ifndef __PtsSolver_h__
#define __PtsSolver_h__

#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

/*	Plain C++ with no InDesign types, so it builds and is tested outside
	InDesign (indesign/tests). It follows solver.js line for line; see there,
	and plan.md, for the model.

	Expansions are the line's flexible parts: a natural width and how far it
	may shrink or stretch, placed after an item. They may contain items that
	move with them: a word space contains its space glyphs, a scaled glyph
	contains itself, letterspacing contains nothing. An expansion has one or
	more parts, each with a priority: lower priorities shrink and stretch
	first, so word spaces can be used before letterspacing, as in InDesign.

	A line has points that can be pinned: its start, the center of each
	expansion, the center of each visible item, and its end. Pins split the
	line into segments; each segment between two pins stretches or shrinks
	its own expansions to its pinned length.
*/

/** No limit to a shrink or stretch. */
const double kPtsInfinity = std::numeric_limits<double>::infinity();

/** InDesign's flush space (kTextChar_FlushSpace): its run of spaces takes all
	the stretch of a justified line, and a justified last line with one is
	justified (engine.js's FLUSH_SPACE). */
const char32_t kPtsFlushSpace = 0x2001;

/** Cost of each preferred group that had to be dropped, unless its pins
	have a dropCost. Spaces that may overstretch (Justify's) go past their
	stretch only until that's as bad as dropping the pins, or their limit;
	further, the pins are dropped (solver.js's DROPPED_PENALTY). */
const double kPtsDroppedPenalty = 1e6;

/** Ragged lines cost by the room they leave, as Adobe's Paragraph Composer
	sets them: their demerits, (10 + cost)^2, grow as the square of the room,
	100 (1 + (room / kPtsRagRoom)^2), so a line leaving 20 points costs as
	much more as a hyphen at the usual penalty, 50 (solver.js's RAG_ROOM;
	fitted to InDesign's breaks with tests/break-probe.mjs): in points,
	whatever the size or measure, as theirs are. A modifier may set PtsSolverLine::ragZone, points of
	room the line may leave at that cost: room past it costs more, steeply,
	100 at one zone's width past it. It may also set PtsSolverLine::ragTarget,
	the room the line should leave: the cost is then for the distance from it,
	either way: 100 at the room between it and a wider zone. */
const double kPtsRagRoom = 4.0;

/** Punctuation's aki (JLReq 3.9; plan-scripts.md, R.4): its class, and the
	space beside its ink in its advance, before and after it, which the
	font's halt feature takes out (PtsAkiOf). engine.js's item.aki. */
struct PtsAki
{
	/** Opening brackets (cl-01), closing brackets (cl-02), middle dots
		(cl-05), full stops (cl-06) and commas (cl-07); kNone for the rest. */
	enum Class { kNone, kOpen, kClose, kDot, kStop, kComma };
	Class cls = kNone;
	double before = 0.0;
	double after = 0.0;
};

/** An item of a line, as the solver needs it. */
struct PtsSolverItem
{
	double width = 0.0;
	bool isSpace = false;
	/** An anchored object, not a glyph: no letter spacing beside it, no glyph
		scaling (PtsMakeLine); plan.md's box item. The solver doesn't read it. */
	bool isBox = false;
	/** Its character's index in the paragraph's text (PtsLineContext::text),
		for modifiers; the solver doesn't read it. */
	int charIndex = -1;
	/** Its font's space width, the unit letter spacing after it is measured
		in (PtsMakeLine); the solver doesn't read it. */
	double unit = 0.0;
	/** Its font size in points, the em kashida's limit is in (PtsMakeLine);
		the solver doesn't read it. */
	double size = 0.0;
	/** A letter in a joining script (Arabic): no letter spacing between two
		of them (PtsMakeLine). The solver doesn't read it. */
	bool joining = false;
	/** A letter of a script whose letters hang from a headline (Devanagari,
		Bengali, Gurmukhi): no letter spacing between two of them, which would
		cut the headline (PtsMakeLine). The solver doesn't read it. */
	bool headline = false;
	/** The gap before it, in a script written without spaces (Thai): kWordGap
		where a line may break between two words (PtsWordBreakAt), kClusterGap
		between two clusters inside a word; an expansion with wordGap's limit
		(PtsMakeLine). kHeadlineGap between two syllables of Devanagari,
		Bengali or Gurmukhi the headline joins (PtsItem::headlineJoin): an
		expansion that only a modifier stretches. kCjkGap between two kanji
		or kana, kMixedBefore between a kanji or kana and a Latin letter or
		digit after it, kMixedAfter the other way round (plan-scripts.md,
		R.3; engine.js's gapItems). The solver doesn't read it. */
	enum Gap { kNoGap, kWordGap, kClusterGap, kHeadlineGap, kCjkGap, kMixedBefore, kMixedAfter };
	Gap gap = kNoGap;
	/** Its aki, if it's punctuation with some: a gap beside it on the line
		shrinks by up to it (PtsMakeLine). The solver doesn't read it. */
	PtsAki aki;
	/** How far its ink moves from where its glyphs would start, left
		negative: an opening bracket starting a line, or a middle dot ending
		one, with its aki before dropped (PtsEvaluateTile; engine.js's dx).
		The solver doesn't read it; PtsLineFitter draws by it. */
	double inkShift = 0.0;
	/** A kashida may go before it: it starts a letter at its word's kashida
		point (PtsKashidaPoints), a join a tatweel may go in, not inside a
		ligature. The solver doesn't read it. */
	bool kashida = false;
	/** It's its word's other join, the one it takes while the ligature its
		best is inside is kept (space.fallback). */
	bool kashidaFallback = false;
	/** Its word's best join is before it, inside a ligature a typed tatweel
		parts (Plex's fa-yeh): a kashida goes there that stretches only if a
		modifier breaks the ligature (space.ligature), the word then
		ligatureWidth wider. Not a kashida. The solver doesn't read them. */
	bool ligatureKashida = false;
	double ligatureWidth = 0.0;
	/** A tab: a box (isBox) whose width PtsSetTabs sets from the line's tab
		stops. The solver doesn't read it. */
	bool isTab = false;
	/** A flush space (isSpace): its run of spaces takes all the stretch of a
		justified line (WordSpaces). The solver doesn't read it. */
	bool flush = false;
	/** A right indent tab: a tab whose stop is the span's end, aligned right,
		whatever the tab stops. */
	bool tabToEnd = false;
	/** Its character, for a tab stop that aligns on one; 0 if not known.
		The solver doesn't read it. */
	char32_t character = 0;
};

/** One way an expansion may change, after its primary one. */
struct PtsExpansionPart
{
	double priority = 0.0;
	double shrink = 0.0;
	double stretch = 0.0;
};

/** How far the paragraph's justification settings let an expansion shrink
	and stretch. The solver doesn't read them; modifiers that justify copy
	them into the expansion (PtsApplyLimits). */
struct PtsExpansionLimits
{
	bool set = false;
	double shrink = 0.0;
	double stretch = 0.0;
	std::vector<PtsExpansionPart> more;
};

/** A flexible part of a line, after item `after`, holding the `count` items
	after it. */
struct PtsExpansion
{
	/** A word space, letter spacing, a glyph's own; a word space a modifier
		took for one between sentences; fixed space after a line's lead; a
		lengthened Arabic join; a space a modifier fixed, as French punctuation
		spacing does before ; ! ?; a run of spaces with a flush space, taking
		all the stretch; a gap between two words, or clusters, of Thai; a
		headline join, Devanagari's; Japanese–Western spacing, a gap between
		two kanji or kana; punctuation's aki, shrinking. The solver doesn't read it. */
	enum Kind { kSpace, kLetter, kGlyph, kSentence, kIndent, kKashida, kFixed, kFlush, kWord, kCluster, kHeadline, kMixed, kCjk, kAki };

	int after = 0;
	int count = 0;
	Kind kind = kSpace;
	double natural = 0.0;
	double shrink = 0.0;
	double stretch = 0.0;
	double priority = 0.0;
	std::vector<PtsExpansionPart> more;
	/** May stretch past its stretch, as TeX's glue does. */
	bool overstretch = false;
	/** On a line that stretches, the last in the text (by charIndex) of a
		segment's expansions that gather takes all its stretch, what every
		expansion there would have taken; the line costs as if it didn't
		(space.gather: the Kashida modifier's Lengthen). */
	bool gather = false;
	/** Its stretch without limit costs nothing, as TeX's fil glue: a flush
		space's (engine.js's fill). */
	bool fill = false;
	PtsExpansionLimits limits;
	/** Where it is in the paragraph's text: the character after it, as
		glue sees it (space.char); -1 before a hyphen or lead. The engine
		sets it; the solver reads it only to find the last that gathers. */
	int charIndex = -1;
	/** A letter gap's unit, the space width of the letter before it, as
		glue sees it (space.unit); 0 for others. The solver doesn't read it. */
	double unit = 0.0;
	/** A kashida's letter's size in points, which a modifier gives it a
		limit in ems by (the Kashida modifier); 0 for others. The solver doesn't read it. */
	double em = 0.0;
	/** A kashida inside a ligature (PtsSolverItem::ligatureKashida): how
		much wider its word is unligated, space.ligature.width; and whether
		a modifier breaks it (space.unligate), its natural width then that,
		so its tatweel grows from nothing. The solver doesn't read them. */
	bool ligature = false;
	double ligatureWidth = 0.0;
	bool unligate = false;
	/** A kashida at its word's other join (space.fallback). */
	bool fallback = false;
};

/** A point of the line pinned to an x. */
struct PtsPin
{
	/** kSpace and kLetter are anchors, as modifiers give them: the engine
		turns each into a pin on the word space or item it holds
		(PtsEvaluateLine); the solver holds neither. */
	enum At { kStart, kEnd, kExpansion, kItem, kSpace, kLetter };

	At at = kStart;
	/** The expansion or item, for kExpansion and kItem. */
	int index = 0;
	/** For an anchor: the share of the line's natural width whose nearest
		word space, or letter, it holds. */
	double near = 0.0;
	/** For kLetter: the letter, a code point (one outside the Basic
		Multilingual Plane, such as an emoji, whole), and whether its case
		must match. */
	char32_t letter = 0;
	bool matchCase = false;
	double x = 0.0;
	bool required = false;
	/** What dropping its group costs, the highest in the group: NaN for
		kPtsDroppedPenalty, 0 for a pin held only if it fits. */
	double dropCost = std::numeric_limits<double>::quiet_NaN();
	/** How bad its group's spaces may overstretch before the group is
		dropped, the highest in the group: NaN for its dropCost. Dropping it
		still costs its dropCost, and a line kept past that costs no more. */
	double limit = std::numeric_limits<double>::quiet_NaN();

	/** @return kTrue if both pin the same point, wherever to. */
	bool SamePoint(const PtsPin& other) const;
};

/** Pins kept or dropped together: one modifier's, or one it marked alone. */
typedef std::vector<PtsPin> PtsPinGroup;

/** The span a line goes in. */
struct PtsSpan
{
	double x0 = 0.0;
	double x1 = 0.0;
};

/** A tab stop: where the text after a tab goes, as InDesign's Tabs panel
	sets it. */
struct PtsTabStop
{
	/** What goes at the stop: the text's start, middle or end (up to the
		next tab or the line's end), or the first alignOn in it (InDesign's
		Align to Decimal), its end if it has none. */
	enum Align { kLeft, kCenter, kRight, kChar };

	/** From the tabs' origin, in points. */
	double position = 0.0;
	Align align = kLeft;
	char32_t alignOn = U'.';
	/** What fills the tab up to the stop, repeated: InDesign's Leader;
		empty for none. */
	std::u32string leader;
};

/** A paragraph's tab stops. */
struct PtsTabs
{
	/** In order of position. */
	std::vector<PtsTabStop> stops;
	/** After the last stop, left stops this far apart, from the origin; 0 for none. */
	double interval = 36.0;
	/** The left indent (the start side's), from the origin: a left stop too,
		as InDesign has, for a hanging first line. */
	double indent = 0.0;
	/** Where positions are from, on the line's x axis: the frame's edge. */
	double origin = 0.0;
};

/** A line to solve. */
struct PtsSolverLine
{
	std::vector<PtsSolverItem> items;
	std::vector<PtsExpansion> expansions;
	PtsSpan span;
	/** Width from the first item to the last visible one, at natural spacing. */
	double naturalWidth = 0.0;
	/** Its paragraph's tab stops, if it has a tab (PtsSetTabs); null if not. */
	std::shared_ptr<const PtsTabs> tabs;
	/** Required pins on the item after each tab, at its stop (PtsSetTabs):
		the solver's, with the modifiers'. */
	PtsPinGroup tabPins;
	/** Each tab whose stop has a leader: its item and the leader. */
	std::vector<std::pair<int, std::u32string>> leaders;
	/** Where a line no pin holds goes: 0 at the span's start, 1 at its end. */
	double align = 0.0;
	/** Points of room it may leave unused at the usual ragged cost, as a
		modifier's rag gave it; NaN if none did. */
	double ragZone = std::numeric_limits<double>::quiet_NaN();
	/** Points of room it should leave, as a modifier's rag gave it; NaN
		if none did. */
	double ragTarget = std::numeric_limits<double>::quiet_NaN();
	/** Whether a paragraph's last line has the ragged cost too, as a
		modifier's rag gave it (lastLine). */
	bool ragLastLine = false;
	/** Items at its start that a modifier set (LineStart), not the text's;
		the solver doesn't read it. */
	int lead = 0;
	/** Items a modifier set at its end (LineStart's text at "end"), after
		its last visible item, before trailing spaces; the solver doesn't
		read it. */
	int tail = 0;
	/** Its baseline, for modifiers: the wax line's composition y in InDesign. */
	double baseline = 0.0;
};

/** What a line's layout costs. */
struct PtsCost
{
	double total = 0.0;
	double glue = 0.0;
	double ragged = 0.0;
	double dropped = 0.0;
};

/** A solved line. */
struct PtsSolution
{
	bool feasible = false;
	/** The items' x positions. */
	std::vector<double> xs;
	/** Each expansion's width. */
	std::vector<double> widths;
	/** How much each expansion's parts changed, by expansion, then part. */
	std::vector<std::vector<double>> parts;
	std::vector<PtsPin> kept;
	std::vector<PtsPin> dropped;
	/** Each glued segment's expansion width over its natural width. */
	std::vector<double> ratios;
	PtsCost cost;
	/** TeX's class: 0 tight, 1 decent, 2 loose, 3 very loose. */
	int fitness = 1;
	/** Solved in the order its items read on the page (PtsSolveVisually). */
	bool visual = false;
};

/** One space expansion per run of spaces between the first and last visible
	item, its natural width the spaces' widths × desired.
*/
std::vector<PtsExpansion> PtsFindExpansions(const std::vector<PtsSolverItem>& items, double desired = 1.0);

/** @return the key that orders the expansion's center along the line. */
double PtsExpansionKey(const PtsExpansion& expansion);

/** Solves a line.
	@param line IN the line.
	@param groups IN the pins from each modifier, in stack order. Required
		pins all apply; each group's preferred pins are kept or dropped
		together.
	@param isLastLine IN leaves out the ragged cost, unless line.ragLastLine.
	@return the positions and cost.
*/
PtsSolution PtsSolve(const PtsSolverLine& line, const std::vector<PtsPinGroup>& groups, bool isLastLine = false);

/** What a run of a line's expansions adds up to, as the solver's model
	has them (plan-performance.md 5.6; fast.js's Sums): what PtsFastLines
	keeps running totals of, so a tried line is solved without building it. */
struct PtsSums
{
	/** Natural widths, and the widths of the items they hold. */
	double natural = 0.0;
	double held = 0.0;
	/** Each part's shrink, at least 0 and, in an expansion holding items, at
		most what's left of its natural width; each part's stretch, at least
		0, those without limit left out. */
	double shrink = 0.0;
	double stretch = 0.0;
	/** How many stretch without limit, and how many of those are fill. */
	double infinite = 0.0;
	double fill = 0.0;
	/** How many may overstretch, and their natural widths and stretch. */
	double soft = 0.0;
	double softNatural = 0.0;
	double softStretch = 0.0;
	/** Word spaces' natural widths and stretch (kSpace, kSentence), for
		PtsLightLine. */
	double spaceNatural = 0.0;
	double spaceStretch = 0.0;
	/** How many gather. */
	double gather = 0.0;
	/** Shrink and stretch as glue left them, which hooks see (PtsLightLine);
		stretch without limit left out. */
	double rawShrink = 0.0;
	double rawStretch = 0.0;

	/** Adds f of other. */
	void Add(const PtsSums& other, double f = 1.0);
	/** @return this less other. */
	PtsSums Less(const PtsSums& other) const;
};

/** One expansion's sums.
	@param held IN the widths of the items it holds. */
PtsSums PtsSumsOf(const PtsExpansion& expansion, double held);

/** A point of a line known by its sums, as an anchor pin holds it: id the
	same for pins on the same point, key ordering it along the line among
	other anchors (start is below every key, end above), pos its natural x
	from the line's first item, sums those of the expansions before it and
	half of its own. */
struct PtsSumsPoint
{
	int id = 0;
	double key = 0.0;
	double pos = 0.0;
	PtsSums sums;
};

/** PtsSolve for a line known by its sums, without its items: what PtsSolve
	gives its feasible, cost, fitness and dropped pins, without positions.
	@param total IN the line's expansions' sums.
	@param natural IN its natural width.
	@param groups IN pins on its start, its end, or anchors (kSpace,
		kLetter); no others.
	@param pointOf IN an anchor pin as a point; false for one with nothing to hold.
	@param line IN only its span, ragZone, ragTarget and ragLastLine are read.
	@param isLastLine IN as PtsSolve's. */
PtsSolution PtsSolveSums(const PtsSums& total, double natural, const std::vector<PtsPinGroup>& groups,
						 const std::function<bool(const PtsPin& pin, PtsSumsPoint& point)>& pointOf,
						 const PtsSolverLine& line, bool isLastLine);

#endif // __PtsSolver_h__
// End, PtsSolver.h.
