//========================================================================================
//
//  A paragraph's settings for the engine: its modifiers and word spacing.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <cmath>
#include <dlfcn.h>
#include <fstream>
#include <sys/stat.h>
#include <mutex>
#include <set>
#include <spawn.h>
#include <sstream>
#include <string>
#include <sys/wait.h>

// Interface includes:
#include "IAttrReport.h"
#include "IComposeScanner.h"
#include "ICompositionStyle.h"
#include "IDrawingStyle.h"
#include "IEdgeAlignDict.h"
#include "IFontInstance.h"
#include "IHyphenatedWord.h"
#include "IHyphenationExceptions.h"
#include "IHyphenationService.h"
#include "IHierarchy.h"
#include "IHyphenationStyle.h"
#include "IJustificationStyle.h"
#include "ILanguage.h"
#include "ILayoutUtils.h"
#include "ITextAttrWideString.h"
#include "IKashidaAttr.h"
#include "IMojikumiStyle.h"
#include "ITextModel.h"
#include "IStoryOptions.h"

// General includes:
#include "HyphenExceptions.h"
#include "SpreadID.h"
#include "StringUtils.h"
#include "TabStop.h"
#include "TextChar.h"
#include "TextCharBuffer.h"
#include "TextID.h"
#include "Utils.h"
#include "WideString.h"

// Project includes:
#include "PtsArabic.h"
#include "PtsID.h"
#include "PtsLog.h"
#include "PtsModifierUse.h"
#include "PtsParagraphSettings.h"
#include "PtsReplay.h"
#include "PtsScript.h"
#include "PtsShaper.h"
#include "PtsText.h"
#include "PtsUnicode.h"

namespace
{
	/** @return the folder of modifier files in the plug-in's bundle,
		Versions/A/Resources/modifiers beside its binary. */
	std::string ModifierFolder()
	{
		Dl_info info;
		if (::dladdr(reinterpret_cast<const void*>(&ModifierFolder), &info) == 0 || info.dli_fname == nil)
		{
			return std::string();
		}
		std::string binary = info.dli_fname;
		const size_t slash = binary.rfind('/');
		return slash == std::string::npos ? std::string() : binary.substr(0, slash) + "/Resources/modifiers";
	}

	/** The file's contents, or empty if it can't be read. */
	std::string ReadFile(const std::string& path)
	{
		std::ifstream in(path, std::ios::binary);
		std::ostringstream out;
		out << in.rdbuf();
		return out.str();
	}

	/** The folder of the user's own modifier files,
		~/Library/Application Support/PTS/modifiers, made if it isn't there,
		with the plug-in's guide to writing them in it, "Writing a modifier.md",
		replaced when it differs. */
	std::string UserModifierFolder(const std::string& modifierFolder)
	{
		const char* home = ::getenv("HOME");
		if (home == nullptr)
		{
			return std::string();
		}
		std::string folder = std::string(home) + "/Library/Application Support/PTS";
		::mkdir(folder.c_str(), 0755);
		folder += "/modifiers";
		::mkdir(folder.c_str(), 0755);
		const std::string guide = ReadFile(modifierFolder + "/README.md");
		const std::string copy = folder + "/Writing a modifier.md";
		if (!guide.empty() && ReadFile(copy) != guide)
		{
			std::ofstream(copy, std::ios::binary | std::ios::trunc) << guide;
		}
		return folder;
	}

	/** Loads the modifier files: the plug-in's, then the user's. Null if they can't be. */
	std::shared_ptr<PtsScriptHost> LoadScriptHost()
	{
		const std::string folder = ModifierFolder();
		const std::string userFolder = UserModifierFolder(folder);
		std::string error;
		std::shared_ptr<PtsScriptHost> host = PtsScriptHost::Load(folder, userFolder, [](const std::string& message)
		{
			PtsLog("%s\n", message.c_str());
		}, error);
		if (host == nullptr)
		{
			PtsLog("The modifier files in %s can't be loaded, so PTS's C++ modifiers are used: %s\n",
				   folder.c_str(), error.c_str());
			return nullptr;
		}
		std::string ids;
		for (const std::string& id : host->GetIDs())
		{
			ids += (ids.empty() ? "" : ", ") + id;
		}
		PtsLog("Loaded the modifier files in %s and %s: %s\n", folder.c_str(), userFolder.c_str(), ids.c_str());
		return host;
	}

	std::mutex gHostMutex;
	std::shared_ptr<PtsScriptHost> gHost;
	bool gHostLoaded = false;

	/** The modifier files, loaded when first needed, and again by
		PtsReloadModifiers. Null if they can't be. */
	std::shared_ptr<PtsScriptHost> GetScriptHost()
	{
		std::lock_guard<std::mutex> lock(gHostMutex);
		if (!gHostLoaded)
		{
			gHost = LoadScriptHost();
			gHostLoaded = true;
		}
		return gHost;
	}

	/** Stacks from PTS modifiers attributes, by their JSON, each found once,
		so it is logged once.
	*/
	class Stacks
	{
	public:
		/** @param scripted OUT true if the stack's modifiers are from the modifier files.
			@return the stack from a PTS modifiers attribute's JSON; empty if it has none on. */
		PtsModifierStack StackOf(const std::string& json, bool* scripted)
		{
			std::lock_guard<std::mutex> lock(fMutex);
			const std::shared_ptr<PtsScriptHost> host = GetScriptHost();
			*scripted = host != nullptr;
			const std::map<std::string, PtsModifierStack>::const_iterator resolved = fResolved.find(json);
			if (resolved != fResolved.end())
			{
				return resolved->second;
			}
			if (fResolved.size() >= 256)
			{
				fResolved.clear();
			}
			PtsModifierStack& stack = fResolved[json];
			std::vector<PtsModifierUse> uses;
			std::string error;
			if (!PtsParseModifierStack(json, uses, error))
			{
				PtsLog("A PTS modifiers attribute can't be read, %s: InDesign's alignment\n", error.c_str());
				return stack;
			}
			for (const PtsModifierUse& use : uses)
			{
				if (!use.enabled)
				{
					continue;
				}
				std::shared_ptr<const PtsModifier> modifier = host != nullptr ? host->Find(use.id, use.params, error)
																			   : PtsFindModifier(use.id);
				if (modifier != nullptr)
				{
					stack.push_back(modifier);
				}
				else
				{
					PtsLog("A PTS modifiers attribute: %s, left out\n",
						   host != nullptr ? error.c_str() : ("no C++ modifier \"" + use.id + "\"").c_str());
				}
			}
			return stack;
		}

		void Clear()
		{
			std::lock_guard<std::mutex> lock(fMutex);
			fResolved.clear();
		}

	private:
		std::map<std::string, PtsModifierStack> fResolved;
		std::mutex fMutex;
	};

	Stacks& GetStacks()
	{
		static Stacks stacks;
		return stacks;
	}

	/** The engine's alignment for InDesign's. Towards and away from the spine
		are left and right until the page is known (PtsGetParagraphSettings).
		Auto, for warichu, is left.
	*/
	PtsAlignment AlignmentOf(ICompositionStyle::TextAlignment alignment)
	{
		switch (alignment)
		{
		case ICompositionStyle::kTextAlignCenter:
			return kPtsAlignCenter;
		case ICompositionStyle::kTextAlignRight:
		case ICompositionStyle::kTextAlignAwayBinding:
			return kPtsAlignRight;
		case ICompositionStyle::kTextAlignJustifyLeft:
			return kPtsAlignJustifyLeft;
		case ICompositionStyle::kTextAlignJustifyCenter:
			return kPtsAlignJustifyCenter;
		case ICompositionStyle::kTextAlignJustifyRight:
			return kPtsAlignJustifyRight;
		case ICompositionStyle::kTextAlignJustifyFull:
			return kPtsAlignJustifyAll;
		default:
			return kPtsAlignLeft;
		}
	}

	/** A paragraph's tab stops, from its tab ruler; null if it has none and
		no default interval. Their origin is set with the frame. */
	std::shared_ptr<PtsTabs> TabsOf(const ICompositionStyle* compositionStyle)
	{
		if (compositionStyle == nil)
		{
			return nullptr;
		}
		const TabStopTable& ruler = compositionStyle->GetTabRuler();
		std::shared_ptr<PtsTabs> tabs = std::make_shared<PtsTabs>();
		tabs->interval = std::max(::ToDouble(ruler.GetDefaultTabInterval()), 0.0);
		for (const TabStop& stop : ruler)
		{
			PtsTabStop tab;
			tab.position = ::ToDouble(stop.GetPosition());
			switch (stop.GetAlignment())
			{
			case TabStop::kTabAlignCenter: tab.align = PtsTabStop::kCenter; break;
			case TabStop::kTabAlignRight: tab.align = PtsTabStop::kRight; break;
			case TabStop::kTabAlignChar: tab.align = PtsTabStop::kChar; break;
			default: tab.align = PtsTabStop::kLeft; break;
			}
			tab.alignOn = static_cast<char32_t>(stop.GetAlignToChar().GetValue());
			for (int16 c = 0; c < stop.GetLeaderCount(); c++)
			{
				tab.leader += static_cast<char32_t>(stop.GetLeaders()[c]);
			}
			if (tab.leader.find_first_not_of(U' ') == std::u32string::npos)
			{
				tab.leader.clear(); // spaces alone are no leader, as TabStop says
			}
			tabs->stops.push_back(tab);
		}
		if (tabs->stops.empty() && !(tabs->interval > 0.0))
		{
			return nullptr;
		}
		if (PtsLogVerbose())
		{
			std::ostringstream logged;
			for (const PtsTabStop& tab : tabs->stops)
			{
				logged << " " << "LCRD"[tab.align] << "@" << tab.position << (tab.leader.empty() ? "" : " with a leader");
			}
			logged << ", then every " << tabs->interval;
			static std::mutex mutex;
			static std::set<std::string> seen;
			const std::lock_guard<std::mutex> lock(mutex);
			if (seen.insert(logged.str()).second)
			{
				PtsLog("Tabs:%s\n", logged.str().c_str());
			}
		}
		return tabs;
	}

	/** A digest of a language's hyphenation exceptions, its words and those
		it leaves out, to tell when they change. FNV-1a. */
	uint64_t DigestOf(const HyphenExceptions& exceptions)
	{
		uint64_t digest = 14695981039346656037ull;
		const auto add = [&digest](const UserDictWordList& words)
		{
			for (int32 i = 0; i < words.Length(); i++)
			{
				std::string utf8;
				StringUtils::ConvertWideStringToUTF8(words[i], utf8);
				for (unsigned char c : utf8 + "\n")
				{
					digest = (digest ^ c) * 1099511628211ull;
				}
			}
			digest = (digest ^ 0xFF) * 1099511628211ull;
		};
		add(exceptions.fStrings);
		add(exceptions.fNotStrings);
		return digest;
	}

	/** Reads the text from start to end, one UTF-16 unit per text index. */
	void ReadText(IComposeScanner* composeScanner, TextIndex start, TextIndex end, std::u16string& text)
	{
		text.clear();
		TextIndex index = start;
		while (index < end)
		{
			int32 length = 0;
			TextIterator iter = composeScanner->QueryDataAt(index, nil, &length);
			if (iter.IsNull() || length <= 0)
			{
				break;
			}
			length = std::min(length, static_cast<int32>(end - index));
			for (int32 i = 0; i < length; i++)
			{
				const uint32 character = UTF32TextChar(iter[i]).GetValue();
				text += static_cast<char16_t>(character <= 0xFFFF ? character : 0xFFFD);
			}
			index += length;
		}
	}

	/** Gives the settings ctx.measure and lead glyphs, in the font at the
		paragraph's start: each character's glyph at its advance. */
	void AddMeasure(IComposeScanner* composeScanner, TextIndex paragraphStart, PtsParagraphSettings& settings)
	{
		IDrawingStyle* drawingStyle = composeScanner->GetCompleteStyleAt(paragraphStart);
		if (drawingStyle == nil)
		{
			return;
		}
		drawingStyle->AddRef(); // the run takes over a reference
		const std::shared_ptr<PtsRun> run = std::make_shared<PtsRun>(drawingStyle);
		if (!run->IsValid())
		{
			return;
		}
		settings.shape = [run](const std::u16string& text)
		{
			std::vector<PtsLeadGlyph> glyphs;
			for (const char16_t c : text)
			{
				PtsLeadGlyph glyph;
				glyph.glyph = run->GetFontInstance()->GetGlyphID(UTF32TextChar(c));
				glyph.width = ::ToDouble(run->GetFontInstance()->GetGlyphWidth(glyph.glyph));
				glyphs.push_back(glyph);
			}
			return glyphs;
		};
		const std::function<std::vector<PtsLeadGlyph>(const std::u16string&)> shape = settings.shape;
		settings.measure = [shape](const std::u16string& text)
		{
			double width = 0.0;
			for (const PtsLeadGlyph& glyph : shape(text))
			{
				width += glyph.width;
			}
			return width;
		};
	}

	/** A drawing style's auto leading, as a fraction of its size. Logged the
		first time, as the API doesn't say whether it is a fraction or percent. */
	double AutoFactorOf(IDrawingStyle* drawingStyle)
	{
		const double factor = ::ToDouble(drawingStyle->GetAutoLead());
		static std::once_flag once;
		std::call_once(once, [factor, drawingStyle]
		{
			PtsLog("Auto leading: GetAutoLead %.3f, GetLeading %.2f at %.2f pt, auto %d\n", factor,
				   ::ToDouble(drawingStyle->GetLeading()), ::ToDouble(drawingStyle->GetPointSize()), drawingStyle->UseAutoLeading());
		});
		if (factor <= 0.0)
		{
			return 1.2;
		}
		return factor > 4.0 ? factor / 100.0 : factor;
	}

	/** Restyled runs by everything StyleRuns depends on, as RestyleKey has it.
		Each keeps its stack, so a modifier's address isn't reused while its
		runs are remembered. */
	class Restyles
	{
	public:
		bool Find(const std::string& key, std::vector<PtsStyleRun>& restyled, std::vector<bool>& noBreak)
		{
			std::lock_guard<std::mutex> lock(fMutex);
			const std::map<std::string, Entry>::const_iterator found = fEntries.find(key);
			if (found == fEntries.end())
			{
				return false;
			}
			restyled = found->second.restyled;
			noBreak = found->second.noBreak;
			return true;
		}

		void Add(const std::string& key, const std::vector<PtsStyleRun>& restyled, const std::vector<bool>& noBreak,
				 const PtsModifierStack& stack)
		{
			std::lock_guard<std::mutex> lock(fMutex);
			if (fEntries.size() >= 256)
			{
				fEntries.clear();
			}
			fEntries[key] = Entry{restyled, noBreak, stack};
		}

		void Clear()
		{
			std::lock_guard<std::mutex> lock(fMutex);
			fEntries.clear();
		}

	private:
		struct Entry
		{
			std::vector<PtsStyleRun> restyled;
			std::vector<bool> noBreak;
			PtsModifierStack stack;
		};
		std::map<std::string, Entry> fEntries;
		std::mutex fMutex;
	};

	Restyles& GetRestyles()
	{
		static Restyles restyles;
		return restyles;
	}

	/** Paragraphs' hyphenation points, by everything PtsHyphenate finds them from. */
	class Hyphens
	{
	public:
		bool Find(const std::string& key, std::vector<int>& hyphens)
		{
			std::lock_guard<std::mutex> lock(fMutex);
			const std::map<std::string, std::vector<int>>::const_iterator found = fHyphens.find(key);
			if (found == fHyphens.end())
			{
				return false;
			}
			hyphens = found->second;
			return true;
		}

		void Add(const std::string& key, const std::vector<int>& hyphens)
		{
			std::lock_guard<std::mutex> lock(fMutex);
			if (fHyphens.size() >= 1024)
			{
				fHyphens.clear();
			}
			fHyphens[key] = hyphens;
		}

	private:
		std::map<std::string, std::vector<int>> fHyphens;
		std::mutex fMutex;
	};

	Hyphens& GetHyphens()
	{
		static Hyphens hyphens;
		return hyphens;
	}

	/** @return kTrue for a character that is right to left, or may make
		text so: Hebrew, Arabic and the scripts between and after them up to
		Arabic Extended, their presentation forms, and the right-to-left
		marks, embeddings, overrides and isolates. */
	bool16 MayBeRightToLeft(char16_t c)
	{
		return (c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF) ||
			c == 0x200F || c == 0x202B || c == 0x202E || c == 0x2067;
	}

	void ReadKashida(IComposeScanner* composeScanner, IDrawingStyle* startStyle, IJustificationStyle* justification,
					 const std::u16string& text, const PMReal& width, bool16 mixed, PtsParagraphSettings& settings);

	/** Reads the paragraph's direction, its bidi levels if it has
		right-to-left text, and kashida from its Justification settings
		(plan-scripts.md, P.4 and P.6). A right-to-left paragraph's hooks see
		its left and right indents swapped, as they see its lines mirrored:
		indents.left is the start side's. */
	void ReadDirections(IComposeScanner* composeScanner, IDrawingStyle* startStyle, TextIndex paragraphEnd,
						PtsParagraphSettings& settings)
	{
		std::u16string read;
		if (settings.text.empty())
		{
			ReadText(composeScanner, settings.paragraphStart, paragraphEnd, read);
		}
		const std::u16string& text = settings.text.empty() ? read : settings.text;
		const bool16 mixed = std::any_of(text.begin(), text.end(), [](char16_t c) { return MayBeRightToLeft(c); });
		// Text HarfBuzz shapes, though left to right (plan-scripts.md, Q.1):
		// Chinese and Japanese too, for chws and their punctuation's aki (R.4).
		const bool16 complex = PtsCanShape() &&
			std::any_of(text.begin(), text.end(), [](char16_t c) { return PtsIsComplex(c) || PtsIsCjk(c); });

		// InDesign's Paragraph Direction (Middle East editions), unless a
		// modifier's Direction says otherwise. Auto is the first strong
		// letter's: right to left only if the text may be.
		InterfacePtr<ICompositionStyle> composition(startStyle, UseDefaultIID());
		PtsDirection asked = composition != nil && composition->GetParagraphDirection() == ICompositionStyle::kParagraphDirRTL
			? kPtsRightToLeft : kPtsLeftToRight;
		PtsParagraphDirection directed = kPtsParagraphLeftToRight;
		if (PtsDirectionOf(settings.stack, PtsContextOf(settings, PtsLineStart(), PtsSpan()), directed))
		{
			asked = directed == kPtsParagraphRightToLeft ? kPtsRightToLeft
				: directed == kPtsParagraphAuto && mixed ? kPtsAutoDirection : kPtsLeftToRight;
		}
		PtsBidiLevels levels;
		if (asked != kPtsLeftToRight || mixed || complex)
		{
			PtsResolveLevels(text, asked, levels);
		}
		settings.style.rtl = asked == kPtsRightToLeft || (asked == kPtsAutoDirection && levels.level % 2 == 1);
		if (settings.style.rtl)
		{
			std::swap(settings.style.indents.left, settings.style.indents.right);
		}

		if (settings.style.rtl || mixed || complex)
		{
			settings.levels.levels = levels.levels;
			settings.levels.level = levels.level;
			settings.levels.trailing.resize(text.size());
			for (size_t i = 0; i < text.size(); i++)
			{
				// A footnote or endnote reference (U+0004, U+0005, boundary
				// neutrals) goes with the character before it, its word, even
				// at a line's end.
				const bool footnote = text[i] == kTextChar_FootnoteMarker || text[i] == kTextChar_EndnoteMarker;
				if (footnote && i > 0 && i < settings.levels.levels.size())
				{
					settings.levels.levels[i] = settings.levels.levels[i - 1];
				}
				settings.levels.trailing[i] = !footnote && PtsIsBidiTrailing(text[i]);
			}
			settings.bidi = std::any_of(levels.levels.begin(), levels.levels.end(),
										[&levels](uint8_t level) { return level != levels.level; });
			settings.scripts = PtsScriptRuns(text);
			if (settings.text.empty())
			{
				settings.text = read; // the context its runs are shaped in
			}
		}
		// Where lines break inside Thai and the scripts like it, and beside
		// Chinese and Japanese, at the paragraph's strictness (R.2).
		InterfacePtr<IHyphenationStyle> hyphenationStyle(startStyle, UseDefaultIID());
		InterfacePtr<ILanguage> language(hyphenationStyle != nil ? hyphenationStyle->QueryLanguage() : nil);
		settings.language = language != nil ? language->GetICULocaleString() : std::string();
		// A modifier's languageSettings (the Japanese modifier's) over
		// InDesign's: how strict, the spacing and the line edges (R.6).
		const PtsLanguageSettings given = PtsLanguageSettingsOf(settings.stack, PtsContextOf(settings, PtsLineStart(), PtsSpan()));
		if (!given.lineBreak.empty())
		{
			settings.lineBreak = given.lineBreak;
		}
		settings.wordBreaks = PtsWordBreaks(text, settings.language, settings.lineBreak);
		settings.cjkText = std::any_of(text.begin(), text.end(), [](char16_t c) { return PtsIsCjk(c); });
		if (settings.cjkText)
		{
			// Push In First from InDesign's kinsoku type, which means nothing
			// without a kinsoku set: an English InDesign has none (R.0).
			InterfacePtr<IMojikumiStyle> mojikumi(startStyle, UseDefaultIID());
			settings.pushIn = mojikumi != nil && mojikumi->GetKinsokuTable() != kInvalidUID &&
							  mojikumi->GetKinsokuType() == IMojikumiStyle::kKinsoku_PushInFirst;
			// Hanging (burasagari) from its hanging type, also only with a
			// kinsoku set (R.5).
			settings.cjk.hang = mojikumi != nil && mojikumi->GetKinsokuTable() != kInvalidUID &&
								mojikumi->GetKinsokuHangType() != IMojikumiStyle::kKinsokuHang_None;
			if (given.autospace >= 0)
			{
				settings.cjk.autospace = given.autospace > 0;
			}
			if (!std::isnan(given.cjkMax))
			{
				settings.cjk.max = given.cjkMax;
			}
			if (given.lineHead >= 0)
			{
				settings.cjk.lineHead = static_cast<PtsCjk::LineHead>(given.lineHead);
			}
			if (given.jis >= 0)
			{
				settings.cjk.jis = given.jis > 0;
			}
			if (given.hang >= 0)
			{
				settings.cjk.hang = given.hang > 0;
			}
			if (given.pushIn >= 0)
			{
				settings.pushIn = given.pushIn > 0;
			}
		}
		if (std::any_of(text.begin(), text.end(), [](char16_t c) { return PtsIsUnspaced(c); }) && !settings.wordBreaks.empty())
		{
			settings.wordGap = PtsWordGapOf(settings.stack, PtsContextOf(settings, PtsLineStart(), PtsSpan()), PtsWordGap());
		}

		InterfacePtr<IJustificationStyle> justification(startStyle, UseDefaultIID());
		const PMReal width = justification != nil ? justification->GetKashidaWidth() : PMReal(0.0);
		const int method = justification != nil ? static_cast<int>(justification->GetJustificationMethod()) : -1;
		ReadKashida(composeScanner, startStyle, justification, text, width, mixed, settings);
		if (PtsLogVerbose())
		{
			// Once for each paragraph and what it was read as.
			static std::set<std::string> logged;
			char line[200];
			std::snprintf(line, sizeof(line), "Paragraph at %d: %s, %s, justification method %d, kashida width %.2f: kashida %s, "
						  "at most %.3f em, %d words with kashida points\n", settings.paragraphStart, settings.style.rtl ? "right to left" : "left to right",
						  settings.bidi ? "both directions" : "one direction", method, ::ToDouble(width),
						  settings.kashida.enabled ? "on" : "off", settings.kashida.max, static_cast<int>(settings.kashidaWords.size()));
			if (logged.insert(line).second)
			{
				PtsLog("%s", line);
			}
		}
	}

	/** Kashida from the Justification settings: on for any method but
		Standard, in a paragraph with right-to-left text, if its start's font
		has a tatweel (ReadDirections); its points whether on or not. */
	void ReadKashida(IComposeScanner* composeScanner, IDrawingStyle* startStyle, IJustificationStyle* justification,
					 const std::u16string& text, const PMReal& width, bool16 mixed, PtsParagraphSettings& settings)
	{
		if (!mixed)
		{
			return;
		}
		// Its words' joins, even with its kashida off, as a modifier may turn
		// it on (the Kashida modifier); less the letters with Insert Kashidas off.
		for (PtsKashidaWord& word : PtsKashidaWords(text))
		{
			std::vector<PtsKashidaPoint> joins;
			for (const PtsKashidaPoint& point : word.joins)
			{
				InterfacePtr<const IAttrReport> report(composeScanner->QueryAttributeAt(settings.paragraphStart + point.charIndex,
																					   settings.paragraphStart + point.charIndex + 1,
																					   kKashidaAttrBoss));
				InterfacePtr<const IKashidaAttr> off(report, UseDefaultIID());
				if (off == nil || off->Get() != IKashidaAttr::kKashidaOff)
				{
					joins.push_back(point);
				}
			}
			if (!joins.empty())
			{
				word.joins = joins;
				settings.kashidaWords.push_back(word);
			}
		}
		if (justification == nil || justification->GetJustificationMethod() == IJustificationStyle::kJustifMethodDefault ||
			width <= 0.0)
		{
			return;
		}
		// Kashida Width counts tatweels; the engine's limit is in ems.
		InterfacePtr<IFontInstance> font(startStyle->QueryFontInstance(kFalse /*horizontal*/));
		const PMReal size = startStyle->GetPointSize();
		const Text::GlyphID tatweel = font != nil ? font->GetGlyphID(UTF32TextChar(0x0640)) : kInvalidGlyphID;
		const PMReal tatweelWidth = tatweel != kInvalidGlyphID && tatweel != 0 ? font->GetGlyphWidth(tatweel) : PMReal(0.0);
		if (tatweelWidth <= 0.0 || size <= 0.0)
		{
			return; // the font has no tatweel to draw a kashida with
		}
		settings.kashida.enabled = true;
		settings.kashida.max = ::ToDouble(width * tatweelWidth / size);
	}

	/** The stack, text, runs and ctx StyleRuns is called with, as a key. */
	std::string RestyleKey(const PtsParagraphSettings& settings, const std::vector<PtsStyleRun>& given)
	{
		std::ostringstream key;
		key.precision(17);
		for (const std::shared_ptr<const PtsModifier>& modifier : settings.stack)
		{
			key << modifier.get() << ",";
		}
		for (const PtsStyleRun& run : given)
		{
			key << "|" << run.start << " " << run.end << " " << run.fontSize << " " << run.leading << " " << run.autoLeading << " "
				<< run.noBreak;
		}
		key << "|" << settings.state << "|" << settings.frame.x << " " << settings.frame.y << " " << settings.frame.width << " "
			<< settings.frame.height << "|" << settings.style.indents.left << " " << settings.style.indents.right << " "
			<< settings.style.indents.firstLine << "|" << settings.hasNextText << "|";
		const std::u16string& next = settings.nextText;
		key.write(reinterpret_cast<const char*>(settings.text.data()), settings.text.size() * sizeof(char16_t));
		key << "|";
		key.write(reinterpret_cast<const char*>(next.data()), next.size() * sizeof(char16_t));
		return key.str();
	}

	/** @return the PTS modifiers attribute's JSON at index, the paragraph's
		own or its style's; empty if it isn't set. */
	std::string ModifiersAttributeAt(IComposeScanner* composeScanner, TextIndex index)
	{
		InterfacePtr<const IAttrReport> report(composeScanner->QueryAttributeAt(index, index + 1, kPtsModifiersAttrBoss));
		InterfacePtr<const ITextAttrWideString> value(report, UseDefaultIID());
		std::string json;
		if (value != nil)
		{
			StringUtils::ConvertWideStringToUTF8(value->GetString(), json);
		}
		return json;
	}
}

/*
*/
bool16 PtsGetParagraphSettings(IComposeScanner* composeScanner, const PtsTextServices& services,
								TextIndex index, TextIndex paragraphStart, TextIndex paragraphEnd,
								const PtsFrame& frame, PtsParagraphSettings& settings)
{
	const PtsTimer timer(kPtsTimeSettings);
	if (!PtsGetParagraphStack(composeScanner, index, paragraphStart, paragraphEnd, settings))
	{
		return kFalse;
	}
	if (settings.spine != kPtsNotSpine)
	{
		// Flush to the page's side the spine is on, or the other. A
		// right-to-left paragraph's lines start at its right, as align 0.
		const PtsSpineSide side = services.spineSide ? services.spineSide() : kPtsSpineLeft;
		const bool right = (settings.spine == kPtsTowardsSpine) == (side == kPtsSpineRight);
		settings.stack = PtsAlignmentStack(right != static_cast<bool>(settings.style.rtl) ? kPtsAlignRight : kPtsAlignLeft);
	}
	settings.frame = frame;
	if (settings.tabs != nullptr)
	{
		settings.tabs->origin = frame.x;
		settings.tabs->indent = settings.style.indents.left;
		if (settings.style.rtl)
		{
			// InDesign's tab ruler is from the frame's left edge in a
			// right-to-left paragraph too, its stops' sides as they are on
			// the page: in the mirrored frame (plan-scripts.md A.5), from the
			// right edge, Left and Right swapped. The stops every interval
			// after them stay from the start, the right; no ruler shows them.
			std::vector<PtsTabStop>& stops = settings.tabs->stops;
			for (PtsTabStop& stop : stops)
			{
				stop.position = frame.width - stop.position;
				stop.align = stop.align == PtsTabStop::kLeft ? PtsTabStop::kRight
					: stop.align == PtsTabStop::kRight ? PtsTabStop::kLeft : stop.align;
			}
			std::reverse(stops.begin(), stops.end());
		}
	}
	PtsOpticalMargin(composeScanner, services, paragraphStart, settings);
	if (PtsHasParagraphState(settings.stack))
	{
		settings.state = PtsStateBefore(composeScanner, services, paragraphStart, frame);
	}
	PtsRestyle(composeScanner, settings);
	PtsHyphenate(composeScanner, services, paragraphEnd, settings);
	return kTrue;
}

/*
*/
void PtsOpticalMargin(IComposeScanner* composeScanner, const PtsTextServices& services, TextIndex paragraphStart,
					  PtsParagraphSettings& settings)
{
	settings.opticalMargin = 0.0;
	settings.edgeAlign = nullptr;
	const IStoryOptions* options = services.storyOptions ? services.storyOptions() : nil;
	if (composeScanner == nil || options == nil || !services.edgeAlign)
	{
		return;
	}
	const ClassID method = options->GetEdgeAlignMethod();
	if (method == kEdgeAlignOffBoss || method == kInvalidClass)
	{
		return;
	}
	InterfacePtr<IDrawingStyle> style(composeScanner->GetCompleteStyleAt(paragraphStart), UseDefaultIID());
	InterfacePtr<ICompositionStyle> composition(style, UseDefaultIID());
	if (composition != nil && composition->GetIgnoreEdgeAlignment())
	{
		return;
	}
	settings.edgeAlign = services.edgeAlign(method);
	settings.opticalMargin = settings.edgeAlign != nullptr ? ::ToDouble(options->GetParagraphBodySize()) : 0.0;
}

/*
*/
void PtsHyphenate(IComposeScanner* composeScanner, const PtsTextServices& services, TextIndex paragraphEnd,
				  PtsParagraphSettings& settings)
{
	settings.hyphens.clear();
	const PtsHyphenation& hyphenation = settings.hyphenation;
	if (composeScanner == nil || !hyphenation.enabled)
	{
		return;
	}
	std::u16string read;
	if (settings.text.empty())
	{
		ReadText(composeScanner, settings.paragraphStart, paragraphEnd, read);
	}
	const std::u16string& text = settings.text.empty() ? read : settings.text;

	// Each run's language, which hyphenates its words, and the key the points are kept by.
	struct Languages : std::vector<std::pair<int, ILanguage*>>
	{
		~Languages()
		{
			for (const std::pair<int, ILanguage*>& run : *this)
			{
				if (run.second != nil)
				{
					run.second->Release();
				}
			}
		}
	} languages;
	std::ostringstream key;
	key << hyphenation.discretionaryOnly << " " << hyphenation.minWord << " " << hyphenation.minBefore << " "
		<< hyphenation.minAfter << " " << hyphenation.capitalized << " " << hyphenation.notLastWord;
	// The document's exceptions, which its points are kept by too.
	bool16 checkUserDictionary = kFalse;
	IHyphenationExceptions* exceptions =
		!hyphenation.discretionaryOnly && services.exceptions ? services.exceptions(&checkUserDictionary) : nil;
	key << " " << checkUserDictionary;
	for (int k = 0; k < static_cast<int>(text.size());)
	{
		IDrawingStyle* drawingStyle = nil;
		int32 count = 0;
		TextIterator iter = composeScanner->QueryDataAt(settings.paragraphStart + k, &drawingStyle, &count);
		if (iter.IsNull() || drawingStyle == nil || count <= 0)
		{
			if (drawingStyle != nil)
			{
				drawingStyle->Release();
			}
			break;
		}
		InterfacePtr<IHyphenationStyle> hyphenationStyle(drawingStyle, UseDefaultIID());
		InterfacePtr<ILanguage> language(hyphenationStyle != nil ? hyphenationStyle->QueryLanguage() : nil);
		drawingStyle->Release();
		key << "|" << k << " " << (language != nil ? ::GetUID(language).Get() : 0);
		const HyphenExceptions* languageExceptions = nullptr;
		if (exceptions != nil && language != nil && exceptions->GetHyphenExceptionsByLanguage(&languageExceptions, language) &&
			languageExceptions != nullptr)
		{
			key << " " << DigestOf(*languageExceptions);
		}
		languages.push_back(std::make_pair(k, language.forget()));
		k += count;
	}
	key << "|";
	key.write(reinterpret_cast<const char*>(text.data()), text.size() * sizeof(char16_t));
	if (GetHyphens().Find(key.str(), settings.hyphens))
	{
		return;
	}

	const auto isLetter = [](char16_t c)
	{
		return (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z') || (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7) ||
			   (c >= 0x1E00 && c <= 0x1EFF);
	};
	const auto languageAt = [&languages](int k)
	{
		const ILanguage* language = nullptr;
		for (const std::pair<int, ILanguage*>& run : languages)
		{
			if (run.first <= k)
			{
				language = run.second;
			}
		}
		return language;
	};
	// The last word's start, if it may not hyphenate.
	int lastWord = static_cast<int>(text.size());
	if (hyphenation.notLastWord)
	{
		while (lastWord > 0 && !isLetter(text[lastWord - 1]))
		{
			lastWord--;
		}
		while (lastWord > 0 && (isLetter(text[lastWord - 1]) || text[lastWord - 1] == kTextChar_DiscretionaryHyphen))
		{
			lastWord--;
		}
	}

	static bool logged = false;
	const int length = static_cast<int>(text.size());
	for (int start = 0; start < length;)
	{
		if (!isLetter(text[start]))
		{
			start++;
			continue;
		}
		int end = start;
		std::u16string word;
		std::vector<int> discretionary;
		// One just before the word keeps it whole, as in InDesign.
		const bool leading = start > 0 && text[start - 1] == kTextChar_DiscretionaryHyphen;
		while (end < length && (isLetter(text[end]) || text[end] == kTextChar_DiscretionaryHyphen))
		{
			if (text[end] == kTextChar_DiscretionaryHyphen)
			{
				discretionary.push_back(end + 1);
			}
			else
			{
				word += text[end];
			}
			end++;
		}
		if (start >= lastWord)
		{
			break;
		}
		if (!discretionary.empty() || leading)
		{
			for (int k : discretionary)
			{
				if (start < k - 1 && k < end)
				{
					settings.hyphens.push_back(k);
				}
			}
			start = end;
			continue;
		}
		const int letters = static_cast<int>(word.size());
		bool lower = false;
		for (int k = 1; k < letters; k++)
		{
			lower = lower || (word[k] >= u'a' && word[k] <= u'z');
		}
		const bool capitalized = word[0] >= u'A' && word[0] <= u'Z' && lower; // all capitals aren't
		if (!hyphenation.discretionaryOnly && letters >= hyphenation.minWord && (hyphenation.capitalized || !capitalized))
		{
			WideString wide;
			for (char16_t c : word)
			{
				wide.Append(UTF32TextChar(c));
			}
			// A word in the exceptions takes their points, none if they give
			// none; others the hyphenator's.
			const ILanguage* language = languageAt(start);
			IHyphenatedWord* found = exceptions != nil ? exceptions->LookupExceptionWord(TextCharBuffer(wide), language,
																						 static_cast<int16>(hyphenation.minAfter),
																						 static_cast<int16>(hyphenation.minBefore))
													   : nil;
			const bool exception = found != nil;
			if (!exception && services.hyphenator)
			{
				IHyphenationService* hyphenator = services.hyphenator(language);
				if (hyphenator != nil)
				{
					hyphenator->CheckUserDictionary(checkUserDictionary);
					found = hyphenator->Hyphenate(TextCharBuffer(wide), kLinguisticService_Algorithm,
												  static_cast<uint16>(hyphenation.minAfter), static_cast<uint16>(hyphenation.minBefore));
				}
			}
			InterfacePtr<IHyphenatedWord> hyphenated(found);
			std::string points;
			for (int32 n = 0; hyphenated != nil && n < hyphenated->GetPointCount(); n++)
			{
				// The index is the letter before the hyphen's, from 0: "ser-vice" gives 2,
				// as IHyphenatedWord.h says (the SDK's hyphenator sample counts differently).
				const int index = hyphenated->GetIndexOfPoint(n) + 1;
				if (hyphenated->GetQualityOfPoint(n) > IHyphenatedWord::kNoHyphenPoint && index >= hyphenation.minBefore &&
					letters - index >= hyphenation.minAfter)
				{
					settings.hyphens.push_back(start + index);
					points += (points.empty() ? "" : ", ") + std::to_string(index);
				}
			}
			if (!logged || (exception && PtsLogVerbose()))
			{
				logged = true;
				std::string utf8;
				StringUtils::ConvertWideStringToUTF8(wide, utf8);
				PtsLog("Hyphenation: \"%s\" has points after %s letters%s\n", utf8.c_str(),
					   points.empty() ? "no" : points.c_str(), exception ? ", from the exceptions" : " (logged once)");
			}
		}
		start = end;
	}
	GetHyphens().Add(key.str(), settings.hyphens);
}

/*
*/
void PtsRestyle(IComposeScanner* composeScanner, PtsParagraphSettings& settings)
{
	settings.restyled.clear();
	settings.noBreak.clear();
	if (composeScanner == nil || settings.text.empty() || !PtsHasStyleRuns(settings.stack))
	{
		return;
	}
	// The text's own runs, and each one's auto leading factor.
	const int length = static_cast<int>(settings.text.size());
	std::vector<PtsStyleRun> given;
	std::vector<double> autoFactors;
	for (int k = 0; k < length;)
	{
		IDrawingStyle* drawingStyle = nil;
		int32 count = 0;
		TextIterator iter = composeScanner->QueryDataAt(settings.paragraphStart + k, &drawingStyle, &count);
		if (iter.IsNull() || drawingStyle == nil || count <= 0)
		{
			if (drawingStyle != nil)
			{
				drawingStyle->Release();
			}
			return;
		}
		PtsStyleRun run;
		run.start = k;
		run.end = std::min(k + count, length);
		run.fontSize = ::ToDouble(drawingStyle->GetPointSize());
		run.leading = ::ToDouble(drawingStyle->GetLeading());
		run.autoLeading = drawingStyle->UseAutoLeading();
		InterfacePtr<ICompositionStyle> compositionStyle(drawingStyle, UseDefaultIID());
		run.noBreak = compositionStyle != nil && compositionStyle->GetNoBreak();
		given.push_back(run);
		autoFactors.push_back(AutoFactorOf(drawingStyle));
		drawingStyle->Release();
		k = run.end;
	}

	const std::string key = RestyleKey(settings, given);
	if (GetRestyles().Find(key, settings.restyled, settings.noBreak))
	{
		return;
	}
	PtsLineContext ctx = PtsContextOf(settings, PtsLineStart(), PtsSpan());
	const std::vector<PtsStyleRun> runs = PtsRestyleRuns(settings.stack, given, length, ctx);

	// Each character's No Break, as the modifiers left it.
	std::vector<bool> noBreak(length, false);
	for (const PtsStyleRun& run : runs)
	{
		for (int k = std::max(run.start, 0); k < std::min(run.end, length); k++)
		{
			noBreak[k] = run.noBreak;
		}
	}

	// Where the runs differ from the text's own, with "auto" in points.
	size_t g = 0;
	for (const PtsStyleRun& run : runs)
	{
		for (int k = run.start; k < run.end;)
		{
			while (g + 1 < given.size() && given[g].end <= k)
			{
				g++;
			}
			PtsStyleRun piece = run;
			piece.start = k;
			piece.end = std::min(run.end, given[g].end);
			piece.leading = run.autoLeading ? autoFactors[g] * run.fontSize : run.leading;
			piece.autoLeading = false;
			const bool same = std::abs(piece.fontSize - given[g].fontSize) < 1e-6 &&
							  std::abs(piece.leading - given[g].leading) < 1e-6;
			if (!same)
			{
				if (!settings.restyled.empty() && settings.restyled.back().end == piece.start &&
					settings.restyled.back().fontSize == piece.fontSize && settings.restyled.back().leading == piece.leading)
				{
					settings.restyled.back().end = piece.end;
				}
				else
				{
					settings.restyled.push_back(piece);
				}
			}
			k = piece.end;
		}
	}
	settings.noBreak = noBreak;
	GetRestyles().Add(key, settings.restyled, settings.noBreak, settings.stack);
	PtsLog("Restyled the paragraph at %d: %d runs resized\n", settings.paragraphStart, static_cast<int>(settings.restyled.size()));
}

/*
*/
extern char** environ;

bool PtsOpenUserModifierFolder()
{
	const std::string folder = UserModifierFolder(ModifierFolder());
	if (folder.empty())
	{
		return false;
	}
	// open returns as soon as the Finder has the folder.
	char* const arguments[] = {const_cast<char*>("/usr/bin/open"), const_cast<char*>(folder.c_str()), nullptr};
	pid_t pid = 0;
	if (::posix_spawn(&pid, arguments[0], nullptr, nullptr, arguments, environ) != 0)
	{
		return false;
	}
	int status = 0;
	return ::waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

void PtsReloadModifiers()
{
	// Loaded before the old host is let go, and without holding the lock the
	// stacks take it under.
	const std::shared_ptr<PtsScriptHost> host = LoadScriptHost();
	{
		std::lock_guard<std::mutex> lock(gHostMutex);
		gHost = host;
		gHostLoaded = true;
	}
	GetStacks().Clear();
	GetRestyles().Clear();
	PtsForgetReplays();
}

/*
*/
bool PtsCheckModifierStack(const std::vector<PtsModifierUse>& stack, std::string& error)
{
	const std::shared_ptr<PtsScriptHost> host = GetScriptHost();
	for (const PtsModifierUse& use : stack)
	{
		if (host != nullptr ? host->Find(use.id, use.params, error) == nullptr : PtsFindModifier(use.id) == nullptr)
		{
			if (host == nullptr)
			{
				error = "no C++ modifier \"" + use.id + "\"";
			}
			return false;
		}
	}
	return true;
}

/*
*/
std::vector<std::string> PtsModifierIDs()
{
	const std::shared_ptr<PtsScriptHost> host = GetScriptHost();
	return host != nullptr ? host->GetIDs() : std::vector<std::string>{"justify", "semi-justify", "align-center"};
}

/*
*/
std::vector<PtsModifierInfo> PtsModifierInfos()
{
	std::vector<PtsModifierInfo> infos;
	const std::shared_ptr<PtsScriptHost> host = GetScriptHost();
	for (const std::string& id : PtsModifierIDs())
	{
		PtsModifierInfo info;
		info.id = id;
		info.name = id;
		std::string json;
		std::string error;
		if (host != nullptr && host->Describe(id, json) && !PtsParseModifierInfo(id, json, info, error))
		{
			PtsLog("The modifier \"%s\" can't describe itself: %s\n", id.c_str(), error.c_str());
		}
		infos.push_back(info);
	}
	return infos;
}

/*
*/
PtsSpineSide PtsSpineSideOf(IDataBase* db, UID frame)
{
	if (db == nil)
	{
		return kPtsSpineLeft;
	}
	InterfacePtr<IHierarchy> hierarchy(db, frame, UseDefaultIID());
	const UID page = hierarchy != nil ? Utils<ILayoutUtils>()->GetOwnerPageUID(hierarchy) : kInvalidUID;
	if (page != kInvalidUID && db->GetClass(page) == kPageBoss)
	{
		switch (Utils<ILayoutUtils>()->GetPageType(UIDRef(db, page)))
		{
		case kLeftPage:
			return kPtsSpineRight;
		case kRightPage:
			return kPtsSpineLeft;
		default:
			break;
		}
	}
	return Utils<ILayoutUtils>()->GetDocumentPageBinding(UIDRef(db, db->GetRootUID())) == kRightToLeftBinding
		? kPtsSpineRight : kPtsSpineLeft;
}

/*
*/
PtsFrame PtsFrameOf(const PMRect& bounds)
{
	PtsFrame frame;
	frame.x = ::ToDouble(bounds.Left());
	frame.y = ::ToDouble(bounds.Top());
	frame.width = ::ToDouble(bounds.Width());
	frame.height = ::ToDouble(bounds.Height());
	return frame;
}

/*
*/
bool16 PtsGetParagraphStack(IComposeScanner* composeScanner, TextIndex index, TextIndex paragraphStart,
							TextIndex paragraphEnd, PtsParagraphSettings& settings)
{
	settings = PtsParagraphSettings();
	if (composeScanner == nil)
	{
		return kFalse;
	}
	bool scripted = false;
	const std::string attribute = ModifiersAttributeAt(composeScanner, index);
	if (!attribute.empty())
	{
		settings.stack = GetStacks().StackOf(attribute, &scripted);
	}
	settings.paragraphStart = paragraphStart;
	if (scripted && !settings.stack.empty())
	{
		ReadText(composeScanner, paragraphStart, paragraphEnd, settings.text);
		AddMeasure(composeScanner, paragraphStart, settings);
	}
	if (scripted && PtsHasParagraphState(settings.stack))
	{
		InterfacePtr<ITextModel> textModel(composeScanner, UseDefaultIID());
		const TextIndex storyEnd = textModel != nil ? textModel->TotalLength() : paragraphEnd;
		int32 length = 0;
		if (paragraphEnd < storyEnd && composeScanner->FindSurroundingParagraph(paragraphEnd, &length) == paragraphEnd && length > 0)
		{
			ReadText(composeScanner, paragraphEnd, paragraphEnd + length, settings.nextText);
			settings.hasNextText = true;
		}
	}

	// The compose scanner's styles aren't AddRef'd, and asking it for one may
	// release one it gave before: a reference each, or the first may be gone
	// by the time it's read (a crash, rebuilding a line while composing).
	InterfacePtr<IDrawingStyle> drawingStyle(composeScanner->GetCompleteStyleAt(index), UseDefaultIID());
	InterfacePtr<IDrawingStyle> startStyle(composeScanner->GetCompleteStyleAt(paragraphStart), UseDefaultIID());
	if (startStyle != nil)
	{
		settings.style.fontSize = ::ToDouble(startStyle->GetPointSize());
		settings.style.leading = ::ToDouble(startStyle->GetLeading());
		settings.style.autoLeading = startStyle->UseAutoLeading();
		InterfacePtr<ICompositionStyle> startComposition(startStyle, UseDefaultIID());
		if (startComposition != nil)
		{
			settings.style.indents.left = ::ToDouble(startComposition->IndentLeftBody());
			settings.style.indents.right = ::ToDouble(startComposition->IndentRightBody());
			settings.style.indents.firstLine = ::ToDouble(startComposition->IndentLeftFirst());
		}
	}
	InterfacePtr<ICompositionStyle> compositionStyle(drawingStyle, UseDefaultIID());
	if (settings.stack.empty() && compositionStyle != nil)
	{
		const ICompositionStyle::TextAlignment alignment = compositionStyle->GetParagraphAlignment();
		settings.stack = PtsAlignmentStack(AlignmentOf(alignment));
		settings.spine = alignment == ICompositionStyle::kTextAlignToBinding ? kPtsTowardsSpine
			: alignment == ICompositionStyle::kTextAlignAwayBinding ? kPtsAwayFromSpine : kPtsNotSpine;
	}
	settings.tabs = TabsOf(compositionStyle);
	InterfacePtr<IJustificationStyle> justificationStyle(drawingStyle, UseDefaultIID());
	if (justificationStyle != nil)
	{
		PMReal minimum = 0.0;
		PMReal desired = 0.0;
		PMReal maximum = 0.0;
		justificationStyle->GetWordspace(&minimum, &desired, &maximum);
		settings.wordSpacing.min = ::ToDouble(minimum);
		settings.wordSpacing.desired = ::ToDouble(desired);
		settings.wordSpacing.max = ::ToDouble(maximum);
		justificationStyle->GetLetterspace(&minimum, &desired, &maximum);
		settings.letterSpacing.min = ::ToDouble(minimum);
		settings.letterSpacing.desired = ::ToDouble(desired);
		settings.letterSpacing.max = ::ToDouble(maximum);
		justificationStyle->GetGlyphscale(&minimum, &desired, &maximum);
		settings.glyphScaling.min = ::ToDouble(minimum);
		settings.glyphScaling.desired = ::ToDouble(desired);
		settings.glyphScaling.max = ::ToDouble(maximum);
	}
	InterfacePtr<IHyphenationStyle> hyphenationStyle(startStyle, UseDefaultIID());
	if (hyphenationStyle != nil)
	{
		PtsHyphenation& hyphenation = settings.hyphenation;
		const IHyphenationStyle::HyphenationMethod method = hyphenationStyle->GetHyphenationMethod();
		hyphenation.enabled = method != IHyphenationStyle::kHyphensOff;
		hyphenation.discretionaryOnly = method == IHyphenationStyle::kHyphensManual;
		hyphenation.minWord = hyphenationStyle->ShortestWord();
		hyphenation.minBefore = hyphenationStyle->MinCharsBefore();
		hyphenation.minAfter = hyphenationStyle->MinCharsAfter();
		hyphenation.limit = hyphenationStyle->GetLadderLimit();
		hyphenation.capitalized = hyphenationStyle->HyphenateCapitalized();
		hyphenation.notLastWord = hyphenationStyle->PreventLastWordHyphen();
		hyphenation.notAcrossParcels = hyphenationStyle->GetPreventCrossFrameHyphen();
		const double factor = hyphenationStyle->GetHyphenationPenaltyFactor();
		// The slider's weight over 5, as engine.js's hyphenFactor: 0 to 2.
		hyphenation.factor = std::isfinite(factor) ? std::sqrt(std::min(std::max(factor, 0.0), 4.0)) : 1.0;
		hyphenation.penalty = std::min(50.0 * hyphenation.factor, kPtsForbidden - 1.0);
		hyphenation.zone = std::max(::ToDouble(hyphenationStyle->HyphenationZone()), 0.0);
		// Each slider position once, so what it gives can be read off.
		static std::mutex mutex;
		static std::set<double> factors;
		const std::lock_guard<std::mutex> lock(mutex);
		if (factors.insert(factor).second)
		{
			PtsLog("Hyphenation: method %d, penalty factor %.4f (a hyphen costs %.1f), zone %.2f, last line penalty %.3f\n",
				   static_cast<int>(method), factor, hyphenation.penalty, hyphenation.zone,
				   hyphenationStyle->GetLastLineHyphenPenalty());
		}
	}
	settings.style.wordSpacing = settings.wordSpacing;
	settings.style.letterSpacing = settings.letterSpacing;
	settings.style.glyphScaling = settings.glyphScaling;
	ReadDirections(composeScanner, startStyle, paragraphEnd, settings);
	return kTrue;
}

// End, PtsParagraphSettings.cpp.
