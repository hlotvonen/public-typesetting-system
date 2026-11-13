//========================================================================================
//
//  Arabic joining, and where Arabic text may be lengthened by kashida: the
//  demo's arabic.js.
//
//========================================================================================

#ifndef __UtxArabic_h__
#define __UtxArabic_h__

#include <functional>
#include <string>
#include <vector>

/*	Plain C++ with no InDesign types, like UtxEngine. The table is arabic.js's,
	from Unicode 18.0's ArabicShaping.txt.
*/

/** Arabic joining groups: a letter's basic shape. */
enum UtxJoiningGroup
{
	kUtxGroupNone,
	kUtxGroupAfricanFeh,
	kUtxGroupAfricanNoon,
	kUtxGroupAfricanQaf,
	kUtxGroupAin,
	kUtxGroupAlef,
	kUtxGroupBeh,
	kUtxGroupBurushaskiYehBarree,
	kUtxGroupDal,
	kUtxGroupFarsiYeh,
	kUtxGroupFeh,
	kUtxGroupGaf,
	kUtxGroupHah,
	kUtxGroupHeh,
	kUtxGroupHehGoal,
	kUtxGroupKaf,
	kUtxGroupKashmiriYeh,
	kUtxGroupKnottedHeh,
	kUtxGroupLam,
	kUtxGroupMeem,
	kUtxGroupNoon,
	kUtxGroupNya,
	kUtxGroupQaf,
	kUtxGroupReh,
	kUtxGroupRohingyaYeh,
	kUtxGroupSad,
	kUtxGroupSeen,
	kUtxGroupStraightWaw,
	kUtxGroupSwashKaf,
	kUtxGroupTah,
	kUtxGroupTehMarbuta,
	kUtxGroupTehMarbutaGoal,
	kUtxGroupThinYeh,
	kUtxGroupVerticalTail,
	kUtxGroupWaw,
	kUtxGroupYeh,
	kUtxGroupYehBarree,
	kUtxGroupYehWithTail
};

/** A character's joining type: 'D' dual, 'R' right, 'L' left, 'C' join
	causing, 'U' non-joining, 'T' transparent. Characters not in the table
	are transparent if they're marks or format characters, else non-joining. */
char UtxJoiningType(char32_t character);

/** A character's joining group; kUtxGroupNone if it has none. */
UtxJoiningGroup UtxJoiningGroupOf(char32_t character);

/** Where a word may take kashida (arabic.js's kashidaPoints). */
struct UtxKashidaPoint
{
	/** The UTF-16 index of the letter after the join: kashida goes just
		before it, after the letter before and its marks. */
	int charIndex = 0;
	/** 1 best to 6 worst: after seen or sad; before a final teh marbuta, heh,
		hah or dal; before a final alef, tah, lam, kaf or gaf; before a medial
		beh-like letter followed by reh or yeh; before a final waw, reh, ain,
		qaf or feh; any other join. */
	int priority = 6;
	/** The word it's in: its letters and their marks, from start to end. */
	int start = 0;
	int end = 0;
};

/** The text's kashida points, in order: at most one per word, its best,
	the last of equals. Never between lam and alef. allowed(charIndex):
	whether the font lets a kashida go there (not inside a ligature or a
	contextual form); a word whose best join isn't allowed takes its next
	best. */
std::vector<UtxKashidaPoint> UtxKashidaPoints(const std::u16string& text,
											  const std::function<bool(int)>& allowed = nullptr);

/** A word's joins a kashida may go at, best first: by priority, the last of
	equals first. The first of them allowed is UtxKashidaPoints's. */
struct UtxKashidaWord
{
	int start = 0;
	int end = 0;
	std::vector<UtxKashidaPoint> joins;
};

/** The text's words that have a join a kashida may go at, in order. */
std::vector<UtxKashidaWord> UtxKashidaWords(const std::u16string& text);

#endif // __UtxArabic_h__

// End, UtxArabic.h.
