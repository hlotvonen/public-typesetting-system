//========================================================================================
//
//  The demo's modifier files, run in QuickJS.
//
//========================================================================================

#include "UtxScript.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>

#include "quickjs.h"

namespace
{
	/** How long one hook may run before it is stopped, so a modifier that
		loops can't hang InDesign. */
	const std::chrono::milliseconds kHookTimeLimit(1000);

	/** How long loading the modifier files may take: they are read from disk,
		at InDesign's busy start, which a hook's limit was once too short for. */
	const std::chrono::milliseconds kLoadTimeLimit(30000);

	/** QuickJS's limits: memory, and the C stack it may use, which must fit
		a secondary thread's 512 KB. */
	const size_t kMemoryLimit = 64 * 1024 * 1024;
	const size_t kStackLimit = 256 * 1024;

	/** The demo's hooks the engine doesn't call yet (plan.md): a modifier
		with one is left out. It calls glue, align, pins, breakPenalty,
		lineEnd, lineSpan, lineStart, firstBaseline, placeLine and paragraphEnd. */
	const char* const kHooksToCome[] = {"paragraphStart", "fitsLine"};

	/** The host module, beside index.js so its import resolves there. It keeps
		the modifiers by id and calls their hooks with the modifier as this. */
	const char* const kHostModuleName = "untext-host.js";
	const char* const kHostModule = R"JS(
import modifiers from "./index.js";

const byId = new Map(modifiers.map((modifier) => [modifier.id, modifier]));

globalThis.untext = {
  empty: Object.freeze({}),
  state: (json) => Object.freeze(JSON.parse(json)),
  ids: () => [...byId.keys()],
  hooks(id) {
    const modifier = byId.get(id);
    return modifier ? Object.keys(modifier).filter((key) => typeof modifier[key] === "function") : null;
  },
  params(id, json) {
    const params = {};
    for (const [key, spec] of Object.entries(byId.get(id).params ?? {})) params[key] = spec.default;
    const given = json ? JSON.parse(json) : {};
    if (given === null || typeof given !== "object" || Array.isArray(given)) throw new TypeError("params aren't an object");
    return Object.assign(params, given);
  },
  describe(id) {
    const modifier = byId.get(id);
    return modifier ? JSON.stringify({ name: modifier.name ?? id, params: modifier.params ?? {} }) : null;
  },
  call(id, hook, ...args) {
    return byId.get(id)[hook](...args);
  },
};
)JS";

	/** A value that is freed when it goes out of scope. */
	class Value
	{
	public:
		Value(JSContext* context, JSValue value) : fContext(context), fValue(value) {}
		~Value() { JS_FreeValue(fContext, fValue); }
		Value(const Value&) = delete;
		Value& operator=(const Value&) = delete;

		JSValueConst Get() const { return fValue; }
		/** @return the value, which the caller now frees. */
		JSValue Take()
		{
			const JSValue value = fValue;
			fValue = JS_UNDEFINED;
			return value;
		}

	private:
		JSContext* fContext;
		JSValue fValue;
	};

	std::string ToString(JSContext* context, JSValueConst value)
	{
		const char* text = JS_ToCString(context, value);
		const std::string result = text != nullptr ? text : "";
		JS_FreeCString(context, text);
		return result;
	}

	/** The pending exception's message and stack. Clears it. */
	std::string TakeException(JSContext* context)
	{
		Value exception(context, JS_GetException(context));
		std::string message = ToString(context, exception.Get());
		if (JS_IsObject(exception.Get()))
		{
			Value stack(context, JS_GetPropertyStr(context, exception.Get(), "stack"));
			if (JS_IsString(stack.Get()))
			{
				message += "\n" + ToString(context, stack.Get());
			}
		}
		return message;
	}

	double NumberOf(JSContext* context, JSValueConst object, const char* name, double fallback)
	{
		Value value(context, JS_GetPropertyStr(context, object, name));
		double number = fallback;
		if (JS_IsNumber(value.Get()))
		{
			JS_ToFloat64(context, &number, value.Get());
		}
		return number;
	}

	bool BoolOf(JSContext* context, JSValueConst object, const char* name)
	{
		Value value(context, JS_GetPropertyStr(context, object, name));
		return JS_ToBool(context, value.Get()) > 0;
	}

	std::string StringOf(JSContext* context, JSValueConst object, const char* name)
	{
		Value value(context, JS_GetPropertyStr(context, object, name));
		return JS_IsString(value.Get()) ? ToString(context, value.Get()) : std::string();
	}

	int LengthOf(JSContext* context, JSValueConst array)
	{
		return static_cast<int>(NumberOf(context, array, "length", 0.0));
	}

	void SetNumber(JSContext* context, JSValueConst object, const char* name, double number)
	{
		JS_SetPropertyStr(context, object, name, JS_NewFloat64(context, number));
	}

	const char* KindName(UtxExpansion::Kind kind)
	{
		switch (kind)
		{
		case UtxExpansion::kLetter: return "letter";
		case UtxExpansion::kGlyph: return "glyph";
		case UtxExpansion::kSentence: return "sentence";
		case UtxExpansion::kIndent: return "indent";
		case UtxExpansion::kSpace: break;
		}
		return "space";
	}

	UtxExpansion::Kind KindOf(const std::string& name, UtxExpansion::Kind fallback)
	{
		if (name == "space") return UtxExpansion::kSpace;
		if (name == "letter") return UtxExpansion::kLetter;
		if (name == "glyph") return UtxExpansion::kGlyph;
		if (name == "sentence") return UtxExpansion::kSentence;
		if (name == "indent") return UtxExpansion::kIndent;
		return fallback;
	}

	JSValue PartsToJS(JSContext* context, const std::vector<UtxExpansionPart>& parts)
	{
		JSValue array = JS_NewArray(context);
		for (size_t n = 0; n < parts.size(); n++)
		{
			JSValue part = JS_NewObject(context);
			SetNumber(context, part, "priority", parts[n].priority);
			SetNumber(context, part, "shrink", parts[n].shrink);
			SetNumber(context, part, "stretch", parts[n].stretch);
			JS_SetPropertyUint32(context, array, static_cast<uint32_t>(n), part);
		}
		return array;
	}

	std::vector<UtxExpansionPart> PartsOf(JSContext* context, JSValueConst object, const char* name)
	{
		std::vector<UtxExpansionPart> parts;
		Value array(context, JS_GetPropertyStr(context, object, name));
		if (!JS_IsArray(context, array.Get()))
		{
			return parts;
		}
		const int count = LengthOf(context, array.Get());
		for (int n = 0; n < count; n++)
		{
			Value part(context, JS_GetPropertyUint32(context, array.Get(), n));
			UtxExpansionPart value;
			value.priority = static_cast<int>(NumberOf(context, part.Get(), "priority", 0.0));
			value.shrink = NumberOf(context, part.Get(), "shrink", 0.0);
			value.stretch = NumberOf(context, part.Get(), "stretch", 0.0);
			parts.push_back(value);
		}
		return parts;
	}

	/** An expansion as plan.md's Expansion. */
	JSValue ExpansionToJS(JSContext* context, const UtxExpansion& e)
	{
		JSValue object = JS_NewObject(context);
		SetNumber(context, object, "after", e.after);
		SetNumber(context, object, "count", e.count);
		JS_SetPropertyStr(context, object, "kind", JS_NewString(context, KindName(e.kind)));
		SetNumber(context, object, "natural", e.natural);
		SetNumber(context, object, "shrink", e.shrink);
		SetNumber(context, object, "stretch", e.stretch);
		SetNumber(context, object, "priority", e.priority);
		if (!e.more.empty())
		{
			JS_SetPropertyStr(context, object, "more", PartsToJS(context, e.more));
		}
		JS_SetPropertyStr(context, object, "overstretch", JS_NewBool(context, e.overstretch));
		if (e.limits.set)
		{
			JSValue limits = JS_NewObject(context);
			SetNumber(context, limits, "shrink", e.limits.shrink);
			SetNumber(context, limits, "stretch", e.limits.stretch);
			if (!e.limits.more.empty())
			{
				JS_SetPropertyStr(context, limits, "more", PartsToJS(context, e.limits.more));
			}
			JS_SetPropertyStr(context, object, "limits", limits);
		}
		return object;
	}

	UtxExpansion ExpansionOf(JSContext* context, JSValueConst object, const UtxExpansion& before)
	{
		UtxExpansion e;
		e.after = static_cast<int>(NumberOf(context, object, "after", before.after));
		e.count = static_cast<int>(NumberOf(context, object, "count", before.count));
		e.kind = KindOf(StringOf(context, object, "kind"), before.kind);
		e.natural = NumberOf(context, object, "natural", 0.0);
		e.shrink = NumberOf(context, object, "shrink", 0.0);
		e.stretch = NumberOf(context, object, "stretch", 0.0);
		e.priority = static_cast<int>(NumberOf(context, object, "priority", 0.0));
		e.more = PartsOf(context, object, "more");
		e.overstretch = BoolOf(context, object, "overstretch");
		Value limits(context, JS_GetPropertyStr(context, object, "limits"));
		if (JS_IsObject(limits.Get()))
		{
			e.limits.set = true;
			e.limits.shrink = NumberOf(context, limits.Get(), "shrink", 0.0);
			e.limits.stretch = NumberOf(context, limits.Get(), "stretch", 0.0);
			e.limits.more = PartsOf(context, limits.Get(), "more");
		}
		return e;
	}

	const char* BreakKindName(UtxBreakCandidate::Kind kind)
	{
		switch (kind)
		{
		case UtxBreakCandidate::kEnd: return "end";
		case UtxBreakCandidate::kLineEnd: return "line-end";
		case UtxBreakCandidate::kInside: return "inside";
		case UtxBreakCandidate::kSpace: break;
		}
		return "space";
	}

	/** A break candidate as engine.js's: { end, kind, char, penalty }. */
	JSValue CandidateToJS(JSContext* context, const UtxBreakCandidate& candidate)
	{
		JSValue object = JS_NewObject(context);
		SetNumber(context, object, "end", candidate.end);
		JS_SetPropertyStr(context, object, "kind", JS_NewString(context, BreakKindName(candidate.kind)));
		SetNumber(context, object, "char", candidate.charIndex);
		SetNumber(context, object, "penalty", candidate.penalty);
		return object;
	}

	JSValue SpanToJS(JSContext* context, const UtxSpan& span)
	{
		JSValue object = JS_NewObject(context);
		SetNumber(context, object, "x0", span.x0);
		SetNumber(context, object, "x1", span.x1);
		return object;
	}

	JSValue PinToJS(JSContext* context, const UtxPin& pin)
	{
		JSValue object = JS_NewObject(context);
		const char* at = pin.at == UtxPin::kEnd ? "end" : pin.at == UtxPin::kExpansion ? "expansion" :
						 pin.at == UtxPin::kItem ? "item" : "start";
		JS_SetPropertyStr(context, object, "at", JS_NewString(context, at));
		if (pin.at == UtxPin::kExpansion || pin.at == UtxPin::kItem)
		{
			SetNumber(context, object, pin.at == UtxPin::kExpansion ? "expansion" : "item", pin.index);
		}
		SetNumber(context, object, "x", pin.x);
		JS_SetPropertyStr(context, object, "required", JS_NewBool(context, pin.required));
		return object;
	}

	/** A line as plan.md's Line, as far as the engine has it: items at x 0,
		expansions, span, natural width and align. With a solution, as lineEnd
		sees it: items at their x, the pins kept, cost, penalty and fitness. */
	JSValue LineToJS(JSContext* context, const UtxSolverLine& line, const UtxEvaluation* solved = nullptr)
	{
		JSValue object = JS_NewObject(context);
		JSValue items = JS_NewArray(context);
		for (size_t k = 0; k < line.items.size(); k++)
		{
			JSValue item = JS_NewObject(context);
			SetNumber(context, item, "width", line.items[k].width);
			JS_SetPropertyStr(context, item, "isSpace", JS_NewBool(context, line.items[k].isSpace));
			SetNumber(context, item, "char", line.items[k].charIndex);
			const bool placed = solved != nullptr && k < solved->solution.xs.size();
			SetNumber(context, item, "x", placed ? solved->solution.xs[k] : 0.0);
			JS_SetPropertyUint32(context, items, static_cast<uint32_t>(k), item);
		}
		JS_SetPropertyStr(context, object, "items", items);
		JSValue expansions = JS_NewArray(context);
		for (size_t i = 0; i < line.expansions.size(); i++)
		{
			JS_SetPropertyUint32(context, expansions, static_cast<uint32_t>(i), ExpansionToJS(context, line.expansions[i]));
		}
		JS_SetPropertyStr(context, object, "expansions", expansions);
		JS_SetPropertyStr(context, object, "span", SpanToJS(context, line.span));
		SetNumber(context, object, "naturalWidth", line.naturalWidth);
		SetNumber(context, object, "align", line.align);
		SetNumber(context, object, "lead", line.lead);
		SetNumber(context, object, "baseline", line.baseline);
		JSValue pins = JS_NewArray(context);
		if (solved != nullptr)
		{
			for (size_t n = 0; n < solved->solution.kept.size(); n++)
			{
				JS_SetPropertyUint32(context, pins, static_cast<uint32_t>(n), PinToJS(context, solved->solution.kept[n]));
			}
			SetNumber(context, object, "cost", solved->solution.cost.total);
			SetNumber(context, object, "penalty", solved->penalty);
			SetNumber(context, object, "fitness", solved->solution.fitness);
		}
		JS_SetPropertyStr(context, object, "pins", pins);
		JSValue meta = JS_UNDEFINED;
		if (solved != nullptr && !solved->meta.empty())
		{
			meta = JS_ParseJSON(context, solved->meta.data(), solved->meta.size(), "meta");
			if (!JS_IsObject(meta))
			{
				JS_FreeValue(context, meta);
				meta = JS_UNDEFINED;
			}
		}
		JS_SetPropertyStr(context, object, "meta", JS_IsUndefined(meta) ? JS_NewObject(context) : meta);
		return object;
	}

	/** UTF-8 from QuickJS as UTF-16. */
	std::u16string ToUTF16(const std::string& utf8)
	{
		std::u16string text;
		for (size_t i = 0; i < utf8.size();)
		{
			const unsigned char c = utf8[i];
			uint32_t code = c;
			int more = 0;
			if (c >= 0xF0) { code = c & 0x07; more = 3; }
			else if (c >= 0xE0) { code = c & 0x0F; more = 2; }
			else if (c >= 0xC0) { code = c & 0x1F; more = 1; }
			i++;
			for (int k = 0; k < more && i < utf8.size(); k++, i++)
			{
				code = (code << 6) | (static_cast<unsigned char>(utf8[i]) & 0x3F);
			}
			if (code >= 0x10000)
			{
				code -= 0x10000;
				text += static_cast<char16_t>(0xD800 + (code >> 10));
				text += static_cast<char16_t>(0xDC00 + (code & 0x3FF));
			}
			else
			{
				text += static_cast<char16_t>(code);
			}
		}
		return text;
	}

	/** UTF-16 as UTF-8 for QuickJS, which keeps a string's UTF-16 indices. */
	std::string ToUTF8(const std::u16string& text)
	{
		std::string utf8;
		utf8.reserve(text.size());
		for (size_t i = 0; i < text.size(); i++)
		{
			uint32_t c = text[i];
			if (c >= 0xD800 && c < 0xDC00 && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000)
			{
				c = 0x10000 + ((c - 0xD800) << 10) + (text[++i] - 0xDC00);
			}
			if (c < 0x80)
			{
				utf8 += static_cast<char>(c);
			}
			else if (c < 0x800)
			{
				utf8 += static_cast<char>(0xC0 | (c >> 6));
				utf8 += static_cast<char>(0x80 | (c & 0x3F));
			}
			else if (c < 0x10000)
			{
				utf8 += static_cast<char>(0xE0 | (c >> 12));
				utf8 += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
				utf8 += static_cast<char>(0x80 | (c & 0x3F));
			}
			else
			{
				utf8 += static_cast<char>(0xF0 | (c >> 18));
				utf8 += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
				utf8 += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
				utf8 += static_cast<char>(0x80 | (c & 0x3F));
			}
		}
		return utf8;
	}

	bool ReadFile(const std::string& path, std::string& contents)
	{
		std::ifstream file(path.c_str(), std::ios::binary);
		if (!file)
		{
			return false;
		}
		std::stringstream stream;
		stream << file.rdbuf();
		contents = stream.str();
		return true;
	}

	/** A module name relative to the importing module's, with "." and ".." resolved. */
	std::string Resolve(const std::string& base, const std::string& name)
	{
		std::string path = name;
		if (!name.empty() && name[0] == '.')
		{
			const size_t slash = base.rfind('/');
			path = (slash == std::string::npos ? std::string() : base.substr(0, slash + 1)) + name;
		}
		std::vector<std::string> parts;
		std::stringstream stream(path);
		std::string part;
		while (std::getline(stream, part, '/'))
		{
			if (part == "..")
			{
				if (!parts.empty() && !parts.back().empty())
				{
					parts.pop_back();
				}
			}
			else if (part != "." && !(part.empty() && !parts.empty()))
			{
				parts.push_back(part);
			}
		}
		std::string resolved;
		for (size_t i = 0; i < parts.size(); i++)
		{
			resolved += (i > 0 ? "/" : "") + parts[i];
		}
		return resolved;
	}
}

/** The runtime, its context and the host object, used one call at a time. */
struct UtxScriptHost::State
{
	std::mutex mutex;
	JSRuntime* runtime = nullptr;
	JSContext* context = nullptr;
	std::string directory;
	UtxScriptLog log;
	JSValue untext = JS_UNDEFINED;
	JSValue call = JS_UNDEFINED;
	JSValue empty = JS_UNDEFINED;
	/** The last paragraph text made a string, kept for the next call. */
	std::u16string text;
	JSValue textValue = JS_UNDEFINED;
	/** The last states made frozen objects, likewise, by their JSON text. */
	std::map<UtxState, JSValue> states;
	std::chrono::steady_clock::time_point deadline;
	/** The ctx of the hook being called, for ctx.measure. */
	const UtxLineContext* current = nullptr;
	/** ctx.measure: calls the current ctx's measure. */
	JSValue measure = JS_UNDEFINED;
	/** Hooks that threw, by modifier id and hook, logged once. */
	std::set<std::string> failed;

	~State()
	{
		if (context != nullptr)
		{
			JS_FreeValue(context, textValue);
			for (const std::pair<const UtxState, JSValue>& state : states)
			{
				JS_FreeValue(context, state.second);
			}
			JS_FreeValue(context, empty);
			JS_FreeValue(context, measure);
			JS_FreeValue(context, call);
			JS_FreeValue(context, untext);
			JS_FreeContext(context);
		}
		if (runtime != nullptr)
		{
			JS_FreeRuntime(runtime);
		}
	}

	/** Starts a call: on this thread's stack, with the time limit from now. Hold the mutex. */
	void Enter(std::chrono::milliseconds limit = kHookTimeLimit)
	{
		JS_UpdateStackTop(runtime);
		deadline = std::chrono::steady_clock::now() + limit;
	}

	JSValue TextValue(const std::u16string* paragraphText)
	{
		const std::u16string none;
		const std::u16string& value = paragraphText != nullptr ? *paragraphText : none;
		if (JS_IsUndefined(textValue) || value != text)
		{
			JS_FreeValue(context, textValue);
			const std::string utf8 = ToUTF8(value);
			textValue = JS_NewStringLen(context, utf8.data(), utf8.size());
			text = value;
		}
		return JS_DupValue(context, textValue);
	}

	/** A state as a frozen object: {} if empty or not an object. */
	JSValue StateValue(const UtxState& state)
	{
		if (state.empty())
		{
			return JS_DupValue(context, empty);
		}
		std::map<UtxState, JSValue>::const_iterator found = states.find(state);
		if (found == states.end())
		{
			if (states.size() >= 64)
			{
				for (const std::pair<const UtxState, JSValue>& old : states)
				{
					JS_FreeValue(context, old.second);
				}
				states.clear();
			}
			Value function(context, JS_GetPropertyStr(context, untext, "state"));
			JSValue argument = JS_NewStringLen(context, state.data(), state.size());
			JSValue value = JS_Call(context, function.Get(), untext, 1, &argument);
			JS_FreeValue(context, argument);
			if (JS_IsException(value))
			{
				TakeException(context);
				value = JS_DupValue(context, empty);
			}
			found = states.emplace(state, value).first;
		}
		return JS_DupValue(context, found->second);
	}

	/** A hook's result as state: an object's JSON text, else empty. */
	UtxState StateOf(JSValueConst value)
	{
		if (!JS_IsObject(value))
		{
			return UtxState();
		}
		Value json(context, JS_JSONStringify(context, value, JS_UNDEFINED, JS_UNDEFINED));
		if (JS_IsException(json.Get()))
		{
			TakeException(context);
			return UtxState();
		}
		return JS_IsString(json.Get()) ? ToString(context, json.Get()) : UtxState();
	}

	/** ctx, as far as the engine has it. */
	JSValue ContextToJS(const UtxLineContext& ctx)
	{
		JSValue object = JS_NewObject(context);
		SetNumber(context, object, "lineIndex", ctx.lineIndex);
		JS_SetPropertyStr(context, object, "isLastLine", JS_NewBool(context, ctx.isLastLine));
		JS_SetPropertyStr(context, object, "span", SpanToJS(context, ctx.span));
		JS_SetPropertyStr(context, object, "text", this->TextValue(ctx.text));
		JS_SetPropertyStr(context, object, "state", this->StateValue(ctx.state));
		JS_SetPropertyStr(context, object, "lineState", this->StateValue(ctx.lineState));
		if (ctx.nextText != nullptr)
		{
			const std::string next = ToUTF8(*ctx.nextText);
			JS_SetPropertyStr(context, object, "nextText", JS_NewStringLen(context, next.data(), next.size()));
		}
		else
		{
			JS_SetPropertyStr(context, object, "nextText", JS_NULL);
		}
		JSValue frame = JS_NewObject(context);
		SetNumber(context, frame, "x", ctx.frame.x);
		SetNumber(context, frame, "y", ctx.frame.y);
		SetNumber(context, frame, "width", ctx.frame.width);
		SetNumber(context, frame, "height", ctx.frame.height);
		JS_SetPropertyStr(context, object, "frame", frame);
		JS_SetPropertyStr(context, object, "measure", JS_DupValue(context, measure));
		if (ctx.style.fontSize > 0.0)
		{
			JSValue style = JS_NewObject(context);
			SetNumber(context, style, "fontSize", ctx.style.fontSize);
			if (ctx.style.autoLeading)
			{
				JS_SetPropertyStr(context, style, "leading", JS_NewString(context, "auto"));
			}
			else
			{
				SetNumber(context, style, "leading", ctx.style.leading);
			}
			JSValue wordSpacing = JS_NewObject(context);
			SetNumber(context, wordSpacing, "min", ctx.style.wordSpacing.min);
			SetNumber(context, wordSpacing, "desired", ctx.style.wordSpacing.desired);
			SetNumber(context, wordSpacing, "max", ctx.style.wordSpacing.max);
			JS_SetPropertyStr(context, style, "wordSpacing", wordSpacing);
			JS_SetPropertyStr(context, object, "style", style);
		}
		return object;
	}

	/** Calls a modifier's hook with its line (or candidate, or lines), ctx and params. */
	JSValue Call(const std::string& id, const char* hook, JSValueConst line, const UtxLineContext& ctx, JSValueConst params)
	{
		return this->Call(id, hook, std::vector<JSValueConst>{line}, ctx, params);
	}

	/** Calls a modifier's hook with its first arguments, then ctx and params.
		@return its result, or JS_EXCEPTION after logging why. */
	JSValue Call(const std::string& id, const char* hook, const std::vector<JSValueConst>& first,
				 const UtxLineContext& ctx, JSValueConst params)
	{
		std::vector<JSValue> args = {JS_NewString(context, id.c_str()), JS_NewString(context, hook)};
		for (JSValueConst value : first)
		{
			args.push_back(JS_DupValue(context, value));
		}
		args.push_back(this->ContextToJS(ctx));
		args.push_back(JS_DupValue(context, params));
		const UtxLineContext* outer = current;
		current = &ctx;
		const JSValue result = JS_Call(context, call, untext, static_cast<int>(args.size()), args.data());
		current = outer;
		for (JSValue& arg : args)
		{
			JS_FreeValue(context, arg);
		}
		if (JS_IsException(result))
		{
			const std::string message = TakeException(context);
			if (failed.insert(id + "." + hook).second && log)
			{
				log("Modifier \"" + id + "\": " + hook + " threw " + message + " (logged once; the hook is skipped)");
			}
		}
		return result;
	}
};

namespace
{
	/** ctx.measure(text): the width of the text in the paragraph's style. */
	JSValue Measure(JSContext* context, JSValueConst thisValue, int argc, JSValueConst* argv)
	{
		const UtxScriptHost::State* state = static_cast<const UtxScriptHost::State*>(JS_GetContextOpaque(context));
		if (state == nullptr || state->current == nullptr || !state->current->measure || argc < 1)
		{
			return JS_NewFloat64(context, 0.0);
		}
		const std::u16string text = ToUTF16(ToString(context, argv[0]));
		return JS_NewFloat64(context, state->current->measure(text));
	}

	int Interrupt(JSRuntime* runtime, void* opaque)
	{
		const UtxScriptHost::State* state = static_cast<const UtxScriptHost::State*>(opaque);
		return std::chrono::steady_clock::now() > state->deadline ? 1 : 0;
	}

	char* NormalizeModule(JSContext* context, const char* base, const char* name, void* opaque)
	{
		return js_strdup(context, Resolve(base, name).c_str());
	}

	/** Loads modules from the modifier files' folder, and only from there. */
	JSModuleDef* LoadModule(JSContext* context, const char* name, void* opaque)
	{
		const UtxScriptHost::State* state = static_cast<const UtxScriptHost::State*>(opaque);
		const std::string path = name;
		std::string source;
		if (path.compare(0, state->directory.size() + 1, state->directory + "/") != 0)
		{
			JS_ThrowReferenceError(context, "module \"%s\" isn't in the modifier files' folder", name);
			return nullptr;
		}
		if (!ReadFile(path, source))
		{
			JS_ThrowReferenceError(context, "can't read module \"%s\"", name);
			return nullptr;
		}
		const JSValue compiled = JS_Eval(context, source.data(), source.size(), name,
										 JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
		if (JS_IsException(compiled))
		{
			return nullptr;
		}
		JSModuleDef* module = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(compiled));
		JS_FreeValue(context, compiled);
		return module;
	}

	/** A modifier from the files. */
	class ScriptModifier : public UtxModifier
	{
	public:
		ScriptModifier(const std::shared_ptr<UtxScriptHost::State>& state, const std::string& id,
					   JSValue params, const std::set<std::string>& hooks)
			: fState(state), fID(id), fParams(params),
			  fGlue(hooks.count("glue") > 0), fAlign(hooks.count("align") > 0), fPins(hooks.count("pins") > 0),
			  fBreakPenalty(hooks.count("breakPenalty") > 0), fLineEnd(hooks.count("lineEnd") > 0),
			  fParagraphEnd(hooks.count("paragraphEnd") > 0), fLineSpan(hooks.count("lineSpan") > 0),
			  fPlaceLine(hooks.count("placeLine") > 0), fFirstBaseline(hooks.count("firstBaseline") > 0),
			  fLineStart(hooks.count("lineStart") > 0), fStyleRuns(hooks.count("styleRuns") > 0)
		{
		}

		~ScriptModifier() override
		{
			std::lock_guard<std::mutex> lock(fState->mutex);
			JS_FreeValue(fState->context, fParams);
		}

		const char* GetID() const override { return fID.c_str(); }

		void Glue(UtxSolverLine& line, const UtxLineContext& ctx) const override
		{
			if (!fGlue)
			{
				return;
			}
			std::lock_guard<std::mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value object(context, LineToJS(context, line));
			Value result(context, fState->Call(fID, "glue", object.Get(), ctx, fParams));
			if (JS_IsException(result.Get()))
			{
				return;
			}
			// Glue changes the line's expansions in place, or replaces them.
			Value expansions(context, JS_GetPropertyStr(context, object.Get(), "expansions"));
			if (!JS_IsArray(context, expansions.Get()))
			{
				return;
			}
			std::vector<UtxExpansion> glued;
			const int count = LengthOf(context, expansions.Get());
			for (int i = 0; i < count; i++)
			{
				Value expansion(context, JS_GetPropertyUint32(context, expansions.Get(), i));
				const UtxExpansion before = i < static_cast<int>(line.expansions.size()) ? line.expansions[i] : UtxExpansion();
				glued.push_back(ExpansionOf(context, expansion.Get(), before));
			}
			line.expansions = glued;
		}

		bool Align(const UtxSolverLine& line, const UtxLineContext& ctx, double* align) const override
		{
			if (!fAlign)
			{
				return false;
			}
			std::lock_guard<std::mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value object(context, LineToJS(context, line));
			Value result(context, fState->Call(fID, "align", object.Get(), ctx, fParams));
			if (!JS_IsNumber(result.Get()))
			{
				return false;
			}
			JS_ToFloat64(context, align, result.Get());
			return std::isfinite(*align);
		}

		void Pins(const UtxSolverLine& line, const UtxLineContext& ctx, std::vector<UtxPinGroup>& groups) const override
		{
			if (!fPins)
			{
				return;
			}
			std::lock_guard<std::mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value object(context, LineToJS(context, line));
			Value result(context, fState->Call(fID, "pins", object.Get(), ctx, fParams));
			UtxPinGroup pins;
			if (JS_IsArray(context, result.Get()))
			{
				const int count = LengthOf(context, result.Get());
				for (int n = 0; n < count; n++)
				{
					Value pin(context, JS_GetPropertyUint32(context, result.Get(), n));
					UtxPin value;
					const std::string at = StringOf(context, pin.Get(), "at");
					if (at == "end")
					{
						value.at = UtxPin::kEnd;
					}
					else if (at == "expansion")
					{
						value.at = UtxPin::kExpansion;
						value.index = static_cast<int>(NumberOf(context, pin.Get(), "expansion", 0.0));
					}
					else if (at == "item")
					{
						value.at = UtxPin::kItem;
						value.index = static_cast<int>(NumberOf(context, pin.Get(), "item", 0.0));
					}
					value.x = NumberOf(context, pin.Get(), "x", 0.0);
					value.required = BoolOf(context, pin.Get(), "required");
					pins.push_back(value);
				}
			}
			// A hook that returns nothing, or throws, adds an empty group.
			groups.push_back(pins);
		}

		double BreakPenalty(const UtxBreakCandidate& candidate, const UtxLineContext& ctx) const override
		{
			if (!fBreakPenalty)
			{
				return 0.0;
			}
			std::lock_guard<std::mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value object(context, CandidateToJS(context, candidate));
			Value result(context, fState->Call(fID, "breakPenalty", object.Get(), ctx, fParams));
			double penalty = 0.0;
			if (JS_IsNumber(result.Get()))
			{
				JS_ToFloat64(context, &penalty, result.Get());
			}
			return std::isnan(penalty) ? 0.0 : penalty;
		}

		bool HasLineEnd() const override { return fLineEnd; }

		UtxState LineEnd(const UtxEvaluation& evaluation, const UtxLineContext& ctx) const override
		{
			if (!fLineEnd)
			{
				return UtxState();
			}
			std::lock_guard<std::mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value object(context, LineToJS(context, evaluation.line, &evaluation));
			Value result(context, fState->Call(fID, "lineEnd", object.Get(), ctx, fParams));
			return fState->StateOf(result.Get());
		}

		bool LineSpan(UtxSpan& span, const std::vector<UtxSolverItem>& remaining, const UtxLineContext& ctx) const override
		{
			if (!fLineSpan)
			{
				return false;
			}
			std::lock_guard<std::mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value spanValue(context, SpanToJS(context, span));
			UtxSolverLine items;
			items.items = remaining;
			Value line(context, LineToJS(context, items));
			Value itemsValue(context, JS_GetPropertyStr(context, line.Get(), "items"));
			Value result(context, fState->Call(fID, "lineSpan", std::vector<JSValueConst>{spanValue.Get(), itemsValue.Get()}, ctx, fParams));
			if (!JS_IsObject(result.Get()))
			{
				return false; // returning nothing keeps the span
			}
			span.x0 = NumberOf(context, result.Get(), "x0", span.x0);
			span.x1 = NumberOf(context, result.Get(), "x1", span.x1);
			return true;
		}

		bool FirstBaseline(double& baseline, const UtxLineContext& ctx) const override
		{
			if (!fFirstBaseline)
			{
				return false;
			}
			std::lock_guard<std::mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value proposed(context, JS_NewFloat64(context, baseline));
			Value result(context, fState->Call(fID, "firstBaseline", proposed.Get(), ctx, fParams));
			if (!JS_IsNumber(result.Get()))
			{
				return false; // returning nothing keeps it
			}
			JS_ToFloat64(context, &baseline, result.Get());
			return true;
		}

		bool LineStart(UtxLead& lead, const UtxLineContext& ctx) const override
		{
			if (!fLineStart)
			{
				return false;
			}
			std::lock_guard<std::mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value result(context, fState->Call(fID, "lineStart", std::vector<JSValueConst>(), ctx, fParams));
			if (!JS_IsObject(result.Get()))
			{
				return false;
			}
			lead.text = ToUTF16(StringOf(context, result.Get(), "text"));
			lead.space = NumberOf(context, result.Get(), "space", 0.0);
			return true;
		}

		bool HasStyleRuns() const override { return fStyleRuns; }

		bool StyleRuns(std::vector<UtxStyleRun>& runs, const UtxLineContext& ctx) const override
		{
			if (!fStyleRuns)
			{
				return false;
			}
			std::lock_guard<std::mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value given(context, JS_NewArray(context));
			for (size_t n = 0; n < runs.size(); n++)
			{
				JSValue run = JS_NewObject(context);
				SetNumber(context, run, "start", runs[n].start);
				SetNumber(context, run, "end", runs[n].end);
				SetNumber(context, run, "fontSize", runs[n].fontSize);
				if (runs[n].autoLeading)
				{
					JS_SetPropertyStr(context, run, "leading", JS_NewString(context, "auto"));
				}
				else
				{
					SetNumber(context, run, "leading", runs[n].leading);
				}
				JS_SetPropertyUint32(context, given.Get(), static_cast<uint32_t>(n), run);
			}
			Value result(context, fState->Call(fID, "styleRuns", given.Get(), ctx, fParams));
			if (!JS_IsArray(context, result.Get()))
			{
				return false; // returning nothing keeps them
			}
			// Only size and leading for now: anything else a run has is ignored.
			std::vector<UtxStyleRun> restyled;
			const int count = LengthOf(context, result.Get());
			for (int n = 0; n < count; n++)
			{
				Value object(context, JS_GetPropertyUint32(context, result.Get(), n));
				if (!JS_IsObject(object.Get()))
				{
					continue;
				}
				UtxStyleRun run;
				run.start = static_cast<int>(NumberOf(context, object.Get(), "start", 0.0));
				run.end = static_cast<int>(NumberOf(context, object.Get(), "end", 0.0));
				run.fontSize = std::max(NumberOf(context, object.Get(), "fontSize", 0.0), 0.0);
				Value leading(context, JS_GetPropertyStr(context, object.Get(), "leading"));
				if (JS_IsString(leading.Get()))
				{
					run.autoLeading = ToString(context, leading.Get()) == "auto";
				}
				else
				{
					run.leading = std::max(NumberOf(context, object.Get(), "leading", 0.0), 0.0);
				}
				restyled.push_back(run);
			}
			runs = restyled;
			return true;
		}

		bool HasPlaceLine() const override { return fPlaceLine; }

		void PlaceLine(UtxEvaluation& line, const UtxLineContext& ctx) const override
		{
			if (!fPlaceLine)
			{
				return;
			}
			std::lock_guard<std::mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value object(context, LineToJS(context, line.line, &line));
			Value result(context, fState->Call(fID, "placeLine", object.Get(), ctx, fParams));
			if (JS_IsException(result.Get()))
			{
				return;
			}
			// Only the meta is kept: positions come from the solver alone, so a
			// rebuilt line is the line that was chosen.
			Value meta(context, JS_GetPropertyStr(context, object.Get(), "meta"));
			line.meta = fState->StateOf(meta.Get());
		}

		bool HasParagraphEnd() const override { return fParagraphEnd; }

		UtxState ParagraphEnd(const std::vector<UtxEvaluation>& lines, const UtxLineContext& ctx) const override
		{
			if (!fParagraphEnd)
			{
				return UtxState();
			}
			std::lock_guard<std::mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value array(context, JS_NewArray(context));
			for (size_t n = 0; n < lines.size(); n++)
			{
				JS_SetPropertyUint32(context, array.Get(), static_cast<uint32_t>(n), LineToJS(context, lines[n].line, &lines[n]));
			}
			Value result(context, fState->Call(fID, "paragraphEnd", array.Get(), ctx, fParams));
			return fState->StateOf(result.Get());
		}

	private:
		std::shared_ptr<UtxScriptHost::State> fState;
		const std::string fID;
		const JSValue fParams;
		const bool fGlue;
		const bool fAlign;
		const bool fPins;
		const bool fBreakPenalty;
		const bool fLineEnd;
		const bool fParagraphEnd;
		const bool fLineSpan;
		const bool fPlaceLine;
		const bool fFirstBaseline;
		const bool fLineStart;
		const bool fStyleRuns;
	};
}

std::shared_ptr<UtxScriptHost> UtxScriptHost::Load(const std::string& directory, const UtxScriptLog& log, std::string& error)
{
	std::shared_ptr<State> state = std::make_shared<State>();
	state->directory = Resolve("", directory);
	state->log = log;
	state->runtime = JS_NewRuntime();
	if (state->runtime == nullptr)
	{
		error = "QuickJS has no memory";
		return nullptr;
	}
	JS_SetMemoryLimit(state->runtime, kMemoryLimit);
	JS_SetMaxStackSize(state->runtime, kStackLimit);
	JS_SetInterruptHandler(state->runtime, Interrupt, state.get());
	JS_SetModuleLoaderFunc(state->runtime, NormalizeModule, LoadModule, state.get());
	state->context = JS_NewContext(state->runtime);
	if (state->context == nullptr)
	{
		error = "QuickJS has no memory";
		return nullptr;
	}
	JSContext* context = state->context;
	JS_SetContextOpaque(context, state.get());
	state->measure = JS_NewCFunction(context, Measure, "measure", 1);

	std::lock_guard<std::mutex> lock(state->mutex);
	state->Enter(kLoadTimeLimit);
	const std::string hostName = state->directory + "/" + kHostModuleName;
	Value evaluated(context, JS_Eval(context, kHostModule, std::strlen(kHostModule), hostName.c_str(), JS_EVAL_TYPE_MODULE));
	if (JS_IsException(evaluated.Get()))
	{
		error = TakeException(context);
		return nullptr;
	}
	// A module evaluates to a promise: run its jobs, then see how it ended.
	JSContext* jobContext = nullptr;
	while (JS_ExecutePendingJob(state->runtime, &jobContext) > 0)
	{
	}
	if (JS_PromiseState(context, evaluated.Get()) == JS_PROMISE_REJECTED)
	{
		Value reason(context, JS_PromiseResult(context, evaluated.Get()));
		error = ToString(context, reason.Get());
		Value stack(context, JS_IsObject(reason.Get()) ? JS_GetPropertyStr(context, reason.Get(), "stack") : JS_UNDEFINED);
		if (JS_IsString(stack.Get()))
		{
			error += "\n" + ToString(context, stack.Get());
		}
		return nullptr;
	}
	Value global(context, JS_GetGlobalObject(context));
	state->untext = JS_GetPropertyStr(context, global.Get(), "untext");
	state->call = JS_GetPropertyStr(context, state->untext, "call");
	state->empty = JS_GetPropertyStr(context, state->untext, "empty");
	if (!JS_IsFunction(context, state->call))
	{
		error = "the host module didn't run";
		return nullptr;
	}
	return std::shared_ptr<UtxScriptHost>(new UtxScriptHost(state));
}

std::vector<std::string> UtxScriptHost::GetIDs() const
{
	std::lock_guard<std::mutex> lock(fState->mutex);
	fState->Enter();
	JSContext* context = fState->context;
	std::vector<std::string> ids;
	Value function(context, JS_GetPropertyStr(context, fState->untext, "ids"));
	Value array(context, JS_Call(context, function.Get(), fState->untext, 0, nullptr));
	if (JS_IsException(array.Get()))
	{
		TakeException(context);
		return ids;
	}
	const int count = LengthOf(context, array.Get());
	for (int n = 0; n < count; n++)
	{
		Value id(context, JS_GetPropertyUint32(context, array.Get(), n));
		ids.push_back(ToString(context, id.Get()));
	}
	return ids;
}

bool UtxScriptHost::Describe(const std::string& id, std::string& json) const
{
	std::lock_guard<std::mutex> lock(fState->mutex);
	fState->Enter();
	JSContext* context = fState->context;
	Value function(context, JS_GetPropertyStr(context, fState->untext, "describe"));
	JSValue argument = JS_NewString(context, id.c_str());
	Value result(context, JS_Call(context, function.Get(), fState->untext, 1, &argument));
	JS_FreeValue(context, argument);
	if (JS_IsException(result.Get()))
	{
		TakeException(context);
		return false;
	}
	if (!JS_IsString(result.Get()))
	{
		return false;
	}
	json = ToString(context, result.Get());
	return true;
}

std::shared_ptr<const UtxModifier> UtxScriptHost::Find(const std::string& id, const std::string& params, std::string& error) const
{
	std::lock_guard<std::mutex> lock(fState->mutex);
	fState->Enter();
	JSContext* context = fState->context;

	Value hooksFunction(context, JS_GetPropertyStr(context, fState->untext, "hooks"));
	JSValue idArgument = JS_NewString(context, id.c_str());
	Value hookNames(context, JS_Call(context, hooksFunction.Get(), fState->untext, 1, &idArgument));
	JS_FreeValue(context, idArgument);
	if (JS_IsException(hookNames.Get()))
	{
		error = TakeException(context);
		return nullptr;
	}
	if (!JS_IsArray(context, hookNames.Get()))
	{
		error = "no modifier \"" + id + "\"";
		return nullptr;
	}
	std::set<std::string> hooks;
	const int count = LengthOf(context, hookNames.Get());
	for (int n = 0; n < count; n++)
	{
		Value name(context, JS_GetPropertyUint32(context, hookNames.Get(), n));
		hooks.insert(ToString(context, name.Get()));
	}
	std::string toCome;
	for (const char* hook : kHooksToCome)
	{
		if (hooks.count(hook) > 0)
		{
			toCome += std::string(toCome.empty() ? "" : ", ") + hook;
		}
	}
	if (!toCome.empty())
	{
		error = "\"" + id + "\" uses " + toCome + ", which Untext for InDesign doesn't call yet";
		return nullptr;
	}

	Value paramsFunction(context, JS_GetPropertyStr(context, fState->untext, "params"));
	JSValue paramsArguments[] = {JS_NewString(context, id.c_str()), JS_NewStringLen(context, params.data(), params.size())};
	JSValue resolved = JS_Call(context, paramsFunction.Get(), fState->untext, 2, paramsArguments);
	JS_FreeValue(context, paramsArguments[0]);
	JS_FreeValue(context, paramsArguments[1]);
	if (JS_IsException(resolved))
	{
		error = "the params of \"" + id + "\": " + TakeException(context);
		return nullptr;
	}
	return std::make_shared<ScriptModifier>(fState, id, resolved, hooks);
}

// End, UtxScript.cpp.
