//========================================================================================
//
//  A wax line's character-to-glyph log.
//
//========================================================================================

#include "PtsWaxLog.h"

#include <algorithm>

namespace
{
	// SubstitutionLog's ops (SubstitutionLog.h).
	const uint16_t kLigature = 0x80;
	const uint16_t kMultiple = 0x81;
	const uint16_t kDelete = 0x82;
	const uint16_t kReverse = 0x83;
	const uint16_t kMove = 0x84;
	/** Indexes are tokens without the high bit; longer ones take two. */
	const int kMaxIndex = 0x7FFF;
	/** A ligature's count has 5 bits. */
	const int kMaxComponents = 31;

	uint16_t Op(uint16_t op, int count)
	{
		return static_cast<uint16_t>((op << 8) | (count & 0xFF));
	}
}

bool PtsMakeWaxLog(const std::vector<PtsLogRun>& runs, PtsWaxLog& log)
{
	log = PtsWaxLog();
	// pos: where the next character's slot is in the glyph array, as the
	// records so far leave it.
	int pos = 0;
	std::vector<std::pair<int, int>> reversed; // start, count
	std::vector<int> lengths; // each run's glyphs
	for (const PtsLogRun& run : runs)
	{
		const int runStart = pos;
		const std::vector<int>& counts = run.glyphCounts;
		for (size_t c = 0; c < counts.size(); c++)
		{
			const int n = counts[c];
			if (n > 255 || pos > kMaxIndex)
			{
				return false;
			}
			if (n == 1)
			{
				// With the characters after it that have no glyph: a ligature.
				size_t components = 1;
				while (c + components < counts.size() && counts[c + components] == 0 && components < kMaxComponents)
				{
					components++;
				}
				if (components > 1)
				{
					if (pos + static_cast<int>(components) > kMaxIndex)
					{
						return false;
					}
					log.subs.push_back(Op(kLigature, static_cast<int>(components)));
					for (size_t k = 0; k < components; k++)
					{
						log.subs.push_back(static_cast<uint16_t>(pos + k));
					}
					log.subs.push_back(Op(kLigature, static_cast<int>(components)));
					c += components - 1;
				}
				pos += 1;
			}
			else if (n > 1)
			{
				log.subs.push_back(Op(kMultiple, n));
				log.subs.push_back(static_cast<uint16_t>(pos));
				pos += n;
			}
			else
			{
				log.subs.push_back(Op(kDelete, 1));
				log.subs.push_back(static_cast<uint16_t>(pos));
			}
		}
		log.inputCount += static_cast<int>(counts.size());
		if (run.reversed && pos - runStart > 1)
		{
			reversed.push_back(std::make_pair(runStart, pos - runStart));
		}
		lengths.push_back(pos - runStart);
	}
	if (pos > kMaxIndex)
	{
		return false;
	}
	for (const std::pair<int, int>& range : reversed)
	{
		log.subs.push_back(Op(kReverse, 0));
		log.subs.push_back(static_cast<uint16_t>(range.first));
		log.subs.push_back(static_cast<uint16_t>(range.first + range.second));
	}
	// Then each run moved to its place, from the left: taken out at src and
	// put back at dst, counted without it.
	std::vector<int> wanted(runs.size());
	for (size_t r = 0; r < runs.size(); r++)
	{
		wanted[r] = static_cast<int>(r);
	}
	std::stable_sort(wanted.begin(), wanted.end(), [&runs](int a, int b)
	{
		const int orderA = runs[a].order >= 0 ? runs[a].order : a;
		const int orderB = runs[b].order >= 0 ? runs[b].order : b;
		return orderA < orderB;
	});
	std::vector<int> current(runs.size()); // the runs as the moves so far left them
	for (size_t r = 0; r < runs.size(); r++)
	{
		current[r] = static_cast<int>(r);
	}
	for (size_t p = 0; p < wanted.size(); p++)
	{
		const size_t at = std::find(current.begin(), current.end(), wanted[p]) - current.begin();
		if (at == p)
		{
			continue;
		}
		int src = 0;
		for (size_t k = 0; k < at; k++)
		{
			src += lengths[current[k]];
		}
		int dst = 0;
		for (size_t k = 0; k < p; k++)
		{
			dst += lengths[current[k]];
		}
		const int count = lengths[wanted[p]];
		current.erase(current.begin() + at);
		current.insert(current.begin() + p, wanted[p]);
		if (count == 0)
		{
			continue;
		}
		log.subs.push_back(Op(kMove, 0));
		log.subs.push_back(static_cast<uint16_t>(src));
		log.subs.push_back(static_cast<uint16_t>(dst));
		log.subs.push_back(static_cast<uint16_t>(src + count));
	}
	log.outputCount = pos;
	for (int c = 0; c < log.inputCount; c++)
	{
		log.clusters.push_back(static_cast<uint16_t>(c));
		log.clusters.push_back(1);
	}
	return log.inputCount <= kMaxIndex;
}

// End, PtsWaxLog.cpp.
