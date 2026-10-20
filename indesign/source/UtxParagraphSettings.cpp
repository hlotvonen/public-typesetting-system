//========================================================================================
//
//  A paragraph's settings for the engine: its modifiers and word spacing.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <cmath>
#include <dlfcn.h>
#include <mutex>
#include <set>
#include <sstream>
#include <string>

// Interface includes:
#include "IAttrReport.h"
#include "IComposeScanner.h"
#include "ICompositionStyle.h"
#include "IDrawingStyle.h"
#include "IFontInstance.h"
#include "IJustificationStyle.h"
#include "ITextAttrWideString.h"
#include "ITextModel.h"

// General includes:
#include "StringUtils.h"
#include "TextID.h"

// Project includes:
#include "UtxID.h"
#include "UtxLog.h"
#include "UtxModifierUse.h"
#include "UtxParagraphSettings.h"
#include "UtxReplay.h"
#include "UtxScript.h"
#include "UtxText.h"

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

	/** The modifier files, loaded once, when first needed. Null if they can't be. */
	std::shared_ptr<UtxScriptHost> GetScriptHost()
	{
		static std::once_flag once;
		static std::shared_ptr<UtxScriptHost> host;
		std::call_once(once, []
		{
			const std::string folder = ModifierFolder();
			std::string error;
			host = UtxScriptHost::Load(folder, [](const std::string& message)
			{
				UtxLog("%s\n", message.c_str());
			}, error);
			if (host == nullptr)
			{
				UtxLog("The modifier files in %s can't be loaded, so Untext's C++ modifiers are used: %s\n",
					   folder.c_str(), error.c_str());
				return;
			}
			std::string ids;
			for (const std::string& id : host->GetIDs())
			{
				ids += (ids.empty() ? "" : ", ") + id;
			}
			UtxLog("Loaded the modifier files in %s: %s\n", folder.c_str(), ids.c_str());
		});
		return host;
	}

	/** Stacks from Untext modifiers attributes, by their JSON, each found once,
		so it is logged once.
	*/
	class Stacks
	{
	public:
		/** @param scripted OUT true if the stack's modifiers are from the modifier files.
			@return the stack from an Untext modifiers attribute's JSON; empty if it has none on. */
		UtxModifierStack StackOf(const std::string& json, bool* scripted)
		{
			std::lock_guard<std::mutex> lock(fMutex);
			const std::shared_ptr<UtxScriptHost> host = GetScriptHost();
			*scripted = host != nullptr;
			const std::map<std::string, UtxModifierStack>::const_iterator resolved = fResolved.find(json);
			if (resolved != fResolved.end())
			{
				return resolved->second;
			}
			if (fResolved.size() >= 256)
			{
				fResolved.clear();
			}
			UtxModifierStack& stack = fResolved[json];
			std::vector<UtxModifierUse> uses;
			std::string error;
			if (!UtxParseModifierStack(json, uses, error))
			{
				UtxLog("An Untext modifiers attribute can't be read, %s: InDesign's alignment\n", error.c_str());
				return stack;
			}
			for (const UtxModifierUse& use : uses)
			{
				if (!use.enabled)
				{
					continue;
				}
				std::shared_ptr<const UtxModifier> modifier = host != nullptr ? host->Find(use.id, use.params, error)
																			   : UtxFindModifier(use.id);
				if (modifier != nullptr)
				{
					stack.push_back(modifier);
				}
				else
				{
					UtxLog("An Untext modifiers attribute: %s, left out\n",
						   host != nullptr ? error.c_str() : ("no C++ modifier \"" + use.id + "\"").c_str());
				}
			}
			return stack;
		}

	private:
		std::map<std::string, UtxModifierStack> fResolved;
		std::mutex fMutex;
	};

	Stacks& GetStacks()
	{
		static Stacks stacks;
		return stacks;
	}

	/** The engine's alignment for InDesign's. Towards and away from the spine
		are taken as left and right: which they are depends on the page, which
		the composer isn't told. Auto, for warichu, is left.
	*/
	UtxAlignment AlignmentOf(ICompositionStyle::TextAlignment alignment)
	{
		switch (alignment)
		{
		case ICompositionStyle::kTextAlignCenter:
			return kUtxAlignCenter;
		case ICompositionStyle::kTextAlignRight:
		case ICompositionStyle::kTextAlignAwayBinding:
			return kUtxAlignRight;
		case ICompositionStyle::kTextAlignJustifyLeft:
			return kUtxAlignJustifyLeft;
		case ICompositionStyle::kTextAlignJustifyCenter:
			return kUtxAlignJustifyCenter;
		case ICompositionStyle::kTextAlignJustifyRight:
			return kUtxAlignJustifyRight;
		case ICompositionStyle::kTextAlignJustifyFull:
			return kUtxAlignJustifyAll;
		default:
			return kUtxAlignLeft;
		}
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
	void AddMeasure(IComposeScanner* composeScanner, TextIndex paragraphStart, UtxParagraphSettings& settings)
	{
		IDrawingStyle* drawingStyle = composeScanner->GetCompleteStyleAt(paragraphStart);
		if (drawingStyle == nil)
		{
			return;
		}
		drawingStyle->AddRef(); // the run takes over a reference
		const std::shared_ptr<UtxRun> run = std::make_shared<UtxRun>(drawingStyle);
		if (!run->IsValid())
		{
			return;
		}
		settings.shape = [run](const std::u16string& text)
		{
			std::vector<UtxLeadGlyph> glyphs;
			for (const char16_t c : text)
			{
				UtxLeadGlyph glyph;
				glyph.glyph = run->GetFontInstance()->GetGlyphID(UTF32TextChar(c));
				glyph.width = ::ToDouble(run->GetFontInstance()->GetGlyphWidth(glyph.glyph));
				glyphs.push_back(glyph);
			}
			return glyphs;
		};
		const std::function<std::vector<UtxLeadGlyph>(const std::u16string&)> shape = settings.shape;
		settings.measure = [shape](const std::u16string& text)
		{
			double width = 0.0;
			for (const UtxLeadGlyph& glyph : shape(text))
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
			UtxLog("Auto leading: GetAutoLead %.3f, GetLeading %.2f at %.2f pt, auto %d\n", factor,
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
		bool Find(const std::string& key, std::vector<UtxStyleRun>& restyled)
		{
			std::lock_guard<std::mutex> lock(fMutex);
			const std::map<std::string, Entry>::const_iterator found = fEntries.find(key);
			if (found == fEntries.end())
			{
				return false;
			}
			restyled = found->second.restyled;
			return true;
		}

		void Add(const std::string& key, const std::vector<UtxStyleRun>& restyled, const UtxModifierStack& stack)
		{
			std::lock_guard<std::mutex> lock(fMutex);
			if (fEntries.size() >= 256)
			{
				fEntries.clear();
			}
			fEntries[key] = Entry{restyled, stack};
		}

	private:
		struct Entry
		{
			std::vector<UtxStyleRun> restyled;
			UtxModifierStack stack;
		};
		std::map<std::string, Entry> fEntries;
		std::mutex fMutex;
	};

	Restyles& GetRestyles()
	{
		static Restyles restyles;
		return restyles;
	}

	/** The stack, text, runs and ctx StyleRuns is called with, as a key. */
	std::string RestyleKey(const UtxParagraphSettings& settings, const std::vector<UtxStyleRun>& given)
	{
		std::ostringstream key;
		key.precision(17);
		for (const std::shared_ptr<const UtxModifier>& modifier : settings.stack)
		{
			key << modifier.get() << ",";
		}
		for (const UtxStyleRun& run : given)
		{
			key << "|" << run.start << " " << run.end << " " << run.fontSize << " " << run.leading << " " << run.autoLeading;
		}
		key << "|" << settings.state << "|" << settings.frame.x << " " << settings.frame.y << " " << settings.frame.width << " "
			<< settings.frame.height << "|" << settings.hasNextText << "|";
		const std::u16string& next = settings.nextText;
		key.write(reinterpret_cast<const char*>(settings.text.data()), settings.text.size() * sizeof(char16_t));
		key << "|";
		key.write(reinterpret_cast<const char*>(next.data()), next.size() * sizeof(char16_t));
		return key.str();
	}

	/** @return the Untext modifiers attribute's JSON at index, the paragraph's
		own or its style's; empty if it isn't set. */
	std::string ModifiersAttributeAt(IComposeScanner* composeScanner, TextIndex index)
	{
		InterfacePtr<const IAttrReport> report(composeScanner->QueryAttributeAt(index, index + 1, kUtxModifiersAttrBoss));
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
bool16 UtxGetParagraphSettings(IComposeScanner* composeScanner, const UtxKernDictionaries& kernDictionaries,
								TextIndex index, TextIndex paragraphStart, TextIndex paragraphEnd,
								const UtxFrame& frame, UtxParagraphSettings& settings)
{
	const UtxTimer timer(kUtxTimeSettings);
	if (!UtxGetParagraphStack(composeScanner, index, paragraphStart, paragraphEnd, settings))
	{
		return kFalse;
	}
	settings.frame = frame;
	if (UtxHasParagraphState(settings.stack))
	{
		settings.state = UtxStateBefore(composeScanner, kernDictionaries, paragraphStart, frame);
	}
	UtxRestyle(composeScanner, settings);
	return kTrue;
}

/*
*/
void UtxRestyle(IComposeScanner* composeScanner, UtxParagraphSettings& settings)
{
	settings.restyled.clear();
	if (composeScanner == nil || settings.text.empty() || !UtxHasStyleRuns(settings.stack))
	{
		return;
	}
	// The text's own runs, and each one's auto leading factor.
	const int length = static_cast<int>(settings.text.size());
	std::vector<UtxStyleRun> given;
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
		UtxStyleRun run;
		run.start = k;
		run.end = std::min(k + count, length);
		run.fontSize = ::ToDouble(drawingStyle->GetPointSize());
		run.leading = ::ToDouble(drawingStyle->GetLeading());
		run.autoLeading = drawingStyle->UseAutoLeading();
		given.push_back(run);
		autoFactors.push_back(AutoFactorOf(drawingStyle));
		drawingStyle->Release();
		k = run.end;
	}

	const std::string key = RestyleKey(settings, given);
	if (GetRestyles().Find(key, settings.restyled))
	{
		return;
	}
	UtxLineContext ctx = UtxContextOf(settings, UtxLineStart(), UtxSpan());
	const std::vector<UtxStyleRun> runs = UtxRestyleRuns(settings.stack, given, length, ctx);

	// Where the runs differ from the text's own, with "auto" in points.
	size_t g = 0;
	for (const UtxStyleRun& run : runs)
	{
		for (int k = run.start; k < run.end;)
		{
			while (g + 1 < given.size() && given[g].end <= k)
			{
				g++;
			}
			UtxStyleRun piece = run;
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
	GetRestyles().Add(key, settings.restyled, settings.stack);
	UtxLog("Restyled the paragraph at %d: %d runs resized\n", settings.paragraphStart, static_cast<int>(settings.restyled.size()));
}

/*
*/
bool UtxCheckModifierStack(const std::vector<UtxModifierUse>& stack, std::string& error)
{
	const std::shared_ptr<UtxScriptHost> host = GetScriptHost();
	for (const UtxModifierUse& use : stack)
	{
		if (host != nullptr ? host->Find(use.id, use.params, error) == nullptr : UtxFindModifier(use.id) == nullptr)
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
std::vector<std::string> UtxModifierIDs()
{
	const std::shared_ptr<UtxScriptHost> host = GetScriptHost();
	return host != nullptr ? host->GetIDs() : std::vector<std::string>{"justify", "semi-justify", "center"};
}

/*
*/
std::vector<UtxModifierInfo> UtxModifierInfos()
{
	std::vector<UtxModifierInfo> infos;
	const std::shared_ptr<UtxScriptHost> host = GetScriptHost();
	for (const std::string& id : UtxModifierIDs())
	{
		UtxModifierInfo info;
		info.id = id;
		info.name = id;
		std::string json;
		std::string error;
		if (host != nullptr && host->Describe(id, json) && !UtxParseModifierInfo(id, json, info, error))
		{
			UtxLog("The modifier \"%s\" can't describe itself: %s\n", id.c_str(), error.c_str());
		}
		infos.push_back(info);
	}
	return infos;
}

/*
*/
UtxFrame UtxFrameOf(const PMRect& bounds)
{
	UtxFrame frame;
	frame.x = ::ToDouble(bounds.Left());
	frame.y = ::ToDouble(bounds.Top());
	frame.width = ::ToDouble(bounds.Width());
	frame.height = ::ToDouble(bounds.Height());
	return frame;
}

/*
*/
bool16 UtxGetParagraphStack(IComposeScanner* composeScanner, TextIndex index, TextIndex paragraphStart,
							TextIndex paragraphEnd, UtxParagraphSettings& settings)
{
	settings = UtxParagraphSettings();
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
	if (scripted && UtxHasParagraphState(settings.stack))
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

	IDrawingStyle* drawingStyle = composeScanner->GetCompleteStyleAt(index);
	IDrawingStyle* startStyle = composeScanner->GetCompleteStyleAt(paragraphStart);
	if (startStyle != nil)
	{
		settings.style.fontSize = ::ToDouble(startStyle->GetPointSize());
		settings.style.leading = ::ToDouble(startStyle->GetLeading());
		settings.style.autoLeading = startStyle->UseAutoLeading();
	}
	InterfacePtr<ICompositionStyle> compositionStyle(drawingStyle, UseDefaultIID());
	if (settings.stack.empty() && compositionStyle != nil)
	{
		settings.stack = UtxAlignmentStack(AlignmentOf(compositionStyle->GetParagraphAlignment()));
	}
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
	}
	settings.style.wordSpacing = settings.wordSpacing;
	return kTrue;
}

// End, UtxParagraphSettings.cpp.
