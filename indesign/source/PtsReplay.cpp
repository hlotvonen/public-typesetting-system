//========================================================================================
//
//  Where a line starts in its paragraph, from the lines before it.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <tuple>
#include <vector>

// Interface includes:
#include "IComposeScanner.h"
#include "IFrameList.h"
#include "IParagraphComposer.h"
#include "ITextModel.h"
#include "IWaxIterator.h"
#include "IWaxLine.h"
#include "IWaxStrand.h"

// Project includes:
#include "PtsLog.h"
#include "PtsReplay.h"

namespace
{
	/** Replays remembered before they are all forgotten. */
	const size_t kMaxReplays = 4096;

	/** FNV-1a over some bytes. */
	uint64 Hash(uint64 hash, const void* data, size_t size)
	{
		const unsigned char* bytes = static_cast<const unsigned char*>(data);
		for (size_t i = 0; i < size; i++)
		{
			hash = (hash ^ bytes[i]) * 1099511628211ULL;
		}
		return hash;
	}

	template <typename T>
	uint64 HashOf(uint64 hash, const T& value)
	{
		return Hash(hash, &value, sizeof(value));
	}

	/** The line start after each replayed line, by the hash of everything it
		depends on: the paragraph, its text, modifiers and word spacing, and
		each line's span and width up to it. */
	class Replays
	{
	public:
		bool Find(uint64 key, PtsLineStart& at)
		{
			std::lock_guard<std::mutex> lock(fMutex);
			const std::map<uint64, PtsLineStart>::const_iterator found = fStarts.find(key);
			if (found == fStarts.end())
			{
				return false;
			}
			at = found->second;
			return true;
		}

		void Add(uint64 key, const PtsLineStart& at)
		{
			std::lock_guard<std::mutex> lock(fMutex);
			if (fStarts.size() >= kMaxReplays)
			{
				fStarts.clear();
			}
			fStarts[key] = at;
		}

		void Clear()
		{
			std::lock_guard<std::mutex> lock(fMutex);
			fStarts.clear();
		}

	private:
		std::mutex fMutex;
		std::map<uint64, PtsLineStart> fStarts;
	};

	Replays& GetReplays()
	{
		static Replays replays;
		return replays;
	}

	/** Paragraphs walked over looking for paragraph state, at most, so a
		long story can't hold up composing a line. */
	const int32 kMaxParagraphs = 10000;

	/** A paragraph's state: what it started with and what it leaves, kept
		with what it was found from. */
	struct ParagraphState
	{
		int32 length = 0;
		uint64 stack = 0;
		PtsState before;
		PtsState after;
	};

	/** Each paragraph's state, by its story and its start. A paragraph whose
		text changes is composed again, which replaces it; one whose start
		moves is found again. */
	class ParagraphStates
	{
	public:
		typedef std::tuple<const IDataBase*, UID, TextIndex> Key;

		bool Find(const Key& key, ParagraphState& state)
		{
			std::lock_guard<std::mutex> lock(fMutex);
			const std::map<Key, ParagraphState>::const_iterator found = fStates.find(key);
			if (found == fStates.end())
			{
				return false;
			}
			state = found->second;
			return true;
		}

		void Add(const Key& key, const ParagraphState& state)
		{
			std::lock_guard<std::mutex> lock(fMutex);
			if (fStates.size() >= kMaxReplays)
			{
				fStates.clear();
			}
			fStates[key] = state;
		}

		void Clear()
		{
			std::lock_guard<std::mutex> lock(fMutex);
			fStates.clear();
		}

	private:
		std::mutex fMutex;
		std::map<Key, ParagraphState> fStates;
	};

	ParagraphStates& GetParagraphStates()
	{
		static ParagraphStates states;
		return states;
	}

	/** @return a hash of the stack's modifiers, kept until the modifier file changes. */
	uint64 StackKey(const PtsModifierStack& stack)
	{
		uint64 key = 14695981039346656037ULL;
		for (const std::shared_ptr<const PtsModifier>& modifier : stack)
		{
			key = HashOf(key, modifier.get());
		}
		return key;
	}

	ParagraphStates::Key KeyOf(IComposeScanner* composeScanner, TextIndex paragraphStart)
	{
		InterfacePtr<ITextModel> textModel(composeScanner, UseDefaultIID());
		return ParagraphStates::Key(textModel != nil ? ::GetDataBase(textModel) : nil,
									textModel != nil ? ::GetUID(textModel) : kInvalidUID, paragraphStart);
	}

	/** The state a paragraph leaves, from its lines set again. */
	PtsState StateAfter(IComposeScanner* composeScanner, const PtsTextServices& services,
						TextIndex paragraphStart, TextIndex paragraphEnd, const PtsParagraphSettings& settings)
	{
		std::unique_ptr<const IWaxIterator> iterator(PtsNewWaxIterator(composeScanner));
		std::vector<PtsEvaluation> lines;
		if (!PtsReplayParagraph(iterator.get(), composeScanner, services, paragraphStart, paragraphEnd, settings, lines))
		{
			PtsLog("PtsStateBefore: the paragraph at %d has no lines yet\n", paragraphStart);
			return settings.state;
		}
		return PtsFinishParagraph(settings.stack, lines, settings.state);
	}

	/** A line before the one being set: where it starts, how much text it
		holds, its tile's width, and the replay key up to and with it. */
	struct EarlierLine
	{
		TextIndex start;
		int32 span;
		PMReal x;
		PMReal width;
		double baseline;
		uint64 key;
	};
}

/*
*/
bool16 PtsFindLineStart(const IWaxIterator* iterator, IComposeScanner* composeScanner,
						const PtsTextServices& services, TextIndex paragraphStart, TextIndex lineStart,
						const PtsParagraphSettings& settings, PtsLineStart& at)
{
	const PtsTimer timer(kPtsTimeLineStart);
	at = PtsLineStart();
	if (lineStart <= paragraphStart)
	{
		return kTrue;
	}
	if (iterator == nil || composeScanner == nil)
	{
		return kFalse;
	}

	uint64 key = 14695981039346656037ULL;
	key = HashOf(key, paragraphStart);
	key = Hash(key, settings.text.data(), settings.text.size() * sizeof(char16_t));
	for (const std::shared_ptr<const PtsModifier>& modifier : settings.stack)
	{
		key = HashOf(key, modifier.get()); // stacks are kept until the modifier file changes
	}
	key = HashOf(key, settings.wordSpacing.min);
	key = HashOf(key, settings.wordSpacing.desired);
	key = HashOf(key, settings.wordSpacing.max);
	key = HashOf(key, settings.letterSpacing.min);
	key = HashOf(key, settings.letterSpacing.desired);
	key = HashOf(key, settings.letterSpacing.max);
	key = HashOf(key, settings.glyphScaling.min);
	key = HashOf(key, settings.glyphScaling.desired);
	key = HashOf(key, settings.glyphScaling.max);
	key = Hash(key, settings.state.data(), settings.state.size());
	key = Hash(key, settings.hyphens.data(), settings.hyphens.size() * sizeof(int));

	// The lines before it, a tile each, from the paragraph's first wax line.
	std::vector<EarlierLine> lines;
	TextIndex index = paragraphStart;
	const IWaxLine* waxLine = iterator->GetFirstWaxLine(paragraphStart);
	while (waxLine != nil && waxLine->TextOrigin() < lineStart)
	{
		if (waxLine->TextOrigin() != index)
		{
			return kFalse;
		}
		for (int32 i = 0; i < waxLine->GetNumberOfTiles(); i++)
		{
			const int32 span = waxLine->GetTextSpanInTile(i);
			if (span <= 0)
			{
				continue;
			}
			const PMReal x = waxLine->GetXPosition(i);
			const PMReal width = waxLine->GetTargetWidth(i);
			key = HashOf(key, span);
			key = HashOf(key, ::ToDouble(x));
			key = HashOf(key, ::ToDouble(width));
			EarlierLine line = {index, span, x, width, ::ToDouble(waxLine->GetCompositionYPosition()), key};
			lines.push_back(line);
			index += span;
		}
		waxLine = iterator->GetNextWaxLine();
	}
	if (index != lineStart)
	{
		return kFalse;
	}
	at.lineIndex = static_cast<int>(lines.size());
	// The lines before it that end at a hyphen, in a row.
	int hyphens = 0;
	for (size_t n = lines.size(); n > 0; n--)
	{
		const int end = static_cast<int>(lines[n - 1].start + lines[n - 1].span - paragraphStart);
		if (!std::binary_search(settings.hyphens.begin(), settings.hyphens.end(), end))
		{
			break;
		}
		hyphens++;
	}
	at.hyphens = hyphens;
	if (!PtsHasLineState(settings.stack))
	{
		// Where an Indent to Here on a line before puts its start: the last
		// one's line, set again. With line state, the replay finds it too.
		const TextIndex here = PtsLastIndentToHere(composeScanner, paragraphStart, lineStart);
		for (size_t n = lines.size(); here >= 0 && n > 0; n--)
		{
			const EarlierLine& line = lines[n - 1];
			if (here < line.start)
			{
				continue;
			}
			PtsText text;
			if (text.Read(composeScanner, services, line.start, line.start + line.span, -1.0, &settings) && text.Count() == line.span)
			{
				PtsLineStart before;
				before.lineIndex = static_cast<int>(n) - 1;
				const PtsEvaluation evaluation = PtsEvaluateTile(text, 0, line.span, PtsSpanOf(line.x, line.width), kFalse, settings,
																 before, line.baseline);
				at.indented = PtsIndentAfter(evaluation, at.indent);
			}
			break;
		}
		return kTrue;
	}

	// Replay from the furthest line remembered.
	PtsLineStart state;
	size_t from = 0;
	for (size_t n = lines.size(); n > 0; n--)
	{
		if (GetReplays().Find(lines[n - 1].key, state))
		{
			from = n;
			break;
		}
	}
	for (size_t n = from; n < lines.size(); n++)
	{
		const EarlierLine& line = lines[n];
		PtsText text;
		if (!text.Read(composeScanner, services, line.start, line.start + line.span, -1.0, &settings) || text.Count() != line.span)
		{
			PtsLog("PtsFindLineStart: could not read %d characters at %d\n", line.span, line.start);
			at = PtsLineStart();
			return kFalse;
		}
		// An earlier line is never the paragraph's last.
		const PtsEvaluation evaluation = PtsEvaluateTile(text, 0, line.span, PtsSpanOf(line.x, line.width), kFalse, settings, state,
														 line.baseline);
		state = PtsNextLineStart(settings.stack, evaluation, state, PtsHyphenAt(text, line.span, settings));
		state.lineIndex = static_cast<int>(n) + 1;
		GetReplays().Add(line.key, state);
	}
	at = state;
	at.hyphens = hyphens;
	return kTrue;
}

/*
*/
bool16 PtsReplayParagraph(const IWaxIterator* iterator, IComposeScanner* composeScanner,
						  const PtsTextServices& services, TextIndex paragraphStart, TextIndex paragraphEnd,
						  const PtsParagraphSettings& settings, std::vector<PtsEvaluation>& lines)
{
	lines.clear();
	if (iterator == nil || composeScanner == nil)
	{
		return kFalse;
	}
	PtsLineStart at;
	TextIndex index = paragraphStart;
	for (const IWaxLine* waxLine = iterator->GetFirstWaxLine(paragraphStart);
		 waxLine != nil && index < paragraphEnd; waxLine = iterator->GetNextWaxLine())
	{
		if (waxLine->TextOrigin() != index)
		{
			return kFalse;
		}
		for (int32 i = 0; i < waxLine->GetNumberOfTiles(); i++)
		{
			const int32 span = waxLine->GetTextSpanInTile(i);
			if (span <= 0)
			{
				continue;
			}
			PtsText text;
			if (!text.Read(composeScanner, services, index, index + span, -1.0, &settings) || text.Count() != span)
			{
				return kFalse;
			}
			lines.push_back(PtsEvaluateTile(text, 0, span, PtsSpanOf(waxLine->GetXPosition(i), waxLine->GetTargetWidth(i)),
											index + span >= paragraphEnd, settings, at,
											::ToDouble(waxLine->GetCompositionYPosition())));
			at = PtsNextLineStart(settings.stack, lines.back(), at, PtsHyphenAt(text, span, settings));
			index += span;
		}
	}
	return index == paragraphEnd;
}

/*
*/
PtsState PtsStateBefore(IComposeScanner* composeScanner, const PtsTextServices& services, TextIndex paragraphStart,
						const PtsFrame& frame)
{
	const PtsTimer timer(kPtsTimeStateBefore);
	if (composeScanner == nil || paragraphStart <= 0)
	{
		return PtsState();
	}

	// Back to the nearest paragraph with paragraph state whose state after is
	// remembered, collecting those that aren't; the ones between pass it on.
	struct Earlier
	{
		TextIndex start;
		TextIndex end;
		PtsParagraphSettings settings;
	};
	std::vector<Earlier> earlier;
	PtsState state;
	TextIndex end = paragraphStart;
	for (int32 n = 0; end > 0 && n < kMaxParagraphs; n++)
	{
		int32 length = 0;
		const TextIndex start = composeScanner->FindSurroundingParagraph(end - 1, &length);
		if (length <= 0 || start >= end)
		{
			break;
		}
		Earlier paragraph = {start, start + length, PtsParagraphSettings()};
		if (PtsGetParagraphStack(composeScanner, start, start, start + length, paragraph.settings) &&
			PtsHasParagraphState(paragraph.settings.stack))
		{
			ParagraphState remembered;
			if (GetParagraphStates().Find(KeyOf(composeScanner, start), remembered) && remembered.length == length &&
				remembered.stack == StackKey(paragraph.settings.stack))
			{
				state = remembered.after;
				break;
			}
			earlier.push_back(paragraph);
		}
		end = start;
	}

	// Then forward, each paragraph's state after from the one before.
	for (std::vector<Earlier>::reverse_iterator paragraph = earlier.rbegin(); paragraph != earlier.rend(); ++paragraph)
	{
		paragraph->settings.state = state;
		paragraph->settings.frame = frame;
		PtsRestyle(composeScanner, paragraph->settings);
		PtsHyphenate(composeScanner, services, paragraph->end, paragraph->settings);
		ParagraphState found;
		found.length = paragraph->end - paragraph->start;
		found.stack = StackKey(paragraph->settings.stack);
		found.before = state;
		found.after = StateAfter(composeScanner, services, paragraph->start, paragraph->end, paragraph->settings);
		GetParagraphStates().Add(KeyOf(composeScanner, paragraph->start), found);
		state = found.after;
	}
	return state;
}

/*
*/
void PtsParagraphComposed(IParagraphComposer::RecomposeHelper* helper, const PtsTextServices& services,
						  TextIndex paragraphStart, TextIndex paragraphEnd, const PtsParagraphSettings& settings)
{
	const PtsTimer timer(kPtsTimeComposed);
	IComposeScanner* composeScanner = helper->GetComposeScanner();
	if (composeScanner == nil || !PtsHasParagraphState(settings.stack))
	{
		return;
	}
	ParagraphState found;
	found.length = paragraphEnd - paragraphStart;
	found.stack = StackKey(settings.stack);
	found.before = settings.state;
	{
		std::unique_ptr<IWaxIterator> iterator(helper->NewWaxIterator());
		std::vector<PtsEvaluation> lines;
		if (!PtsReplayParagraph(iterator.get(), composeScanner, services, paragraphStart, paragraphEnd, settings, lines))
		{
			PtsLog("PtsParagraphComposed: the paragraph at %d can't be set again\n", paragraphStart);
			return;
		}
		found.after = PtsFinishParagraph(settings.stack, lines, settings.state);
	}
	const ParagraphStates::Key key = KeyOf(composeScanner, paragraphStart);
	ParagraphState before;
	// Only what it leaves matters to the paragraphs after: not its length,
	// which typing in it changes.
	const bool changed = !GetParagraphStates().Find(key, before) || before.after != found.after;
	GetParagraphStates().Add(key, found);
	if (!changed)
	{
		return;
	}
	const PtsState was = before.after;
	const PtsState now = found.after;

	// The next paragraph that reads the state, and the ones between, are composed again.
	InterfacePtr<ITextModel> textModel(composeScanner, UseDefaultIID());
	const TextIndex storyEnd = textModel != nil ? textModel->TotalLength() : paragraphEnd;
	TextIndex start = paragraphEnd;
	for (int32 n = 0; start < storyEnd && n < kMaxParagraphs; n++)
	{
		int32 length = 0;
		const TextIndex found = composeScanner->FindSurroundingParagraph(start, &length);
		if (length <= 0 || found != start)
		{
			break;
		}
		PtsParagraphSettings next;
		if (PtsGetParagraphStack(composeScanner, start, start, start + length, next) && PtsHasParagraphState(next.stack))
		{
			PtsLog("Paragraph state after %d changed from %s to %s: composing %d to %d again\n", paragraphStart,
				   was.empty() ? "{}" : was.c_str(), now.empty() ? "{}" : now.c_str(), paragraphEnd,
				   start + length);
			const PtsTimer timer(kPtsTimeDamage);
			helper->MarkContentDamage(start + length - paragraphEnd);
			break;
		}
		start += length;
	}
}

/*
*/
void PtsForgetReplays()
{
	GetReplays().Clear();
	GetParagraphStates().Clear();
}

/*
*/
const IWaxIterator* PtsNewWaxIterator(IComposeScanner* composeScanner)
{
	InterfacePtr<ITextModel> textModel(composeScanner, UseDefaultIID());
	if (textModel == nil)
	{
		return nil;
	}
	InterfacePtr<IFrameList> frameList(textModel->QueryFrameList());
	if (frameList == nil)
	{
		return nil;
	}
	InterfacePtr<IWaxStrand> waxStrand(frameList, UseDefaultIID());
	if (waxStrand == nil)
	{
		return nil;
	}
	return waxStrand->NewReadOnlyWaxIterator();
}

// End, PtsReplay.cpp.
