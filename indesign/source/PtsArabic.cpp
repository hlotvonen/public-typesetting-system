//========================================================================================
//
//  Arabic joining and kashida points: the demo's arabic.js.
//
//========================================================================================

#include "PtsArabic.h"

#include <algorithm>

#include "PtsUnicode.h"

namespace
{
	struct Range
	{
		char32_t from;
		char32_t to;
		char type;
		PtsJoiningGroup group;
	};

	/** Generated from arabic.js's TABLE: the ranges in order. */
	const Range kTable[] = {
		{0x0600, 0x0605, 'U', kPtsGroupNone},
		{0x0608, 0x0608, 'U', kPtsGroupNone},
		{0x060B, 0x060B, 'U', kPtsGroupNone},
		{0x0620, 0x0620, 'D', kPtsGroupKashmiriYeh},
		{0x0621, 0x0621, 'U', kPtsGroupNone},
		{0x0622, 0x0623, 'R', kPtsGroupAlef},
		{0x0624, 0x0624, 'R', kPtsGroupWaw},
		{0x0625, 0x0625, 'R', kPtsGroupAlef},
		{0x0626, 0x0626, 'D', kPtsGroupYeh},
		{0x0627, 0x0627, 'R', kPtsGroupAlef},
		{0x0628, 0x0628, 'D', kPtsGroupBeh},
		{0x0629, 0x0629, 'R', kPtsGroupTehMarbuta},
		{0x062A, 0x062B, 'D', kPtsGroupBeh},
		{0x062C, 0x062E, 'D', kPtsGroupHah},
		{0x062F, 0x0630, 'R', kPtsGroupDal},
		{0x0631, 0x0632, 'R', kPtsGroupReh},
		{0x0633, 0x0634, 'D', kPtsGroupSeen},
		{0x0635, 0x0636, 'D', kPtsGroupSad},
		{0x0637, 0x0638, 'D', kPtsGroupTah},
		{0x0639, 0x063A, 'D', kPtsGroupAin},
		{0x063B, 0x063C, 'D', kPtsGroupGaf},
		{0x063D, 0x063F, 'D', kPtsGroupFarsiYeh},
		{0x0640, 0x0640, 'C', kPtsGroupNone},
		{0x0641, 0x0641, 'D', kPtsGroupFeh},
		{0x0642, 0x0642, 'D', kPtsGroupQaf},
		{0x0643, 0x0643, 'D', kPtsGroupKaf},
		{0x0644, 0x0644, 'D', kPtsGroupLam},
		{0x0645, 0x0645, 'D', kPtsGroupMeem},
		{0x0646, 0x0646, 'D', kPtsGroupNoon},
		{0x0647, 0x0647, 'D', kPtsGroupHeh},
		{0x0648, 0x0648, 'R', kPtsGroupWaw},
		{0x0649, 0x064A, 'D', kPtsGroupYeh},
		{0x066E, 0x066E, 'D', kPtsGroupBeh},
		{0x066F, 0x066F, 'D', kPtsGroupQaf},
		{0x0671, 0x0673, 'R', kPtsGroupAlef},
		{0x0674, 0x0674, 'U', kPtsGroupNone},
		{0x0675, 0x0675, 'R', kPtsGroupAlef},
		{0x0676, 0x0677, 'R', kPtsGroupWaw},
		{0x0678, 0x0678, 'D', kPtsGroupYeh},
		{0x0679, 0x0680, 'D', kPtsGroupBeh},
		{0x0681, 0x0687, 'D', kPtsGroupHah},
		{0x0688, 0x0690, 'R', kPtsGroupDal},
		{0x0691, 0x0699, 'R', kPtsGroupReh},
		{0x069A, 0x069C, 'D', kPtsGroupSeen},
		{0x069D, 0x069E, 'D', kPtsGroupSad},
		{0x069F, 0x069F, 'D', kPtsGroupTah},
		{0x06A0, 0x06A0, 'D', kPtsGroupAin},
		{0x06A1, 0x06A6, 'D', kPtsGroupFeh},
		{0x06A7, 0x06A8, 'D', kPtsGroupQaf},
		{0x06A9, 0x06A9, 'D', kPtsGroupGaf},
		{0x06AA, 0x06AA, 'D', kPtsGroupSwashKaf},
		{0x06AB, 0x06AB, 'D', kPtsGroupGaf},
		{0x06AC, 0x06AE, 'D', kPtsGroupKaf},
		{0x06AF, 0x06B4, 'D', kPtsGroupGaf},
		{0x06B5, 0x06B8, 'D', kPtsGroupLam},
		{0x06B9, 0x06BC, 'D', kPtsGroupNoon},
		{0x06BD, 0x06BD, 'D', kPtsGroupNya},
		{0x06BE, 0x06BE, 'D', kPtsGroupKnottedHeh},
		{0x06BF, 0x06BF, 'D', kPtsGroupHah},
		{0x06C0, 0x06C0, 'R', kPtsGroupTehMarbuta},
		{0x06C1, 0x06C2, 'D', kPtsGroupHehGoal},
		{0x06C3, 0x06C3, 'R', kPtsGroupTehMarbutaGoal},
		{0x06C4, 0x06CB, 'R', kPtsGroupWaw},
		{0x06CC, 0x06CC, 'D', kPtsGroupFarsiYeh},
		{0x06CD, 0x06CD, 'R', kPtsGroupYehWithTail},
		{0x06CE, 0x06CE, 'D', kPtsGroupFarsiYeh},
		{0x06CF, 0x06CF, 'R', kPtsGroupWaw},
		{0x06D0, 0x06D1, 'D', kPtsGroupYeh},
		{0x06D2, 0x06D3, 'R', kPtsGroupYehBarree},
		{0x06D5, 0x06D5, 'R', kPtsGroupTehMarbuta},
		{0x06DD, 0x06DD, 'U', kPtsGroupNone},
		{0x06EE, 0x06EE, 'R', kPtsGroupDal},
		{0x06EF, 0x06EF, 'R', kPtsGroupReh},
		{0x06FA, 0x06FA, 'D', kPtsGroupSeen},
		{0x06FB, 0x06FB, 'D', kPtsGroupSad},
		{0x06FC, 0x06FC, 'D', kPtsGroupAin},
		{0x06FF, 0x06FF, 'D', kPtsGroupKnottedHeh},
		{0x0750, 0x0756, 'D', kPtsGroupBeh},
		{0x0757, 0x0758, 'D', kPtsGroupHah},
		{0x0759, 0x075A, 'R', kPtsGroupDal},
		{0x075B, 0x075B, 'R', kPtsGroupReh},
		{0x075C, 0x075C, 'D', kPtsGroupSeen},
		{0x075D, 0x075F, 'D', kPtsGroupAin},
		{0x0760, 0x0761, 'D', kPtsGroupFeh},
		{0x0762, 0x0764, 'D', kPtsGroupGaf},
		{0x0765, 0x0766, 'D', kPtsGroupMeem},
		{0x0767, 0x0769, 'D', kPtsGroupNoon},
		{0x076A, 0x076A, 'D', kPtsGroupLam},
		{0x076B, 0x076C, 'R', kPtsGroupReh},
		{0x076D, 0x076D, 'D', kPtsGroupSeen},
		{0x076E, 0x076F, 'D', kPtsGroupHah},
		{0x0770, 0x0770, 'D', kPtsGroupSeen},
		{0x0771, 0x0771, 'R', kPtsGroupReh},
		{0x0772, 0x0772, 'D', kPtsGroupHah},
		{0x0773, 0x0774, 'R', kPtsGroupAlef},
		{0x0775, 0x0776, 'D', kPtsGroupFarsiYeh},
		{0x0777, 0x0777, 'D', kPtsGroupYeh},
		{0x0778, 0x0779, 'R', kPtsGroupWaw},
		{0x077A, 0x077B, 'D', kPtsGroupBurushaskiYehBarree},
		{0x077C, 0x077C, 'D', kPtsGroupHah},
		{0x077D, 0x077E, 'D', kPtsGroupSeen},
		{0x077F, 0x077F, 'D', kPtsGroupKaf},
		{0x0870, 0x0882, 'R', kPtsGroupAlef},
		{0x0883, 0x0885, 'C', kPtsGroupNone},
		{0x0886, 0x0886, 'D', kPtsGroupThinYeh},
		{0x0887, 0x0888, 'U', kPtsGroupNone},
		{0x0889, 0x0889, 'D', kPtsGroupNoon},
		{0x088A, 0x088A, 'D', kPtsGroupHah},
		{0x088B, 0x088C, 'D', kPtsGroupTah},
		{0x088D, 0x088D, 'D', kPtsGroupGaf},
		{0x088E, 0x088E, 'R', kPtsGroupVerticalTail},
		{0x088F, 0x088F, 'D', kPtsGroupNoon},
		{0x0890, 0x0891, 'U', kPtsGroupNone},
		{0x08A0, 0x08A1, 'D', kPtsGroupBeh},
		{0x08A2, 0x08A2, 'D', kPtsGroupHah},
		{0x08A3, 0x08A3, 'D', kPtsGroupTah},
		{0x08A4, 0x08A4, 'D', kPtsGroupFeh},
		{0x08A5, 0x08A5, 'D', kPtsGroupQaf},
		{0x08A6, 0x08A6, 'D', kPtsGroupLam},
		{0x08A7, 0x08A7, 'D', kPtsGroupMeem},
		{0x08A8, 0x08A9, 'D', kPtsGroupYeh},
		{0x08AA, 0x08AA, 'R', kPtsGroupReh},
		{0x08AB, 0x08AB, 'R', kPtsGroupWaw},
		{0x08AC, 0x08AC, 'R', kPtsGroupRohingyaYeh},
		{0x08AD, 0x08AD, 'U', kPtsGroupNone},
		{0x08AE, 0x08AE, 'R', kPtsGroupDal},
		{0x08AF, 0x08AF, 'D', kPtsGroupSad},
		{0x08B0, 0x08B0, 'D', kPtsGroupGaf},
		{0x08B1, 0x08B1, 'R', kPtsGroupStraightWaw},
		{0x08B2, 0x08B2, 'R', kPtsGroupReh},
		{0x08B3, 0x08B3, 'D', kPtsGroupAin},
		{0x08B4, 0x08B4, 'D', kPtsGroupKaf},
		{0x08B5, 0x08B5, 'D', kPtsGroupQaf},
		{0x08B6, 0x08B8, 'D', kPtsGroupBeh},
		{0x08B9, 0x08B9, 'R', kPtsGroupReh},
		{0x08BA, 0x08BA, 'D', kPtsGroupYeh},
		{0x08BB, 0x08BB, 'D', kPtsGroupAfricanFeh},
		{0x08BC, 0x08BC, 'D', kPtsGroupAfricanQaf},
		{0x08BD, 0x08BD, 'D', kPtsGroupAfricanNoon},
		{0x08BE, 0x08C0, 'D', kPtsGroupBeh},
		{0x08C1, 0x08C1, 'D', kPtsGroupHah},
		{0x08C2, 0x08C2, 'D', kPtsGroupGaf},
		{0x08C3, 0x08C3, 'D', kPtsGroupAin},
		{0x08C4, 0x08C4, 'D', kPtsGroupAfricanQaf},
		{0x08C5, 0x08C6, 'D', kPtsGroupHah},
		{0x08C7, 0x08C7, 'D', kPtsGroupLam},
		{0x08C8, 0x08C8, 'D', kPtsGroupGaf},
		{0x08E2, 0x08E2, 'U', kPtsGroupNone},
	};

	const Range* Find(char32_t character)
	{
		const Range* end = kTable + sizeof(kTable) / sizeof(kTable[0]);
		const Range* found = std::upper_bound(kTable, end, character,
											  [](char32_t c, const Range& range) { return c < range.from; });
		if (found == kTable)
		{
			return nullptr;
		}
		--found;
		return character <= found->to ? found : nullptr;
	}

	bool JoinsAfter(char type)
	{
		return type == 'D' || type == 'L' || type == 'C';
	}

	bool JoinsBefore(char type)
	{
		return type == 'D' || type == 'R' || type == 'C';
	}

	bool In(PtsJoiningGroup group, std::initializer_list<PtsJoiningGroup> groups)
	{
		return std::find(groups.begin(), groups.end(), group) != groups.end();
	}

	struct Letter
	{
		int index;
		char type;
		PtsJoiningGroup group;
	};

	/** The word's joins a kashida may go at, best first; the word, ending
		at end, emptied. */
	void Finish(std::vector<Letter>& word, int end, std::vector<PtsKashidaWord>& words)
	{
		PtsKashidaWord found;
		found.start = word.empty() ? 0 : word[0].index;
		found.end = end;
		for (size_t k = 0; k + 1 < word.size(); k++)
		{
			const Letter& a = word[k];
			const Letter& b = word[k + 1];
			if (!JoinsAfter(a.type) || !JoinsBefore(b.type) || (a.group == kPtsGroupLam && b.group == kPtsGroupAlef))
			{
				continue;
			}
			const Letter* c = k + 2 < word.size() ? &word[k + 2] : nullptr;
			const bool bFinal = !(c != nullptr && JoinsAfter(b.type) && JoinsBefore(c->type));
			int priority = 6;
			if (In(a.group, {kPtsGroupSeen, kPtsGroupSad}))
			{
				priority = 1;
			}
			else if (bFinal)
			{
				if (In(b.group, {kPtsGroupTehMarbuta, kPtsGroupTehMarbutaGoal, kPtsGroupHeh, kPtsGroupHehGoal, kPtsGroupHah, kPtsGroupDal}))
				{
					priority = 2;
				}
				else if (In(b.group, {kPtsGroupAlef, kPtsGroupTah, kPtsGroupLam, kPtsGroupKaf, kPtsGroupSwashKaf, kPtsGroupGaf}))
				{
					priority = 3;
				}
				else if (In(b.group, {kPtsGroupWaw, kPtsGroupReh, kPtsGroupAin, kPtsGroupQaf, kPtsGroupAfricanQaf, kPtsGroupFeh,
									  kPtsGroupAfricanFeh}))
				{
					priority = 5;
				}
			}
			else if (In(b.group, {kPtsGroupBeh, kPtsGroupNoon, kPtsGroupAfricanNoon, kPtsGroupYeh, kPtsGroupFarsiYeh}) && c != nullptr &&
					 In(c->group, {kPtsGroupReh, kPtsGroupYeh, kPtsGroupFarsiYeh}))
			{
				priority = 4;
			}
			if (a.type == 'C' || b.type == 'C')
			{
				priority = 6; // next to a tatweel
			}
			PtsKashidaPoint point;
			point.charIndex = b.index;
			point.priority = priority;
			point.start = found.start;
			point.end = end;
			found.joins.push_back(point);
		}
		// Best first: by priority, the last of equals first.
		std::stable_sort(found.joins.begin(), found.joins.end(), [](const PtsKashidaPoint& x, const PtsKashidaPoint& y) {
			return x.priority < y.priority || (x.priority == y.priority && x.charIndex > y.charIndex);
		});
		if (!found.joins.empty())
		{
			words.push_back(found);
		}
		word.clear();
	}
}

char PtsJoiningType(char32_t character)
{
	const Range* range = Find(character);
	if (range != nullptr)
	{
		return range->type;
	}
	return PtsIsTransparent(character) ? 'T' : 'U';
}

PtsJoiningGroup PtsJoiningGroupOf(char32_t character)
{
	const Range* range = Find(character);
	return range != nullptr ? range->group : kPtsGroupNone;
}

std::vector<PtsKashidaWord> PtsKashidaWords(const std::u16string& text)
{
	std::vector<PtsKashidaWord> words;
	std::vector<Letter> word;
	for (size_t i = 0; i < text.size();)
	{
		int units = 1;
		const char32_t character = PtsCodePointAt(text, i, &units);
		const char type = PtsJoiningType(character);
		if (type == 'T')
		{
			// A mark stays with its letter; a mark alone isn't part of a word.
		}
		else if (type == 'U')
		{
			Finish(word, static_cast<int>(i), words);
		}
		else
		{
			word.push_back(Letter{static_cast<int>(i), type, PtsJoiningGroupOf(character)});
		}
		i += units;
	}
	Finish(word, static_cast<int>(text.size()), words);
	return words;
}

std::vector<PtsKashidaPoint> PtsKashidaPoints(const std::u16string& text, const std::function<bool(int)>& allowed)
{
	std::vector<PtsKashidaPoint> points;
	for (const PtsKashidaWord& word : PtsKashidaWords(text))
	{
		for (const PtsKashidaPoint& join : word.joins)
		{
			if (!allowed || allowed(join.charIndex))
			{
				points.push_back(join);
				break;
			}
		}
	}
	return points;
}

// End, PtsArabic.cpp.
