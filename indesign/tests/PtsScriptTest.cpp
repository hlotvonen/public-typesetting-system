//========================================================================================
//
//  Script tests: the demo's modifier files in QuickJS, set beside the C++
//  modifiers. Run with indesign/tests/run.sh, which passes the folder.
//
//========================================================================================

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <unistd.h>

#include "PtsEngine.h"
#include "PtsFastCheck.h"
#include "PtsScript.h"
#include "PtsStackEditor.h"
#include "PtsTest.h"

using namespace PtsTest;

namespace
{
	std::string directory;
	std::vector<std::string> messages;

	std::shared_ptr<PtsScriptHost> Host(const std::string& folder = directory)
	{
		std::string error;
		std::shared_ptr<PtsScriptHost> host = PtsScriptHost::Load(
			folder, [](const std::string& message) { messages.push_back(message); }, error);
		Ok(host != nullptr, "load: " + error);
		return host;
	}

	// Items from text: each letter is 10 wide, each space 5, each item's
	// char its index in the text.
	std::vector<PtsSolverItem> Items(const std::u16string& text)
	{
		std::vector<PtsSolverItem> items;
		for (size_t k = 0; k < text.size(); k++)
		{
			PtsSolverItem item;
			item.isSpace = text[k] == u' ';
			item.width = item.isSpace ? 5.0 : 10.0;
			item.charIndex = static_cast<int>(k);
			items.push_back(item);
		}
		return items;
	}

	PtsEvaluation Set(const PtsModifierStack& stack, const std::u16string& text, bool isLastLine = false,
					  double width = 100.0, PtsWordSpacing wordSpacing = PtsWordSpacing(),
					  const PtsLineStart& at = PtsLineStart())
	{
		PtsSpan span;
		span.x1 = width;
		PtsLineContext ctx;
		ctx.span = span;
		ctx.isLastLine = isLastLine;
		ctx.text = &text;
		ctx.lineIndex = at.lineIndex;
		ctx.lineState = at.lineState;
		return PtsEvaluateLine(stack, PtsMakeLine(Items(text), span, wordSpacing), ctx);
	}

	PtsModifierStack Scripted(const std::shared_ptr<PtsScriptHost>& host, const std::vector<std::string>& ids,
							  const std::string& params = "")
	{
		PtsModifierStack stack;
		for (const std::string& id : ids)
		{
			std::string error;
			std::shared_ptr<const PtsModifier> modifier = host->Find(id, params, error);
			Ok(modifier != nullptr, id + ": " + error);
			if (modifier != nullptr)
			{
				stack.push_back(modifier);
			}
		}
		return stack;
	}

	PtsModifierStack Native(const std::vector<std::string>& ids)
	{
		PtsModifierStack stack;
		for (const std::string& id : ids)
		{
			stack.push_back(PtsFindModifier(id));
		}
		return stack;
	}

	void Same(const PtsSolution& a, const PtsSolution& b, const std::string& what)
	{
		Ok(a.feasible == b.feasible && a.kept.size() == b.kept.size() && a.dropped.size() == b.dropped.size(), what + ": pins");
		NearAll(a.xs, b.xs);
		Near(a.cost.total, b.cost.total, what + ": cost");
	}

	std::string FindError(const std::shared_ptr<PtsScriptHost>& host, const std::string& id, const std::string& params = "")
	{
		std::string error;
		return host->Find(id, params, error) == nullptr ? error : std::string();
	}

	// A folder of modifier files, for the tests that need their own.
	std::string Folder(const std::vector<std::pair<std::string, std::string>>& files)
	{
		char path[] = "/tmp/pts-script-test-XXXXXX";
		const std::string folder = ::mkdtemp(path);
		for (const std::pair<std::string, std::string>& file : files)
		{
			std::ofstream(folder + "/" + file.first) << file.second;
		}
		return folder;
	}
}

int main(int argc, char** argv)
{
	if (argc < 2)
	{
		std::printf("usage: PtsScriptTest <modifiers folder>\n");
		return 2;
	}
	directory = argv[1];

	Test("loads the demo's modifier files, in index.js's order", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const std::vector<std::string> ids = host->GetIDs();
		Ok(ids.size() == 37 && ids[0] == "align-left" && ids[1] == "align-right" && ids[2] == "align-center" && ids[3] == "justify" && ids[4] == "semi-justify" &&
		   ids[5] == "soft-justify" && ids[6] == "rag-shaper" && ids[7] == "rag-pattern" && ids[8] == "balance-ragged-lines" && ids[11] == "french-spacing" &&
		   ids[12] == "spacing-patterns" && ids[15] == "short-last-line-to-end" && ids[16] == "center-verse" && ids[17] == "kashida" &&
		   ids[18] == "headline" && ids[19] == "paragraph-direction" && ids[24] == "hanging-indent" && ids[25] == "paragraph-shape" &&
		   ids[27] == "bind-patterns" && ids[28] == "avoid-runts" && ids[30] == "max-chars" && ids[31] == "korean-breaks" && ids[32] == "japanese" && ids[33] == "thai-word-gaps" &&
		   ids[35] == "size-justify" && ids[36] == "shift-paragraph-ends" &&
		   std::find(ids.begin(), ids.end(), "run-in-paragraphs") == ids.end() &&
		   std::find(ids.begin(), ids.end(), "composer-settings") == ids.end() && std::find(ids.begin(), ids.end(), "opentype-patterns") == ids.end() &&
		   std::find(ids.begin(), ids.end(), "narrow-parentheses") == ids.end(),
		   "ids, without the web's run-in, composer settings, OpenType patterns and narrow parentheses");
	});

	Test("justify, semi justify and center set lines as the C++ ones do", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		PtsWordSpacing loose;
		loose.max = 20;
		for (const std::vector<std::string>& ids : {std::vector<std::string>{"justify"},
													 std::vector<std::string>{"semi-justify"},
													 std::vector<std::string>{"align-center"},
													 std::vector<std::string>{"justify", "align-center"}})
		{
			for (const bool last : {false, true})
			{
				for (const double width : {88.0, 92.0, 100.0})
				{
					const std::string what = ids[0] + (ids.size() > 1 ? "+" + ids[1] : "") + (last ? ", last" : "") + " in " + std::to_string(width);
					Same(Set(Scripted(host, ids), u"abc de fgh", last, width).solution,
						 Set(Native(ids), u"abc de fgh", last, width).solution, what);
				}
				Same(Set(Scripted(host, ids), u"ab cd", last, 100, loose).solution,
					 Set(Native(ids), u"ab cd", last, 100, loose).solution, ids[0] + " loose");
			}
		}
	});

	Test("justify and semi justify use letter spacing and glyph scaling as the C++ ones do", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const std::u16string text = u"aaa bb cccc d";
		std::vector<PtsSolverItem> items = Items(text);
		for (PtsSolverItem& item : items)
		{
			item.unit = 5.0;
		}
		PtsJustification justification;
		justification.letterSpacing.min = -0.05;
		justification.letterSpacing.max = 0.1;
		justification.glyphScaling.min = 0.97;
		justification.glyphScaling.max = 1.03;
		for (const std::string& id : {"justify", "semi-justify"})
		{
			for (double width : {125.0, 132.0, 140.0})
			{
				PtsSpan span;
				span.x1 = width;
				PtsLineContext ctx;
				ctx.span = span;
				ctx.text = &text;
				const PtsSolverLine line = PtsMakeLine(items, span, justification);
				Same(PtsEvaluateLine(Scripted(host, {id}), line, ctx).solution, PtsEvaluateLine(Native({id}), line, ctx).solution,
					 id + " at " + std::to_string(width));
			}
		}
	});

	Test("Japanese gives kinsoku, spacing, line edges and line adjustment (languageSettings), the earliest per setting (R.6)", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const std::u16string text = u"漢字";
		PtsLineContext ctx;
		ctx.text = &text;
		const PtsLanguageSettings plain = PtsLanguageSettingsOf(Scripted(host, {"japanese"}), ctx);
		Ok(plain.lineBreak == "strict" && plain.autospace == 1 && plain.lineHead == PtsCjk::kHeadSolid && plain.jis == 0 &&
		   plain.hang == 0 && plain.pushIn == 1, "its defaults");
		Near(plain.cjkMax, 0.25, "between characters");
		Ok(std::isnan(plain.wordGapMax) && plain.wordGapDistribute < 0, "no word gaps");
		const PtsModifierStack set = Scripted(host, {"japanese"},
			"{\"strictness\":\"loose\",\"mixedSpacing\":false,\"gapMax\":0.5,\"lineHead\":\"first-half\",\"lineEnd\":\"jis\","
			"\"hang\":true,\"adjust\":\"cost\"}");
		const PtsLanguageSettings given = PtsLanguageSettingsOf(set, ctx);
		Ok(given.lineBreak == "loose" && given.autospace == 0 && given.lineHead == PtsCjk::kHeadFirstHalf && given.jis == 1 &&
		   given.hang == 1 && given.pushIn == 0, "its params");
		Near(given.cjkMax, 0.5, "between characters, set");
		PtsModifierStack both = set;
		const PtsModifierStack later = Scripted(host, {"japanese"}, "{\"strictness\":\"normal\"}");
		both.insert(both.end(), later.begin(), later.end());
		Ok(PtsLanguageSettingsOf(both, ctx).lineBreak == "loose", "the earliest's");
		PtsModifierStack withThai = Scripted(host, {"thai-word-gaps"}, "{\"max\":0.5}");
		withThai.insert(withThai.end(), later.begin(), later.end());
		const PtsLanguageSettings merged = PtsLanguageSettingsOf(withThai, ctx);
		Ok(merged.lineBreak == "normal" && std::abs(merged.wordGapMax - 0.5) < 1e-9, "setting by setting");
	});

	Test("Word gaps (Thai) sets their max and Distributed (languageSettings); Justify stretches word spaces, then the gaps", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		// "aabb ccdd": two Thai words a side, letters 10 wide at size 10, a
		// space of 5 (stretching to 6.65); word gaps before b and d, cluster
		// gaps between the letters of each word.
		const std::u16string text = u"aabb ccdd";
		std::vector<PtsSolverItem> items = Items(text);
		for (size_t k = 0; k < items.size(); k++)
		{
			items[k].size = 10.0;
		}
		items[2].gap = items[7].gap = PtsSolverItem::kWordGap;
		items[1].gap = items[3].gap = items[6].gap = items[8].gap = PtsSolverItem::kClusterGap;
		PtsLineContext ctx;
		ctx.text = &text;
		const PtsModifierStack thai = Scripted(host, {"thai-word-gaps"}, "{\"max\":0.5,\"distribute\":true}");
		const PtsWordGap given = PtsWordGapOf(thai, ctx, PtsWordGap());
		Near(given.max, 0.5, "max");
		Ok(given.distribute, "distributed");
		const PtsWordGap plain = PtsWordGapOf(PtsModifierStack(), ctx, PtsWordGap());
		Ok(plain.max == 0.25 && !plain.distribute, "the default without it");
		// In 90, 5 more than natural: the space takes 1.65, the gaps the rest.
		const auto gaps = [&](const PtsWordGap& wordGap, PtsExpansion::Kind kind)
		{
			PtsJustification justification;
			justification.wordGap = wordGap;
			PtsSpan span;
			span.x1 = 90;
			PtsLineContext lineCtx = ctx;
			lineCtx.span = span;
			const PtsEvaluation e = PtsEvaluateLine(Scripted(host, {"justify"}), PtsMakeLine(items, span, justification), lineCtx);
			Near(e.solution.xs.back() + 10, 90, "fills the line");
			std::vector<double> out;
			for (size_t k = 0; k < e.line.expansions.size(); k++)
			{
				if (e.line.expansions[k].kind == kind)
				{
					out.push_back(e.solution.widths[k]);
				}
				if (e.line.expansions[k].kind == PtsExpansion::kSpace)
				{
					Near(e.solution.widths[k], 6.65, "the word space at its max");
				}
			}
			return out;
		};
		NearAll(gaps(plain, PtsExpansion::kWord), {1.675, 1.675});
		Ok(gaps(plain, PtsExpansion::kCluster).empty(), "no cluster gaps unless distributed");
		NearAll(gaps(given, PtsExpansion::kWord), {3.35 / 6, 3.35 / 6});
		NearAll(gaps(given, PtsExpansion::kCluster), {3.35 / 6, 3.35 / 6, 3.35 / 6, 3.35 / 6});
	});

	Test("Headline stretches the joins up to Max, before word spaces or after them; without it they stay", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		// "aaaa bbbb": letters 10 wide at size 10, a space of 5 (stretching to
		// 6.65), a headline join between each two letters of a word.
		const std::u16string text = u"aaaa bbbb";
		std::vector<PtsSolverItem> items = Items(text);
		for (size_t k = 0; k < items.size(); k++)
		{
			items[k].size = 10.0;
			items[k].headline = !items[k].isSpace;
		}
		for (int k : {1, 2, 3, 6, 7, 8})
		{
			items[k].gap = PtsSolverItem::kHeadlineGap;
		}
		PtsLineContext ctx;
		ctx.text = &text;
		// In 95, 10 more than natural.
		const auto set = [&](const std::string& params, bool withHeadline, std::vector<double>& joins, double& space)
		{
			PtsModifierStack stack = Scripted(host, {"justify"});
			if (withHeadline)
			{
				const PtsModifierStack headline = Scripted(host, {"headline"}, params);
				stack.insert(stack.end(), headline.begin(), headline.end());
			}
			PtsSpan span;
			span.x1 = 95;
			PtsLineContext lineCtx = ctx;
			lineCtx.span = span;
			const PtsEvaluation e = PtsEvaluateLine(stack, PtsMakeLine(items, span, PtsJustification()), lineCtx);
			Near(e.solution.xs.back() + 10, 95, "fills the line");
			joins.clear();
			for (size_t k = 0; k < e.line.expansions.size(); k++)
			{
				if (e.line.expansions[k].kind == PtsExpansion::kHeadline)
				{
					joins.push_back(e.solution.widths[k]);
				}
				if (e.line.expansions[k].kind == PtsExpansion::kSpace)
				{
					space = e.solution.widths[k];
				}
			}
		};
		std::vector<double> joins;
		double space = 0.0;
		set("{\"max\":0.25}", true, joins, space);
		Ok(joins.size() == 6, "six joins");
		NearAll(joins, std::vector<double>(6, 10.0 / 6));
		Near(space, 5.0, "the word space at its natural width");
		set("{\"max\":0.25,\"order\":\"after\"}", true, joins, space);
		Near(space, 6.65, "the word space at its max first");
		NearAll(joins, std::vector<double>(6, 8.35 / 6));
		set("", false, joins, space);
		NearAll(joins, std::vector<double>(6, 0.0));
	});

	Test("Kashida turns kashida on, up to that many ems; justify's Last line too justifies the last line", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		// "aaaK aaK aaaK": letters 10 wide at size 10; the paragraph's kashida off.
		const std::u16string text = u"aaaK aaK aaaK";
		std::vector<PtsSolverItem> items = Items(text);
		for (size_t k = 0; k < items.size(); k++)
		{
			items[k].size = 10.0;
			items[k].joining = !items[k].isSpace;
			items[k].kashida = text[k] == u'K';
		}
		PtsSpan span;
		span.x1 = 140;
		PtsLineContext ctx;
		ctx.span = span;
		ctx.text = &text;
		const auto kashida = [&](const std::string& params)
		{
			PtsModifierStack stack = params.empty() ? PtsModifierStack() : Scripted(host, {"kashida"}, params);
			const PtsModifierStack justify = Scripted(host, {"justify"});
			stack.insert(stack.end(), justify.begin(), justify.end());
			const PtsEvaluation e = PtsEvaluateLine(stack, PtsMakeLine(items, span, PtsJustification()), ctx);
			double sum = 0.0;
			for (size_t k = 0; k < e.line.expansions.size(); k++)
			{
				sum += e.line.expansions[k].kind == PtsExpansion::kKashida ? e.solution.widths[k] : 0.0;
			}
			return sum;
		};
		Near(kashida(""), 0, "off");
		Near(kashida("{\"max\":1}"), 20, "the kashidas fill the line");
		Near(kashida("{\"max\":0.5}"), 15, "each at most 5");
		// Lengthen: all of the line's stretch in its last K, the word spaces
		// at their width; on the last line only with Last line's last word,
		// which fills it, Justify leaving it ragged.
		const auto widths = [&](const std::string& params, double x1, bool last)
		{
			PtsModifierStack stack = Scripted(host, {"kashida"}, params);
			const PtsModifierStack justify = Scripted(host, {"justify"});
			stack.insert(stack.end(), justify.begin(), justify.end());
			PtsSpan wide = span;
			wide.x1 = x1;
			PtsLineContext lineCtx = ctx;
			lineCtx.span = wide;
			lineCtx.isLastLine = last;
			const PtsEvaluation e = PtsEvaluateLine(stack, PtsMakeLine(items, wide, PtsJustification()), lineCtx);
			std::vector<double> out;
			for (size_t k = 0; k < e.line.expansions.size(); k++)
			{
				out.push_back(e.solution.widths[k] - e.line.expansions[k].natural);
			}
			return out;
		};
		// Word spaces first, then the kashidas.
		NearAll(widths("{\"max\":1,\"lengthen\":\"line\"}", 140, false), {0, 0, 0, 0, 20});
		NearAll(widths("{\"max\":1,\"lengthen\":\"line\"}", 170, false), {0, 0, 0, 0, 50});
		NearAll(widths("{\"max\":1,\"lengthen\":\"last\"}", 140, false), {0, 0, 20.0 / 3, 20.0 / 3, 20.0 / 3});
		NearAll(widths("{\"max\":1,\"lengthen\":\"last\"}", 170, true), {0, 0, 0, 0, 50});
		NearAll(widths("{\"max\":1}", 140, true), {0, 0, 0, 0, 0});
		const auto end = [&](const std::string& params)
		{
			return Set(Scripted(host, {"justify"}, params), u"abc de fgh", true, 100).solution.xs.back() + 10;
		};
		Near(end(""), 90, "last line ragged");
		Near(end("{\"lastLine\":true}"), 100, "last line too");
	});

	Test("Kashida's Ligatures: Keep stretches a word's other join; Break the one inside its ligature, set unligated, 5 wider", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		// "aaaK aFL aaaK": K a kashida point; in the middle word, L's join
		// inside a ligature 5 narrower than the word unligated, F its other.
		const std::u16string text = u"aaaK aFL aaaK";
		std::vector<PtsSolverItem> items = Items(text);
		for (size_t k = 0; k < items.size(); k++)
		{
			items[k].size = 10.0;
			items[k].joining = !items[k].isSpace;
			items[k].kashida = text[k] == u'K' || text[k] == u'F';
			items[k].kashidaFallback = text[k] == u'F';
			items[k].ligatureKashida = text[k] == u'L';
			items[k].ligatureWidth = text[k] == u'L' ? 5.0 : 0.0;
		}
		PtsSpan span;
		span.x1 = 140;
		PtsLineContext ctx;
		ctx.span = span;
		ctx.text = &text;
		const auto kashidas = [&](const std::string& params, std::vector<double>* naturals = nullptr)
		{
			PtsModifierStack stack = Scripted(host, {"kashida"}, params);
			const PtsModifierStack justify = Scripted(host, {"justify"});
			stack.insert(stack.end(), justify.begin(), justify.end());
			const PtsEvaluation e = PtsEvaluateLine(stack, PtsMakeLine(items, span, PtsJustification()), ctx);
			std::vector<double> out;
			for (size_t k = 0; k < e.line.expansions.size(); k++)
			{
				if (e.line.expansions[k].kind == PtsExpansion::kKashida)
				{
					out.push_back(e.solution.widths[k]);
					if (naturals != nullptr)
					{
						naturals->push_back(e.line.expansions[k].natural);
					}
				}
				else
				{
					Near(e.solution.widths[k], e.line.expansions[k].natural, "a word space at its width");
				}
			}
			return out;
		};
		// Natural 120 in 140: K, F and K take 20; L none.
		NearAll(kashidas("{\"max\":5}"), {20.0 / 3, 20.0 / 3, 0, 20.0 / 3});
		// Natural 125: L holds the 5 from the start, and K, L and K take 15.
		std::vector<double> naturals;
		NearAll(kashidas("{\"max\":5,\"ligatures\":\"break\"}", &naturals), {5, 0, 10, 5});
		NearAll(naturals, {0, 0, 5, 0});
		// The paragraph's kashida (InDesign's Justification) doesn't break it.
		PtsJustification on;
		on.kashida.enabled = true;
		on.kashida.max = 5.0;
		const PtsEvaluation plain = PtsEvaluateLine(Scripted(host, {"justify"}), PtsMakeLine(items, span, on), ctx);
		std::vector<double> widths;
		for (size_t k = 0; k < plain.line.expansions.size(); k++)
		{
			if (plain.line.expansions[k].kind == PtsExpansion::kKashida)
			{
				widths.push_back(plain.solution.widths[k]);
			}
		}
		NearAll(widths, {20.0 / 3, 20.0 / 3, 0, 20.0 / 3});
	});

	Test("direction says the paragraph's direction; the earliest that says one", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const std::u16string text = u"abc";
		PtsLineContext ctx;
		ctx.text = &text;
		const auto direction = [&](const std::vector<std::string>& ids, const std::string& params)
		{
			PtsParagraphDirection said = kPtsParagraphLeftToRight;
			return PtsDirectionOf(Scripted(host, ids, params), ctx, said) ? static_cast<int>(said) : -1;
		};
		Ok(direction({"paragraph-direction"}, "") == kPtsParagraphRightToLeft, "right to left by default");
		Ok(direction({"paragraph-direction"}, "{\"direction\":\"ltr\"}") == kPtsParagraphLeftToRight, "left to right");
		Ok(direction({"paragraph-direction"}, "{\"direction\":\"auto\"}") == kPtsParagraphAuto, "auto");
		Ok(direction({"justify"}, "") == -1, "none says");
		Ok(direction({"justify", "paragraph-direction"}, "") == kPtsParagraphRightToLeft, "after one that doesn't");
	});

	Test("tex justify reads the text: more space after a sentence", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const PtsEvaluation e = Set(Scripted(host, {"tex-justify"}), u"ab. cd ef gh", false, 200);
		Ok(e.line.expansions.size() == 3, "three spaces");
		Ok(e.line.expansions[0].kind == PtsExpansion::kSentence && e.line.expansions[1].kind == PtsExpansion::kSpace, "kinds");
		Near(e.line.expansions[0].natural, 5 * 1.33);
		Ok(e.line.expansions[0].stretch > e.line.expansions[1].stretch, "stretches more after a sentence");
		Ok(e.line.expansions[1].overstretch, "overstretch");
		Near(e.solution.xs[11] + 10, 200);
	});

	Test("center on a word space: a required pin on a word space, and params over the defaults", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		// "ab cd efgh" at natural spacing: spaces centered at 22.5 and 47.5 of 90.
		const PtsSolution middle = Set(Scripted(host, {"center-on-word-space"}), u"ab cd efgh", false, 100).solution;
		Ok(middle.kept.size() == 1 && middle.kept[0].at == PtsPin::kExpansion && middle.kept[0].index == 1 &&
		   middle.kept[0].required, "the space nearest the middle");
		Near(middle.xs[5] + 2.5, 50);
		const PtsSolution left = Set(Scripted(host, {"center-on-word-space"}, "{\"position\": 25}"), u"ab cd efgh", false, 100).solution;
		Ok(left.kept.size() == 1 && left.kept[0].index == 0, "the space nearest a quarter");
		Near(left.xs[2] + 2.5, 25);
	});

	Test("center on a letter: an anchor on the letter, which the engine holds as a pin on its item", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		// "ab cd ef" at natural spacing: d centered at 40 of 70.
		const PtsSolution s = Set(Scripted(host, {"center-on-letter"}, "{\"letter\": \"D\"}"), u"ab cd ef", false, 100).solution;
		Ok(s.feasible && s.kept.size() == 1 && s.kept[0].at == PtsPin::kItem && s.kept[0].index == 4 && s.kept[0].required, "d, its case folded");
		Near(s.xs[4] + 5, 50);
		const PtsSolution none = Set(Scripted(host, {"center-on-letter"}, "{\"letter\": \"D\", \"matchCase\": true}"), u"ab cd ef", false, 100).solution;
		Ok(none.kept.empty(), "no D: no pin");
	});

	Test("stretch sentence spaces' fallback: other spaces stretch only on a line without a sentence end", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"stretch-sentence-spaces"}, "{\"fallback\": \"justify\"}");
		const PtsSolution sentence = Set(stack, u"ab. cd ef", false, 100).solution;
		NearAll(sentence.widths, {25, 5});
		const PtsSolution none = Set(stack, u"ab cd ef", false, 100).solution;
		NearAll(none.widths, {20, 20});
	});

	Test("bind short words: forbids a break after a one-letter word", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"bind-short-words"});
		const PtsModifierStack two = Scripted(host, {"bind-short-words"}, "{\"maxLetters\": 2, \"penalty\": 500}");
		const std::u16string text = u"aa a bb cc";
		PtsLineContext ctx;
		ctx.text = &text;
		PtsBreakCandidate candidate;
		candidate.charIndex = 5; // after "aa a "
		Near(stack[0]->BreakPenalty(candidate, ctx), 10000);
		candidate.charIndex = 3; // after "aa "
		Near(stack[0]->BreakPenalty(candidate, ctx), 0);
		Near(two[0]->BreakPenalty(candidate, ctx), 500);
		candidate.kind = PtsBreakCandidate::kEnd;
		candidate.charIndex = 5;
		Near(stack[0]->BreakPenalty(candidate, ctx), 0);
	});

	Test("alternate left-right rag: odd lines flush left, even ones flush right, by the line's index", []
	{
		messages.clear();
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"alternate-left-right-rag"});
		Scripted(host, {"alternate-left-right-rag"});
		PtsLineStart at;
		Near(Set(stack, u"ab cd", false, 100, PtsWordSpacing(), at).solution.xs[0], 0);
		at.lineIndex = 1;
		Near(Set(stack, u"ab cd", false, 100, PtsWordSpacing(), at).solution.xs[0], 55);
		Ok(messages.empty(), "nothing logged");
	});

	Test("alternate left-right rag across paragraphs: ctx.state carries whether an odd number of lines came before", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"alternate-left-right-rag"}, "{\"count\": \"story\"}");
		Ok(PtsHasParagraphState(stack), "has paragraph state");
		std::vector<PtsEvaluation> lines = {Set(stack, u"ab cd"), Set(stack, u"ab cd")};
		const PtsState after = PtsFinishParagraph(stack, lines, "");
		Ok(after == "{\"alternateLeftRightRagOdd\":false}", "two lines: " + after);
		Ok(PtsFinishParagraph(stack, {Set(stack, u"ab cd")}, after) == "{\"alternateLeftRightRagOdd\":true}", "three lines");
		// Per paragraph, nothing carried, so nothing after changes.
		const PtsModifierStack own = Scripted(host, {"alternate-left-right-rag"});
		const PtsState kept = PtsFinishParagraph(own, lines, "{\"alternateLeftRightRagOdd\":true}");
		Ok(kept == "{\"alternateLeftRightRagOdd\":true}", "per paragraph, the state before: " + kept);
		// The next paragraph's first line, after an odd count, is flush right.
		PtsSpan span;
		span.x1 = 100;
		PtsLineContext ctx;
		ctx.span = span;
		ctx.state = "{\"alternateLeftRightRagOdd\":true}";
		const std::u16string text = u"ab cd";
		ctx.text = &text;
		Near(PtsEvaluateLine(stack, PtsMakeLine(Items(text), span, PtsWordSpacing()), ctx).solution.xs[0], 55);
	});

	Test("mesostic: line state carries the position in the string", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"mesostic"}, "{\"string\": \"ab\", \"position\": 50}");
		Ok(PtsHasLineState(stack), "has line state");
		// "xxa xxxx" in 100: its "a" goes on the axis at 50.
		const std::u16string text = u"xxa xxxxb";
		PtsLineStart at;
		const PtsEvaluation first = Set(stack, text, false, 200, PtsWordSpacing(), at);
		Ok(first.solution.kept.size() == 1 && first.solution.kept[0].at == PtsPin::kItem && first.solution.kept[0].index == 2, "pinned on a");
		Near(first.solution.xs[2] + 5, 100);
		at.lineState = PtsFinishLine(stack, first);
		Ok(at.lineState == "{\"mesosticIndex\":1}", "moved on: " + at.lineState);
		// The next line looks for "b".
		const PtsEvaluation second = Set(stack, text, false, 200, PtsWordSpacing(), at);
		Ok(second.solution.kept.size() == 1 && second.solution.kept[0].index == 8, "pinned on b");
		Ok(PtsFinishLine(stack, second) == "{\"mesosticIndex\":2}", "moved on again");
	});

	Test("relative indent: the first line starts where the paragraph before ended", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"relative-indent"}, "{\"offset\": 5}");
		// "ab cd" flush left in 100 ends at 45: the next paragraph starts at 50.
		const PtsState after = PtsFinishParagraph(stack, {Set(stack, u"ab cd")}, "");
		Ok(after == "{\"relativeIndentX\":45}", "ended at 45: " + after);
		const std::u16string text = u"ef gh";
		PtsLineContext ctx;
		ctx.text = &text;
		ctx.state = after;
		PtsSpan span;
		span.x1 = 100;
		ctx.span = span;
		const std::vector<PtsSolverItem> items = Items(text);
		Near(PtsLineSpan(stack, span, items, ctx).x0, 50);
		ctx.lineIndex = 1;
		Near(PtsLineSpan(stack, span, items, ctx).x0, 0, "only the first line");
		ctx.lineIndex = 0;
		span.x1 = 60;
		Near(PtsLineSpan(stack, span, items, ctx).x0, 0, "left as it is if the first word doesn't fit");
		// placeLine notes it in the line's meta, which paragraphEnd sees.
		std::vector<PtsEvaluation> lines = {Set(stack, text)};
		lines[0].ctx.state = after;
		stack[0]->PlaceLine(lines[0], lines[0].ctx);
		Ok(lines[0].meta == "{\"relativeIndentX\":\"wrapped\"}", "meta: " + lines[0].meta);
	});

	Test("cascade restyles the runs, from ctx.text and ctx.style", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const std::u16string text = u"aa bb cc dd";
		PtsLineContext ctx;
		ctx.text = &text;
		ctx.style.fontSize = 10;
		ctx.style.leading = 12;
		PtsStyleRun given;
		given.end = static_cast<int>(text.size());
		given.fontSize = 10;
		given.leading = 12;
		const auto sizes = [](const std::vector<PtsStyleRun>& runs)
		{
			std::string out;
			for (const PtsStyleRun& run : runs)
			{
				char piece[64];
				std::snprintf(piece, sizeof(piece), "%s%d-%d %g %s", out.empty() ? "" : ", ", run.start, run.end, run.fontSize,
							  run.autoLeading ? "auto" : std::to_string(static_cast<int>(run.leading)).c_str());
				out += piece;
			}
			return out;
		};
		const PtsModifierStack cascade = Scripted(host, {"cascading-word-sizes"}, "{\"largest\": 20, \"factor\": 75}");
		Ok(PtsHasStyleRuns(cascade), "has style runs");
		const std::string cascaded = sizes(PtsRestyleRuns(cascade, {given}, given.end, ctx));
		Ok(cascaded == "0-2 20 auto, 2-3 10 12, 3-5 15 auto, 5-6 10 12, 6-8 11.25 auto, 8-11 10 12", cascaded);
	});

	Test("styleRuns: a run's No Break goes to the script and back", []
	{
		// keep: returns the runs as given; bind: No Break on 3 to 5 only.
		const std::string user = Folder({
			{"keep.js", "export default { id: \"keep\", name: \"Keep\", styleRuns(runs) { return runs; } };\n"},
			{"bind.js", "export default { id: \"bind\", name: \"Bind\", styleRuns(runs) {\n"
						"  return [{ start: 0, end: 3, fontSize: runs[0].fontSize, leading: runs[0].leading },\n"
						"          { start: 3, end: 5, fontSize: runs[0].fontSize, leading: runs[0].leading, noBreak: true }];\n"
						"} };\n"},
		});
		std::string loadError;
		const std::shared_ptr<PtsScriptHost> host = PtsScriptHost::Load(directory, user, nullptr, loadError);
		Ok(host != nullptr, "load: " + loadError);
		if (host == nullptr) return;
		const std::u16string text = u"aa bb";
		PtsLineContext ctx;
		ctx.text = &text;
		PtsStyleRun given;
		given.end = 5;
		given.fontSize = 10;
		given.leading = 12;
		given.noBreak = true;
		const std::vector<PtsStyleRun> kept = PtsRestyleRuns(Scripted(host, {"keep"}), {given}, 5, ctx);
		Ok(kept.size() == 1 && kept[0].noBreak, "the text's No Break kept");
		given.noBreak = false;
		const std::vector<PtsStyleRun> bound = PtsRestyleRuns(Scripted(host, {"bind"}), {given}, 5, ctx);
		Ok(bound.size() == 2 && !bound[0].noBreak && bound[1].start == 3 && bound[1].noBreak && bound[1].fontSize == 10,
		   "No Break set on 3 to 5");
	});

	Test("run in: onto the previous paragraph's last line, after its mark", []
	{
		// Not in InDesign's list, but its hooks work, from a
		// user's file that takes it as it is.
		Ok(FindError(Host(), "run-in-paragraphs") != "", "the built-in one is left out");
		const std::string user = Folder({{"run-in.js", "import runIn from \"public-typesetting-system/run-in-paragraphs.js\";\n"
													   "export default runIn;\n"}});
		std::string loadError;
		const std::shared_ptr<PtsScriptHost> host = PtsScriptHost::Load(directory, user, nullptr, loadError);
		Ok(host != nullptr, "load: " + loadError);
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"run-in-paragraphs"});
		Ok(PtsHasParagraphState(stack), "has paragraph state");
		// Every character 5 wide; the previous paragraph ended at 40, on baseline 20.
		const std::u16string text = u"next words";
		const std::u16string after = u"and more";
		PtsLineContext ctx;
		ctx.text = &text;
		ctx.nextText = &after;
		ctx.state = "{\"runIn\":{\"baseline\":20,\"end\":40}}";
		ctx.frame.width = 200;
		ctx.measure = [](const std::u16string& measured) { return 5.0 * measured.size(); };
		Near(PtsFirstBaseline(stack, 100, ctx), 20, "onto its line");
		PtsSpan span;
		span.x1 = 200;
		ctx.span = span;
		const PtsSpan narrowed = PtsLineSpan(stack, span, Items(text), ctx);
		Near(narrowed.x0, 45, "after a space");
		Near(narrowed.x1, 188, "one indent short");
		PtsLead lead;
		Ok(PtsLeadOf(stack, ctx, lead) && lead.text == u"\u00b6" && lead.space == 5, "the mark, then a space");
		// Not on its second line, nor without the state.
		ctx.lineIndex = 1;
		Ok(!PtsLeadOf(stack, ctx, lead), "second line");
		ctx.lineIndex = 0;
		ctx.state = "";
		Near(PtsFirstBaseline(stack, 100, ctx), 100, "no previous paragraph");

		// paragraphEnd: a line that ran in can be shared by the next paragraph.
		std::vector<PtsEvaluation> lines = {Set(stack, u"ab cd")};
		lines[0].ctx.state = "{\"runIn\":{\"baseline\":20,\"end\":40}}";
		lines[0].ctx.frame.width = 200;
		lines[0].ctx.measure = ctx.measure;
		lines[0].ctx.text = &text;
		lines[0].line.baseline = 20;
		const PtsState state = PtsFinishParagraph(stack, lines, lines[0].ctx.state);
		Ok(state == "{\"runIn\":{\"baseline\":20,\"end\":45,\"direction\":\"ltr\"}}", "shared: " + state);
	});

	Test("every modifier describes itself for the panel: its name and params", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		std::vector<PtsModifierInfo> infos;
		for (const std::string& id : host->GetIDs())
		{
			std::string json;
			std::string error;
			PtsModifierInfo info;
			Ok(host->Describe(id, json) && PtsParseModifierInfo(id, json, info, error), id + ": " + error);
			infos.push_back(info);
		}
		std::string json;
		Ok(!host->Describe("nothing", json), "unknown");
		Ok(infos.size() == 37 && infos[0].name == "Align left" && infos[0].params.empty(), "left");
		Ok(infos[2].name == "Align center" && infos[2].params.empty(), "center");
		const PtsModifierInfo& soft = infos[5];
		Ok(soft.id == "soft-justify" && soft.params[0].key == "zone" && soft.params[0].unit == "length", "a length: " + soft.params[0].unit);
		const PtsModifierInfo& cascade = infos[34];
		Ok(cascade.id == "cascading-word-sizes" && cascade.params[0].unit == "size", "a type size");
		Ok(infos[22].params[2].unit.empty(), "a plain number");
		const PtsModifierInfo& mesostic = infos[22];
		Ok(mesostic.id == "mesostic" && mesostic.params.size() == 3, "mesostic's params");
		Ok(mesostic.params[0].type == "text" && mesostic.params[0].defaultValue.string == "Call me Ishmael", "text");
		Ok(mesostic.params[1].type == "select" && mesostic.params[1].options.size() == 2 &&
		   mesostic.params[1].options[1].second == "Restart each paragraph", "select");
		Ok(mesostic.params[2].type == "number" && mesostic.params[2].hasMax && mesostic.params[2].max == 100, "number");
	});

	Test("the stack editor: add, move, toggle and set params against their declarations", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		std::vector<PtsModifierInfo> infos;
		for (const std::string& id : host->GetIDs())
		{
			std::string json;
			std::string error;
			PtsModifierInfo info;
			host->Describe(id, json);
			PtsParseModifierInfo(id, json, info, error);
			infos.push_back(info);
		}
		PtsStackEditor editor(infos);
		Ok(editor.Add("justify") && editor.Add("tex-justify") && !editor.Add("nothing"), "add");
		Ok(editor.Count() == 2 && editor.GetSelected() == 1 && editor.NameOf(1) == "TeX justify", "selected");
		Ok(editor.GetParam(1, "extraSpace") == "0.33" && editor.GetParam(1, "frenchSpacing") == "false", "defaults");
		Ok(editor.Add("center-on-word-space") && editor.GetParam(2, "position") == "50", "50, not 5e+01: " + editor.GetParam(2, "position"));
		std::string set;
		Ok(editor.SetParam(2, "position", "12.5", set) && editor.GetParam(2, "position") == "12.5", "12.5");
		Ok(editor.SetParam(2, "position", "10", set) && editor.GetParam(2, "position") == "10", "10");
		Ok(editor.Nudged(2, "position", "10", 1) == "11" && editor.Nudged(2, "position", "10", -10) == "0", "nudged by its step");
		Ok(editor.Nudged(2, "position", "95", 10) == "100" && editor.Nudged(2, "position", "x", 1) == "11", "within its range; from its value");
		editor.Remove(2);
		editor.Select(1);
		std::string error;
		Ok(editor.SetParam(1, "extraSpace", "0.5", error) && editor.SetParam(1, "frenchSpacing", "true", error), error);
		Ok(!editor.SetParam(1, "extraSpace", "2", error) && error.find("from 0 to 1") != std::string::npos, "range: " + error);
		Ok(!editor.SetParam(1, "extraSpace", "a lot", error), "not a number");
		Ok(editor.GetStack()[1].params == "{\"extraSpace\":0.5,\"frenchSpacing\":true}", editor.GetStack()[1].params);
		Ok(editor.SetParam(1, "extraSpace", "0.33", error) && editor.GetStack()[1].params == "{\"frenchSpacing\":true}", "back to the default");
		editor.Move(1, -1);
		Ok(editor.GetStack()[0].id == "tex-justify" && editor.GetSelected() == 0, "moved with its selection");
		editor.SetEnabled(1, false);
		Ok(PtsStackText(editor.GetStack()) == "[\n  {\"id\": \"tex-justify\", \"params\": {\"frenchSpacing\":true}},\n  {\"id\": \"justify\", \"enabled\": false}\n]",
		   PtsStackText(editor.GetStack()));
		Ok(editor.Add("alternate-left-right-rag") && !editor.SetParam(2, "count", "sometimes", error) && editor.SetParam(2, "count", "story", error), "select");
		editor.Remove(0);
		Ok(editor.Count() == 2 && editor.GetStack()[0].id == "justify" && editor.GetSelected() == 1, "removed");
		editor.Remove(1);
		Ok(editor.GetSelected() == 0, "the last removed, the one before selected");
	});

	Test("modifiers the engine can't run yet, unknown ones and bad params are refused", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		Ok(FindError(host, "nothing") == "no modifier \"nothing\"", "unknown");
		Ok(FindError(host, "align-center", "[1]") != "", "params a list");
		Ok(FindError(host, "align-center", "{") != "", "params not JSON");
		for (const char* id : {"align-center", "justify", "semi-justify", "center-on-letter", "center-on-word-space", "stretch-sentence-spaces", "tex-justify", "bind-short-words",
							   "alternate-left-right-rag", "alternate-justified-rag", "mesostic", "relative-indent"})
		{
			Ok(FindError(host, id) == "", std::string(id) + ": " + FindError(host, id));
		}
		Ok(FindError(host, "cascading-word-sizes") == "", "cascade");
	});

	Test("a hook that throws is skipped and logged once; one that runs too long is stopped", []
	{
		const std::string folder = Folder({
			{"index.js", "import loops from \"./loops.js\";\n"
						 "export default [{ id: \"throws\", pins() { throw new Error(\"no pins\"); },\n"
						 "  align() { return 0.5; } }, loops];\n"},
			{"loops.js", "export default { id: \"loops\", align() { for (;;) {} } };\n"}});
		const std::shared_ptr<PtsScriptHost> host = Host(folder);
		if (host == nullptr) return;
		messages.clear();
		const PtsModifierStack throws = Scripted(host, {"throws"});
		Near(Set(throws, u"ab cd").solution.xs[0], 27.5);
		Near(Set(throws, u"ab cd").solution.xs[0], 27.5);
		Ok(messages.size() == 1 && messages[0].find("no pins") != std::string::npos, "logged once");
		Near(Set(Scripted(host, {"loops"}), u"ab cd").solution.xs[0], 0);
		Ok(messages.size() == 2 && messages[1].find("interrupted") != std::string::npos, "stopped: " + (messages.size() > 1 ? messages[1] : ""));
	});

	Test("load errors say what's wrong; modules load only from the folder", []
	{
		std::string error;
		Ok(PtsScriptHost::Load(Folder({}), nullptr, error) == nullptr && error.find("index.js") != std::string::npos, "no index.js: " + error);
		Ok(PtsScriptHost::Load(Folder({{"index.js", "export default [;"}}), nullptr, error) == nullptr &&
		   error.find("SyntaxError") != std::string::npos, "syntax: " + error);
		Ok(PtsScriptHost::Load(Folder({{"index.js", "import x from \"../elsewhere.js\"; export default [];"}}), nullptr, error) == nullptr &&
		   error.find("isn't in the modifier files' folders") != std::string::npos, "outside: " + error);
		Ok(PtsScriptHost::Load(Folder({{"index.js", "throw new Error(\"broken\"); export default [];"}}), nullptr, error) == nullptr &&
		   error.find("broken") != std::string::npos, "throws: " + error);
	});

	Test("users' modifier files load beside the built-in ones; those that can't are left out, saying why", []
	{
		const std::string user = Folder({
			{"mine.js", "import { applyLimits } from \"public-typesetting-system/util.js\";\n"
						"import { half } from \"./helper.js\";\n"
						"export default { id: \"mine\", name: \"Mine\",\n"
						"  glue(space) { applyLimits(space); },\n"
						"  pins(line) { return [{ at: \"start\", x: line.span.x0 }, { at: \"end\", x: line.span.x1 - half(0) }]; } };\n"},
			{"helper.js", "export function half(x) { return x / 2; }\n"},
			{"taken.js", "export default { id: \"justify\" };\n"},
			{"broken.js", "export default {;\n"},
			{"number.js", "export default 42;\n"},
			{"later.js", "export default { id: \"later\", fitsLine() { return true; } };\n"},
			{"escape.js", "import x from \"../outside.js\";\nexport default { id: \"escape\" };\n"},
			{"zed.js", "export default { id: \"zed\", align() { return 1; } };\n"},
			{"zone.js", "export default { id: \"zone\",\n"
						"  glue(space, ctx) { if (\"lineIndex\" in ctx || \"span\" in ctx) throw new Error(\"a line in glue's ctx\");\n"
						"    space.stretch = space.char === 2 ? 1 : 0; },\n"
						"  rag(line) { return { zone: 7 }; },\n"
						"  pins(line) { return [{ at: \"end\", x: line.span.x0 + line.ragZone + line.naturalWidth + line.stretch }]; } };\n"},
			{"notes.txt", "not a modifier"},
		});
		messages.clear();
		std::string error;
		const std::shared_ptr<PtsScriptHost> host = PtsScriptHost::Load(directory, user, [](const std::string& message) { messages.push_back(message); }, error);
		Ok(host != nullptr, "load: " + error);
		if (host == nullptr) return;
		const std::vector<std::string> ids = host->GetIDs();
		Ok(ids.size() == 40 && ids[37] == "mine" && ids[38] == "zed" && ids[39] == "zone", "the built-in ones, then the user's, by file name");
		const auto logged = [](const std::string& file, const std::string& why)
		{
			for (const std::string& message : messages)
			{
				if (message.find(file) != std::string::npos && message.find(why) != std::string::npos)
				{
					return true;
				}
			}
			return false;
		};
		Ok(logged("taken.js", "is taken"), "an id already taken");
		Ok(logged("broken.js", "SyntaxError"), "a file that can't load");
		Ok(logged("number.js", "isn't a modifier"), "a default export that isn't a modifier");
		Ok(logged("later.js", "doesn't call yet"), "a hook to come");
		Ok(logged("escape.js", "isn't in the modifier files' folders"), "a module from elsewhere");
		Ok(!logged("helper.js", "left out"), "a module for others to import isn't a problem");
		Ok(logged("mine.js", "Loaded the user's modifier mine"), "what loaded");

		// It works as a modifier: justified, pinned at both ends.
		const PtsModifierStack stack = Scripted(host, {"mine"});
		const PtsEvaluation evaluation = Set(stack, u"aa bb cc", false, 72.0);
		Ok(evaluation.fits && evaluation.solution.kept.size() == 2, "pinned");
		Near(evaluation.solution.xs.back() + 10.0, 72.0, "the last item ends at the span's end");
		// glue on each space, knowing only where it is; rag's zone on the line pins see.
		messages.clear();
		const PtsEvaluation zoned = Set(Scripted(host, {"zone"}), u"aa bb cc", false, 100.0);
		Ok(messages.empty(), "glue's ctx has no line");
		Ok(zoned.line.expansions.size() == 2 && zoned.line.expansions[0].stretch == 1 && zoned.line.expansions[1].stretch == 0,
		   "space.char, the space's own");
		Near(zoned.line.ragZone, 7, "the zone");
		Near(zoned.solution.xs.back() + 10.0, 7 + 70 + 1, "the end where pins put it");
		std::string info;
		Ok(host->Describe("mine", info) && info.find("\"Mine\"") != std::string::npos, "described: " + info);
	});

	Test("align is asked for only when a pins hook reads it, once, after the rag hooks; or for a line built", []
	{
		const std::string user = Folder({
			// How many times align was asked for, as its break penalty.
			{"asks.js", "let asked = 0;\n"
						"export default { id: \"asks\", align() { asked++; return 0.25; }, breakPenalty() { return asked; } };\n"},
			{"ignores.js", "export default { id: \"ignores\", pins(line) { return [{ at: \"start\", x: 1 }]; } };\n"},
			{"reads.js", "export default { id: \"reads\", rag() { return { zone: 3 }; },\n"
						 "  pins(line) { const once = line.align; return [{ at: \"start\", x: once * 100 + line.align + line.ragZone }]; } };\n"},
		});
		std::string error;
		const std::shared_ptr<PtsScriptHost> host = PtsScriptHost::Load(directory, user, nullptr, error);
		Ok(host != nullptr, "load: " + error);
		if (host == nullptr) return;
		PtsLineContext ctx;
		ctx.evaluation = PtsNewEvaluation();
		const PtsBreakCandidate candidate;
		const auto run = [&](const std::vector<std::string>& ids, bool withAlign, PtsLightLine& light)
		{
			const PtsModifierStack stack = Scripted(host, ids);
			light.span.x1 = 100.0;
			light.naturalWidth = 50.0;
			std::vector<PtsPinGroup> groups;
			PtsLightHooks(stack, light, ctx, groups, withAlign);
			return groups;
		};
		const PtsModifierStack asks = Scripted(host, {"asks"});
		PtsLightLine ignored;
		const std::vector<PtsPinGroup> ignoredPins = run({"asks", "ignores"}, false, ignored);
		Near(asks[0]->BreakPenalty(candidate, ctx), 0, "not asked when no pins read it");
		Ok(ignoredPins.size() == 1 && ignoredPins[0].size() == 1, "the pins all the same");
		Near(ignored.align, 0, "a line measured: align unknown, 0");
		PtsLightLine read;
		const std::vector<PtsPinGroup> readPins = run({"asks", "reads"}, false, read);
		Near(asks[0]->BreakPenalty(candidate, ctx), 1, "asked once, though read twice");
		Ok(readPins.size() == 1 && readPins[0].size() == 1, "one pin");
		if (readPins.size() == 1 && readPins[0].size() == 1)
		{
			Near(readPins[0][0].x, 25 + 0.25 + 3, "the pin from align, the earliest's, and the rag zone");
		}
		PtsLightLine built;
		run({"asks", "ignores"}, true, built);
		Near(asks[0]->BreakPenalty(candidate, ctx), 2, "asked for a line built");
		Near(built.align, 0.25, "its align");
		Ok(built.alignKnown && !built.askAlign, "nothing left to ask with");
	});

	Test("lines tried from a start share a ctx, made again when what it shows changes, the text by its contents", []
	{
		const std::string user = Folder({
			// The ctx it saw last, and how many different ones, as its break penalty.
			{"sees.js", "let last = null; let seen = 0;\n"
						"export default { id: \"sees\", breakPenalty(candidate, ctx) {\n"
						"  if (ctx !== last) { seen++; last = ctx; } return seen * 1000 + ctx.text.length + ctx.lineIndex * 100; } };\n"},
		});
		std::string error;
		const std::shared_ptr<PtsScriptHost> host = PtsScriptHost::Load(directory, user, nullptr, error);
		Ok(host != nullptr, "load: " + error);
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"sees"});
		std::u16string text = u"abc";
		PtsLineContext ctx;
		ctx.text = &text;
		const PtsBreakCandidate candidate;
		const auto penalty = [&]
		{
			ctx.evaluation = PtsNewEvaluation(); // another line tried
			return stack[0]->BreakPenalty(candidate, ctx);
		};
		Near(penalty(), 1003, "the first");
		Near(penalty(), 1003, "another line from the start: the same ctx");
		ctx.lineIndex = 1;
		Near(penalty(), 2103, "another line index: another ctx");
		text = u"abcdef"; // the same string, other contents: a paragraph where the last was
		Near(penalty(), 3106, "another text at the same address: another ctx, with it");
	});

	Test("ctx.style.indents: the paragraph's indents", []
	{
		const std::string user = Folder({
			{"indents.js", "export default { id: \"indents\",\n"
						   "  breakPenalty(candidate, ctx) {\n"
						   "    const { left, right, firstLine } = ctx.style.indents;\n"
						   "    return left * 100 + right * 10 + firstLine; } };\n"},
		});
		std::string error;
		const std::shared_ptr<PtsScriptHost> host = PtsScriptHost::Load(directory, user, [](const std::string&) {}, error);
		Ok(host != nullptr, "load: " + error);
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"indents"});
		const std::u16string text = u"aaa bbb";
		PtsLineContext ctx;
		ctx.text = &text;
		ctx.style.fontSize = 10.0;
		ctx.style.indents.left = 3.0;
		ctx.style.indents.right = 2.0;
		ctx.style.indents.firstLine = -1.0;
		Near(stack[0]->BreakPenalty(PtsBreakCandidate(), ctx), 319, "left 3, right 2, first line -1");
		ctx.style.indents.right = 4.0;
		Near(stack[0]->BreakPenalty(PtsBreakCandidate(), ctx), 339, "a new ctx when they change");
	});

	Test("ctx.startChar: where the line starts in the text, for a limit on characters", []
	{
		const std::string user = Folder({
			{"char-limit.js", "export default { id: \"char-limit\",\n"
							 "  breakPenalty(candidate, ctx) {\n"
							 "    return ctx.text.slice(ctx.startChar, candidate.char).trim().length > 7 ? 10000 : 0; } };\n"},
		});
		std::string error;
		const std::shared_ptr<PtsScriptHost> host = PtsScriptHost::Load(directory, user, [](const std::string&) {}, error);
		Ok(host != nullptr, "load: " + error);
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"char-limit"});
		const std::u16string text = u"aaa bbb ccc ddd";
		PtsLineContext ctx;
		ctx.text = &text;
		PtsBreakCandidate candidate;
		candidate.charIndex = 8; // "aaa bbb "
		Near(stack[0]->BreakPenalty(candidate, ctx), 0, "aaa bbb");
		candidate.charIndex = 12;
		Near(stack[0]->BreakPenalty(candidate, ctx), 10000, "aaa bbb ccc");
		ctx.startChar = 4;
		Near(stack[0]->BreakPenalty(candidate, ctx), 0, "bbb ccc");
	});

	Test("placeLine's item.baselineShift is kept per item, and seen by the hooks after it", []
	{
		const std::string user = Folder({
			{"tail.js", "import { lastVisible } from \"public-typesetting-system/util.js\";\n"
						"export default { id: \"tail\", placeLine(line) {\n"
						"  let left = 2;\n"
						"  for (let i = lastVisible(line); i >= 0 && left > 0; i--) {\n"
						"    if (line.items[i].isSpace) continue;\n"
						"    line.items[i].baselineShift = 4; left--; } } };\n"},
			{"more.js", "export default { id: \"more\", placeLine(line) { line.items[0].baselineShift = (line.items[0].baselineShift ?? 0) - 1.5;\n"
						"  line.items[7].baselineShift += 1; } };\n"},
			{"notes.js", "export default { id: \"notes\", placeLine(line) { line.meta.noted = true; } };\n"},
		});
		std::string error;
		const std::shared_ptr<PtsScriptHost> host = PtsScriptHost::Load(directory, user, [](const std::string&) {}, error);
		Ok(host != nullptr, "load: " + error);
		if (host == nullptr) return;
		// "aa bb cc ": the last two letters, then the first, which "more" also changes.
		PtsModifierStack stack = Scripted(host, {"tail", "notes", "more"});
		PtsEvaluation line = Set(stack, u"aa bb cc ");
		PtsPlaceLine(stack, line);
		Ok(line.shifts.size() == 9, "one per item");
		if (line.shifts.size() != 9) return;
		Near(line.shifts[0], -1.5, "set by the later hook");
		Near(line.shifts[1], 0, "left as it is");
		Near(line.shifts[6], 4, "the second to last letter");
		Near(line.shifts[7], 5, "the last letter, added to");
		Near(line.shifts[8], 0, "the trailing space");
		Ok(line.meta == "{\"noted\":true}", "the meta still: " + line.meta);
		// A hook that doesn't read the items leaves none.
		stack = Scripted(host, {"notes"});
		line = Set(stack, u"aa bb");
		PtsPlaceLine(stack, line);
		Ok(line.shifts.empty(), "no shifts");
	});

	Test("soft justify: a line short of the zone stretches toward its edge, and the zone reaches the solver", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"soft-justify"}, "{\"zone\": 20}");
		PtsWordSpacing loose;
		loose.max = 10;
		// "aaa bbb" (65) in 100, with a 20 pt zone: stretched to its edge, 80.
		const PtsEvaluation stretched = Set(stack, u"aaa bbb", false, 100, loose);
		Near(stretched.line.ragZone, 20, "glue's line.ragZone, read back");
		Near(stretched.solution.xs[6] + 10, 80, "to the zone's edge");
		// The usual ragged cost (PtsSolver.h).
		const auto usual = [](double room) { return 10.0 * std::sqrt(1.0 + std::pow(room / kPtsRagRoom, 2.0)) - 10.0; };
		Near(stretched.solution.cost.ragged, usual(20), "20 unused, within the zone: the usual cost");
		// "aaaa bbbb" (85) ends in the zone: left as it is.
		const PtsEvaluation inZone = Set(stack, u"aaaa bbbb", false, 100, loose);
		Ok(inZone.solution.kept.empty(), "no pins");
		Near(inZone.solution.xs[8] + 10, 85, "natural");
		// At 133% word spacing it gets only so far, and the room past the zone costs more.
		const PtsEvaluation limited = Set(stack, u"aaa bbb", false, 100);
		const double end = 65 + 5 * 0.33;
		Near(limited.solution.xs[6] + 10, end, "as far as word spacing goes");
		const double unused = 100 - end;
		Near(limited.solution.cost.ragged, usual(unused) + 100 * std::pow((unused - 20) / 20, 3), "past the zone");
		// The last line isn't stretched.
		Ok(Set(stack, u"aaa bbb", true, 100, loose).solution.kept.empty(), "last line");
	});

	Test("soft justify with center on a word space: each end held if it fits, on its own", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		PtsModifierStack stack = Scripted(host, {"soft-justify"}, "{\"zone\": 20, \"lastLine\": true}");
		const PtsModifierStack axis = Scripted(host, {"center-on-word-space"});
		stack.insert(stack.end(), axis.begin(), axis.end());
		PtsWordSpacing loose;
		loose.max = 10;
		// "a bbb cc" (70) in 100, its second space at the axis, 50: soft justify's
		// ends at 10 and 90, but "a bbb" can't shrink to 40 before the axis. The
		// end still can be met, and is; the start is dropped, at no cost.
		const PtsEvaluation set = Set(stack, u"a bbb cc", true, 100, loose);
		Near(set.solution.xs[7] + 10, 90, "the end");
		Ok(set.solution.dropped.size() == 1 && set.solution.dropped[0].at == PtsPin::kStart, "the start dropped");
		Near(set.solution.cost.dropped, 0, "no cost");
	});

	Test("rag no word on air: the line below has to reach under a line's last word", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"rag-no-word-on-air"});
		Ok(PtsHasLineState(stack), "has line state");
		const std::u16string text = u"aaa bbbbbb cc dd eeeeeeee";
		PtsSpan span;
		span.x1 = 100;
		PtsLineContext ctx;
		ctx.span = span;
		ctx.text = &text;
		ctx.measure = [](const std::u16string& part)
		{
			double width = 0.0;
			for (char16_t c : part)
			{
				width += c == u' ' ? 5.0 : 10.0;
			}
			return width;
		};
		// The line "aaa bbbbbb ", its last word from 35 to 95.
		std::vector<PtsSolverItem> items = Items(text);
		items.resize(11);
		const auto lineEnd = [&](int lineIndex)
		{
			PtsLineContext at = ctx;
			at.lineIndex = lineIndex;
			return PtsFinishLine(stack, PtsEvaluateLine(stack, PtsMakeLine(items, span, PtsWordSpacing()), at));
		};
		// After a later line: where the line below has to end, after "dd".
		const PtsState reach = lineEnd(1);
		Ok(reach == "{\"ragNoWordOnAir\":16}", "reach: " + reach);
		// After a first line: its last word's place, for the line below's own span.
		const PtsState word = lineEnd(0);
		Ok(word == "{\"ragNoWordOnAir\":{\"word\":[35,95]}}", "word: " + word);
		for (const PtsState& lineState : {reach, word})
		{
			PtsLineContext below = ctx;
			below.lineIndex = 2;
			below.startChar = 11;
			below.lineState = lineState;
			PtsBreakCandidate candidate;
			candidate.charIndex = 14; // "cc "
			Near(stack[0]->BreakPenalty(candidate, below), 10000, lineState + ": cc falls short");
			candidate.charIndex = 17; // "cc dd "
			Near(stack[0]->BreakPenalty(candidate, below), 0, lineState + ": cc dd reaches under");
		}
	});

	Test("shift paragraph ends: a one-line paragraph's first and last letters, shifted apart, ramped", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		const PtsModifierStack stack = Scripted(host, {"shift-paragraph-ends"});
		PtsEvaluation line = Set(stack, u"aa bb cc", true);
		PtsPlaceLine(stack, line);
		Ok(line.shifts.size() == 8, "one per item");
		if (line.shifts.size() != 8) return;
		NearAll(line.shifts, {-4, -8.0 / 3, 0, -4.0 / 3, 4.0 / 3, 0, 8.0 / 3, 4});
		Ok(line.meta.find("tailShift") != std::string::npos, "meta: " + line.meta);
	});

	Test("the fast path: every modifier file's lines cost what they do built, and break the same", []
	{
		const std::shared_ptr<PtsScriptHost> host = Host();
		if (host == nullptr) return;
		messages.clear();
		int stacks = 0;
		for (const std::string& id : host->GetIDs())
		{
			for (const std::vector<std::string>& ids : {std::vector<std::string>{id}, std::vector<std::string>{"justify", id}})
			{
				const PtsModifierStack stack = Scripted(host, ids);
				if (!PtsFastLines::Applies(stack))
				{
					continue;
				}
				stacks++;
				const std::string name = ids.size() == 1 ? id : "justify + " + id;
				int measured = 0;
				for (uint32_t seed = 1; seed <= 10; seed++)
				{
					measured += PtsFastCheck::Check(stack, PtsFastCheck::RandomSetting(seed, 30), name);
				}
				Ok(measured > 200, name + ": " + std::to_string(measured) + " measured");
				for (uint32_t seed = 1; seed <= 4; seed++)
				{
					PtsFastCheck::SameBreaks(stack, PtsFastCheck::RandomSetting(seed, 60), name);
				}
			}
		}
		Ok(stacks >= 40, std::to_string(stacks) + " stacks");
		Ok(messages.empty(), "no hook threw: " + (messages.empty() ? std::string() : messages[0]));
		Ok(!PtsFastLines::Applies(Scripted(host, {"mesostic"})) && !PtsFastLines::Applies(Scripted(host, {"rag-no-word-on-air"})),
		   "not with lineEnd");
	});

	return Finish();
}

// End, PtsScriptTest.cpp.
