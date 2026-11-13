//========================================================================================
//
//  Arabic joining and kashida points: the demo's arabic.js.
//
//========================================================================================

#include "UtxArabic.h"

#include <algorithm>

#include "UtxUnicode.h"

namespace
{
	struct Range
	{
		char32_t from;
		char32_t to;
		char type;
		UtxJoiningGroup group;
	};

	/** Generated from arabic.js's TABLE: the ranges in order. */
	const Range kTable[] = {
		{0x0600, 0x0605, 'U', kUtxGroupNone},
		{0x0608, 0x0608, 'U', kUtxGroupNone},
		{0x060B, 0x060B, 'U', kUtxGroupNone},
		{0x0620, 0x0620, 'D', kUtxGroupKashmiriYeh},
		{0x0621, 0x0621, 'U', kUtxGroupNone},
		{0x0622, 0x0623, 'R', kUtxGroupAlef},
		{0x0624, 0x0624, 'R', kUtxGroupWaw},
		{0x0625, 0x0625, 'R', kUtxGroupAlef},
		{0x0626, 0x0626, 'D', kUtxGroupYeh},
		{0x0627, 0x0627, 'R', kUtxGroupAlef},
		{0x0628, 0x0628, 'D', kUtxGroupBeh},
		{0x0629, 0x0629, 'R', kUtxGroupTehMarbuta},
		{0x062A, 0x062B, 'D', kUtxGroupBeh},
		{0x062C, 0x062E, 'D', kUtxGroupHah},
		{0x062F, 0x0630, 'R', kUtxGroupDal},
		{0x0631, 0x0632, 'R', kUtxGroupReh},
		{0x0633, 0x0634, 'D', kUtxGroupSeen},
		{0x0635, 0x0636, 'D', kUtxGroupSad},
		{0x0637, 0x0638, 'D', kUtxGroupTah},
		{0x0639, 0x063A, 'D', kUtxGroupAin},
		{0x063B, 0x063C, 'D', kUtxGroupGaf},
		{0x063D, 0x063F, 'D', kUtxGroupFarsiYeh},
		{0x0640, 0x0640, 'C', kUtxGroupNone},
		{0x0641, 0x0641, 'D', kUtxGroupFeh},
		{0x0642, 0x0642, 'D', kUtxGroupQaf},
		{0x0643, 0x0643, 'D', kUtxGroupKaf},
		{0x0644, 0x0644, 'D', kUtxGroupLam},
		{0x0645, 0x0645, 'D', kUtxGroupMeem},
		{0x0646, 0x0646, 'D', kUtxGroupNoon},
		{0x0647, 0x0647, 'D', kUtxGroupHeh},
		{0x0648, 0x0648, 'R', kUtxGroupWaw},
		{0x0649, 0x064A, 'D', kUtxGroupYeh},
		{0x066E, 0x066E, 'D', kUtxGroupBeh},
		{0x066F, 0x066F, 'D', kUtxGroupQaf},
		{0x0671, 0x0673, 'R', kUtxGroupAlef},
		{0x0674, 0x0674, 'U', kUtxGroupNone},
		{0x0675, 0x0675, 'R', kUtxGroupAlef},
		{0x0676, 0x0677, 'R', kUtxGroupWaw},
		{0x0678, 0x0678, 'D', kUtxGroupYeh},
		{0x0679, 0x0680, 'D', kUtxGroupBeh},
		{0x0681, 0x0687, 'D', kUtxGroupHah},
		{0x0688, 0x0690, 'R', kUtxGroupDal},
		{0x0691, 0x0699, 'R', kUtxGroupReh},
		{0x069A, 0x069C, 'D', kUtxGroupSeen},
		{0x069D, 0x069E, 'D', kUtxGroupSad},
		{0x069F, 0x069F, 'D', kUtxGroupTah},
		{0x06A0, 0x06A0, 'D', kUtxGroupAin},
		{0x06A1, 0x06A6, 'D', kUtxGroupFeh},
		{0x06A7, 0x06A8, 'D', kUtxGroupQaf},
		{0x06A9, 0x06A9, 'D', kUtxGroupGaf},
		{0x06AA, 0x06AA, 'D', kUtxGroupSwashKaf},
		{0x06AB, 0x06AB, 'D', kUtxGroupGaf},
		{0x06AC, 0x06AE, 'D', kUtxGroupKaf},
		{0x06AF, 0x06B4, 'D', kUtxGroupGaf},
		{0x06B5, 0x06B8, 'D', kUtxGroupLam},
		{0x06B9, 0x06BC, 'D', kUtxGroupNoon},
		{0x06BD, 0x06BD, 'D', kUtxGroupNya},
		{0x06BE, 0x06BE, 'D', kUtxGroupKnottedHeh},
		{0x06BF, 0x06BF, 'D', kUtxGroupHah},
		{0x06C0, 0x06C0, 'R', kUtxGroupTehMarbuta},
		{0x06C1, 0x06C2, 'D', kUtxGroupHehGoal},
		{0x06C3, 0x06C3, 'R', kUtxGroupTehMarbutaGoal},
		{0x06C4, 0x06CB, 'R', kUtxGroupWaw},
		{0x06CC, 0x06CC, 'D', kUtxGroupFarsiYeh},
		{0x06CD, 0x06CD, 'R', kUtxGroupYehWithTail},
		{0x06CE, 0x06CE, 'D', kUtxGroupFarsiYeh},
		{0x06CF, 0x06CF, 'R', kUtxGroupWaw},
		{0x06D0, 0x06D1, 'D', kUtxGroupYeh},
		{0x06D2, 0x06D3, 'R', kUtxGroupYehBarree},
		{0x06D5, 0x06D5, 'R', kUtxGroupTehMarbuta},
		{0x06DD, 0x06DD, 'U', kUtxGroupNone},
		{0x06EE, 0x06EE, 'R', kUtxGroupDal},
		{0x06EF, 0x06EF, 'R', kUtxGroupReh},
		{0x06FA, 0x06FA, 'D', kUtxGroupSeen},
		{0x06FB, 0x06FB, 'D', kUtxGroupSad},
		{0x06FC, 0x06FC, 'D', kUtxGroupAin},
		{0x06FF, 0x06FF, 'D', kUtxGroupKnottedHeh},
		{0x0750, 0x0756, 'D', kUtxGroupBeh},
		{0x0757, 0x0758, 'D', kUtxGroupHah},
		{0x0759, 0x075A, 'R', kUtxGroupDal},
		{0x075B, 0x075B, 'R', kUtxGroupReh},
		{0x075C, 0x075C, 'D', kUtxGroupSeen},
		{0x075D, 0x075F, 'D', kUtxGroupAin},
		{0x0760, 0x0761, 'D', kUtxGroupFeh},
		{0x0762, 0x0764, 'D', kUtxGroupGaf},
		{0x0765, 0x0766, 'D', kUtxGroupMeem},
		{0x0767, 0x0769, 'D', kUtxGroupNoon},
		{0x076A, 0x076A, 'D', kUtxGroupLam},
		{0x076B, 0x076C, 'R', kUtxGroupReh},
		{0x076D, 0x076D, 'D', kUtxGroupSeen},
		{0x076E, 0x076F, 'D', kUtxGroupHah},
		{0x0770, 0x0770, 'D', kUtxGroupSeen},
		{0x0771, 0x0771, 'R', kUtxGroupReh},
		{0x0772, 0x0772, 'D', kUtxGroupHah},
		{0x0773, 0x0774, 'R', kUtxGroupAlef},
		{0x0775, 0x0776, 'D', kUtxGroupFarsiYeh},
		{0x0777, 0x0777, 'D', kUtxGroupYeh},
		{0x0778, 0x0779, 'R', kUtxGroupWaw},
		{0x077A, 0x077B, 'D', kUtxGroupBurushaskiYehBarree},
		{0x077C, 0x077C, 'D', kUtxGroupHah},
		{0x077D, 0x077E, 'D', kUtxGroupSeen},
		{0x077F, 0x077F, 'D', kUtxGroupKaf},
		{0x0870, 0x0882, 'R', kUtxGroupAlef},
		{0x0883, 0x0885, 'C', kUtxGroupNone},
		{0x0886, 0x0886, 'D', kUtxGroupThinYeh},
		{0x0887, 0x0888, 'U', kUtxGroupNone},
		{0x0889, 0x0889, 'D', kUtxGroupNoon},
		{0x088A, 0x088A, 'D', kUtxGroupHah},
		{0x088B, 0x088C, 'D', kUtxGroupTah},
		{0x088D, 0x088D, 'D', kUtxGroupGaf},
		{0x088E, 0x088E, 'R', kUtxGroupVerticalTail},
		{0x088F, 0x088F, 'D', kUtxGroupNoon},
		{0x0890, 0x0891, 'U', kUtxGroupNone},
		{0x08A0, 0x08A1, 'D', kUtxGroupBeh},
		{0x08A2, 0x08A2, 'D', kUtxGroupHah},
		{0x08A3, 0x08A3, 'D', kUtxGroupTah},
		{0x08A4, 0x08A4, 'D', kUtxGroupFeh},
		{0x08A5, 0x08A5, 'D', kUtxGroupQaf},
		{0x08A6, 0x08A6, 'D', kUtxGroupLam},
		{0x08A7, 0x08A7, 'D', kUtxGroupMeem},
		{0x08A8, 0x08A9, 'D', kUtxGroupYeh},
		{0x08AA, 0x08AA, 'R', kUtxGroupReh},
		{0x08AB, 0x08AB, 'R', kUtxGroupWaw},
		{0x08AC, 0x08AC, 'R', kUtxGroupRohingyaYeh},
		{0x08AD, 0x08AD, 'U', kUtxGroupNone},
		{0x08AE, 0x08AE, 'R', kUtxGroupDal},
		{0x08AF, 0x08AF, 'D', kUtxGroupSad},
		{0x08B0, 0x08B0, 'D', kUtxGroupGaf},
		{0x08B1, 0x08B1, 'R', kUtxGroupStraightWaw},
		{0x08B2, 0x08B2, 'R', kUtxGroupReh},
		{0x08B3, 0x08B3, 'D', kUtxGroupAin},
		{0x08B4, 0x08B4, 'D', kUtxGroupKaf},
		{0x08B5, 0x08B5, 'D', kUtxGroupQaf},
		{0x08B6, 0x08B8, 'D', kUtxGroupBeh},
		{0x08B9, 0x08B9, 'R', kUtxGroupReh},
		{0x08BA, 0x08BA, 'D', kUtxGroupYeh},
		{0x08BB, 0x08BB, 'D', kUtxGroupAfricanFeh},
		{0x08BC, 0x08BC, 'D', kUtxGroupAfricanQaf},
		{0x08BD, 0x08BD, 'D', kUtxGroupAfricanNoon},
		{0x08BE, 0x08C0, 'D', kUtxGroupBeh},
		{0x08C1, 0x08C1, 'D', kUtxGroupHah},
		{0x08C2, 0x08C2, 'D', kUtxGroupGaf},
		{0x08C3, 0x08C3, 'D', kUtxGroupAin},
		{0x08C4, 0x08C4, 'D', kUtxGroupAfricanQaf},
		{0x08C5, 0x08C6, 'D', kUtxGroupHah},
		{0x08C7, 0x08C7, 'D', kUtxGroupLam},
		{0x08C8, 0x08C8, 'D', kUtxGroupGaf},
		{0x08E2, 0x08E2, 'U', kUtxGroupNone},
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

	bool In(UtxJoiningGroup group, std::initializer_list<UtxJoiningGroup> groups)
	{
		return std::find(groups.begin(), groups.end(), group) != groups.end();
	}

	struct Letter
	{
		int index;
		char type;
		UtxJoiningGroup group;
	};

	/** The word's joins a kashida may go at, best first; the word, ending
		at end, emptied. */
	void Finish(std::vector<Letter>& word, int end, std::vector<UtxKashidaWord>& words)
	{
		UtxKashidaWord found;
		found.start = word.empty() ? 0 : word[0].index;
		found.end = end;
		for (size_t k = 0; k + 1 < word.size(); k++)
		{
			const Letter& a = word[k];
			const Letter& b = word[k + 1];
			if (!JoinsAfter(a.type) || !JoinsBefore(b.type) || (a.group == kUtxGroupLam && b.group == kUtxGroupAlef))
			{
				continue;
			}
			const Letter* c = k + 2 < word.size() ? &word[k + 2] : nullptr;
			const bool bFinal = !(c != nullptr && JoinsAfter(b.type) && JoinsBefore(c->type));
			int priority = 6;
			if (In(a.group, {kUtxGroupSeen, kUtxGroupSad}))
			{
				priority = 1;
			}
			else if (bFinal)
			{
				if (In(b.group, {kUtxGroupTehMarbuta, kUtxGroupTehMarbutaGoal, kUtxGroupHeh, kUtxGroupHehGoal, kUtxGroupHah, kUtxGroupDal}))
				{
					priority = 2;
				}
				else if (In(b.group, {kUtxGroupAlef, kUtxGroupTah, kUtxGroupLam, kUtxGroupKaf, kUtxGroupSwashKaf, kUtxGroupGaf}))
				{
					priority = 3;
				}
				else if (In(b.group, {kUtxGroupWaw, kUtxGroupReh, kUtxGroupAin, kUtxGroupQaf, kUtxGroupAfricanQaf, kUtxGroupFeh,
									  kUtxGroupAfricanFeh}))
				{
					priority = 5;
				}
			}
			else if (In(b.group, {kUtxGroupBeh, kUtxGroupNoon, kUtxGroupAfricanNoon, kUtxGroupYeh, kUtxGroupFarsiYeh}) && c != nullptr &&
					 In(c->group, {kUtxGroupReh, kUtxGroupYeh, kUtxGroupFarsiYeh}))
			{
				priority = 4;
			}
			if (a.type == 'C' || b.type == 'C')
			{
				priority = 6; // next to a tatweel
			}
			UtxKashidaPoint point;
			point.charIndex = b.index;
			point.priority = priority;
			point.start = found.start;
			point.end = end;
			found.joins.push_back(point);
		}
		// Best first: by priority, the last of equals first.
		std::stable_sort(found.joins.begin(), found.joins.end(), [](const UtxKashidaPoint& x, const UtxKashidaPoint& y) {
			return x.priority < y.priority || (x.priority == y.priority && x.charIndex > y.charIndex);
		});
		if (!found.joins.empty())
		{
			words.push_back(found);
		}
		word.clear();
	}
}

char UtxJoiningType(char32_t character)
{
	const Range* range = Find(character);
	if (range != nullptr)
	{
		return range->type;
	}
	return UtxIsTransparent(character) ? 'T' : 'U';
}

UtxJoiningGroup UtxJoiningGroupOf(char32_t character)
{
	const Range* range = Find(character);
	return range != nullptr ? range->group : kUtxGroupNone;
}

std::vector<UtxKashidaWord> UtxKashidaWords(const std::u16string& text)
{
	std::vector<UtxKashidaWord> words;
	std::vector<Letter> word;
	for (size_t i = 0; i < text.size();)
	{
		int units = 1;
		const char32_t character = UtxCodePointAt(text, i, &units);
		const char type = UtxJoiningType(character);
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
			word.push_back(Letter{static_cast<int>(i), type, UtxJoiningGroupOf(character)});
		}
		i += units;
	}
	Finish(word, static_cast<int>(text.size()), words);
	return words;
}

std::vector<UtxKashidaPoint> UtxKashidaPoints(const std::u16string& text, const std::function<bool(int)>& allowed)
{
	std::vector<UtxKashidaPoint> points;
	for (const UtxKashidaWord& word : UtxKashidaWords(text))
	{
		for (const UtxKashidaPoint& join : word.joins)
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

// End, UtxArabic.cpp.
