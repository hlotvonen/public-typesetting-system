//========================================================================================
//
//  The demo's modifier files, run in QuickJS.
//
//========================================================================================

#include "PtsScript.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <dirent.h>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <unordered_map>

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
		with one is left out. It calls glue, rag, align, pins, breakPenalty,
		lineEnd, lineSpan, lineStart, firstBaseline, placeLine, paragraphEnd,
		styleRuns, direction and languageSettings (wordGap, lineBreak and cjk). Not
		composerSettings, until its paragraph composer takes looseness,
		emergency stretch and demerits. */
	const char* const kHooksToCome[] = {"paragraphStart", "fitsLine", "composerSettings"};

	/** The host module, beside index.js so its import resolves there. It keeps
		the modifiers by id and calls their hooks with the modifier as this. */
	const char* const kHostModuleName = "pts-host.js";
	const char* const kHostModule = R"JS(
import modifiers from "./index.js";

// Left out here: InDesign can't set two paragraphs' lines on one row, and
// the plug-in's lines break without Unicode's line breaking rules, so have
// no Japanese kinsoku; and its paragraph composer doesn't take TeX's
// settings yet; a GREP style does what OpenType patterns does; and its runs
// don't take axis values.
const WEB_ONLY = ["run-in-paragraphs", "composer-settings", "opentype-patterns", "narrow-parentheses"];
const byId = new Map(modifiers.filter((modifier) => !WEB_ONLY.includes(modifier.id)).map((modifier) => [modifier.id, modifier]));

// Users' modifier files, after the built-in ones: each a module whose
// default export is a modifier. One with no default export is for others to
// import. One that can't load, isn't a modifier, has an id already taken or
// a hook not called yet is left out, saying why; the rest load.
const loaded = [];
const problems = [];
for (const path of globalThis.ptsUserFiles ?? []) {
  try {
    const { default: modifier } = await import(path);
    if (modifier === undefined) continue;
    if (modifier === null || typeof modifier !== "object" || typeof modifier.id !== "string" || modifier.id === "") {
      throw new TypeError("its default export isn't a modifier with an id");
    }
    if (byId.has(modifier.id)) throw new Error(`its id "${modifier.id}" is taken`);
    const toCome = (globalThis.ptsHooksToCome ?? []).filter((hook) => typeof modifier[hook] === "function");
    if (toCome.length > 0) {
      throw new Error(`"${modifier.id}" uses ${toCome.join(", ")}, which PTS for InDesign doesn't call yet`);
    }
    byId.set(modifier.id, modifier);
    loaded.push(`${modifier.id} (${path})`);
  } catch (error) {
    problems.push(`${path}: ${error}`);
  }
}

globalThis.pts = {
  empty: Object.freeze({}),
  state: (json) => Object.freeze(JSON.parse(json)),
  ids: () => [...byId.keys()],
  loaded: () => loaded,
  problems: () => problems,
  modifier: (id) => byId.get(id),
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
  // A modifier's glue on each of a line's spaces (GlueEach), with a ctx of
  // what's the same on every line.
  glueEach(modifier, spaces, ctx, params) {
    const glueCtx = { text: ctx.text, style: ctx.style, measure: ctx.measure, isLastLine: ctx.isLastLine };
    for (const space of spaces) modifier.glue(space, glueCtx, params);
  },
  // Items from their values, four each: width, isSpace, char and x
  // (ItemsToJS). Object literals of one shape are quicker made here than
  // property by property from C.
  items(buffer) {
    const values = new Float64Array(buffer);
    const items = new Array(values.length / 4);
    for (let k = 0, i = 0; i < values.length; k++, i += 4) {
      items[k] = { width: values[i], isSpace: values[i + 1] !== 0, char: values[i + 2], x: values[i + 3] };
    }
    return items;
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

	/** A property name as an atom, made once per context: names are string
		literals, kept by their address. JS_SetPropertyStr and
		JS_GetPropertyStr make one each time. Defined after the host's state. */
	JSAtom AtomOf(JSContext* context, const char* name);

	JSValue GetProperty(JSContext* context, JSValueConst object, const char* name)
	{
		return JS_GetProperty(context, object, AtomOf(context, name));
	}

	/** Sets a property of an object being made, taking the value: defined on
		it, not looked up on its prototypes, as JS_SetPropertyStr would. */
	void SetProperty(JSContext* context, JSValueConst object, const char* name, JSValue value)
	{
		JS_DefinePropertyValue(context, object, AtomOf(context, name), value, JS_PROP_C_W_E);
	}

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
			Value stack(context, GetProperty(context, exception.Get(), "stack"));
			if (JS_IsString(stack.Get()))
			{
				message += "\n" + ToString(context, stack.Get());
			}
		}
		return message;
	}

	double NumberOf(JSContext* context, JSValueConst object, const char* name, double fallback)
	{
		Value value(context, GetProperty(context, object, name));
		double number = fallback;
		if (JS_IsNumber(value.Get()))
		{
			JS_ToFloat64(context, &number, value.Get());
		}
		return number;
	}

	/** A finite number property, or NaN if it is missing or isn't one. */
	double FiniteOf(JSContext* context, JSValueConst object, const char* name)
	{
		const double number = NumberOf(context, object, name, std::numeric_limits<double>::quiet_NaN());
		return std::isfinite(number) ? number : std::numeric_limits<double>::quiet_NaN();
	}

	bool BoolOf(JSContext* context, JSValueConst object, const char* name)
	{
		Value value(context, GetProperty(context, object, name));
		return JS_ToBool(context, value.Get()) > 0;
	}

	std::string StringOf(JSContext* context, JSValueConst object, const char* name)
	{
		Value value(context, GetProperty(context, object, name));
		return JS_IsString(value.Get()) ? ToString(context, value.Get()) : std::string();
	}

	int LengthOf(JSContext* context, JSValueConst array)
	{
		return static_cast<int>(NumberOf(context, array, "length", 0.0));
	}

	void SetNumber(JSContext* context, JSValueConst object, const char* name, double number)
	{
		SetProperty(context, object, name, JS_NewFloat64(context, number));
	}

	const char* KindName(PtsExpansion::Kind kind)
	{
		switch (kind)
		{
		case PtsExpansion::kLetter: return "letter";
		case PtsExpansion::kGlyph: return "glyph";
		case PtsExpansion::kSentence: return "sentence";
		case PtsExpansion::kIndent: return "indent";
		case PtsExpansion::kKashida: return "kashida";
		case PtsExpansion::kFixed: return "fixed";
		case PtsExpansion::kFlush: return "flush";
		case PtsExpansion::kWord: return "word";
		case PtsExpansion::kCluster: return "cluster";
		case PtsExpansion::kHeadline: return "headline";
		case PtsExpansion::kMixed: return "mixed";
		case PtsExpansion::kCjk: return "cjk";
		case PtsExpansion::kAki: return "aki";
		case PtsExpansion::kSpace: break;
		}
		return "space";
	}

	PtsExpansion::Kind KindOf(const std::string& name, PtsExpansion::Kind fallback)
	{
		if (name == "space") return PtsExpansion::kSpace;
		if (name == "letter") return PtsExpansion::kLetter;
		if (name == "glyph") return PtsExpansion::kGlyph;
		if (name == "sentence") return PtsExpansion::kSentence;
		if (name == "indent") return PtsExpansion::kIndent;
		if (name == "kashida") return PtsExpansion::kKashida;
		if (name == "fixed") return PtsExpansion::kFixed;
		if (name == "flush") return PtsExpansion::kFlush;
		if (name == "word") return PtsExpansion::kWord;
		if (name == "cluster") return PtsExpansion::kCluster;
		if (name == "headline") return PtsExpansion::kHeadline;
		if (name == "mixed") return PtsExpansion::kMixed;
		if (name == "cjk") return PtsExpansion::kCjk;
		if (name == "aki") return PtsExpansion::kAki;
		return fallback;
	}

	JSValue PartsToJS(JSContext* context, const std::vector<PtsExpansionPart>& parts)
	{
		JSValue array = JS_NewArray(context);
		for (size_t n = 0; n < parts.size(); n++)
		{
			JSValue part = JS_NewObject(context);
			SetNumber(context, part, "priority", parts[n].priority);
			SetNumber(context, part, "shrink", parts[n].shrink);
			SetNumber(context, part, "stretch", parts[n].stretch);
			JS_DefinePropertyValueUint32(context, array, static_cast<uint32_t>(n), part, JS_PROP_C_W_E);
		}
		return array;
	}

	std::vector<PtsExpansionPart> PartsOf(JSContext* context, JSValueConst object, const char* name)
	{
		std::vector<PtsExpansionPart> parts;
		Value array(context, GetProperty(context, object, name));
		if (!JS_IsArray(context, array.Get()))
		{
			return parts;
		}
		const int count = LengthOf(context, array.Get());
		for (int n = 0; n < count; n++)
		{
			Value part(context, JS_GetPropertyUint32(context, array.Get(), n));
			PtsExpansionPart value;
			value.priority = NumberOf(context, part.Get(), "priority", 0.0);
			value.shrink = NumberOf(context, part.Get(), "shrink", 0.0);
			value.stretch = NumberOf(context, part.Get(), "stretch", 0.0);
			parts.push_back(value);
		}
		return parts;
	}

	/** An expansion as plan.md's Expansion. */
	JSValue ExpansionToJS(JSContext* context, const PtsExpansion& e)
	{
		JSValue object = JS_NewObject(context);
		SetNumber(context, object, "after", e.after);
		SetNumber(context, object, "count", e.count);
		SetProperty(context, object, "kind", JS_NewString(context, KindName(e.kind)));
		SetNumber(context, object, "natural", e.natural);
		SetNumber(context, object, "shrink", e.shrink);
		SetNumber(context, object, "stretch", e.stretch);
		SetNumber(context, object, "priority", e.priority);
		if (!e.more.empty())
		{
			SetProperty(context, object, "more", PartsToJS(context, e.more));
		}
		SetProperty(context, object, "overstretch", JS_NewBool(context, e.overstretch));
		if (e.gather)
		{
			SetProperty(context, object, "gather", JS_NewBool(context, true));
		}
		if (e.fill)
		{
			SetProperty(context, object, "fill", JS_NewBool(context, true));
		}
		if (e.em > 0.0)
		{
			SetNumber(context, object, "em", e.em);
		}
		if (e.limits.set)
		{
			JSValue limits = JS_NewObject(context);
			SetNumber(context, limits, "shrink", e.limits.shrink);
			SetNumber(context, limits, "stretch", e.limits.stretch);
			if (!e.limits.more.empty())
			{
				SetProperty(context, limits, "more", PartsToJS(context, e.limits.more));
			}
			SetProperty(context, object, "limits", limits);
		}
		return object;
	}

	PtsExpansion ExpansionOf(JSContext* context, JSValueConst object, const PtsExpansion& before)
	{
		PtsExpansion e;
		e.after = static_cast<int>(NumberOf(context, object, "after", before.after));
		e.count = static_cast<int>(NumberOf(context, object, "count", before.count));
		e.kind = KindOf(StringOf(context, object, "kind"), before.kind);
		e.natural = NumberOf(context, object, "natural", 0.0);
		e.shrink = NumberOf(context, object, "shrink", 0.0);
		e.stretch = NumberOf(context, object, "stretch", 0.0);
		e.priority = NumberOf(context, object, "priority", 0.0);
		e.more = PartsOf(context, object, "more");
		e.overstretch = BoolOf(context, object, "overstretch");
		e.gather = BoolOf(context, object, "gather");
		e.fill = BoolOf(context, object, "fill");
		e.ligature = before.ligature;
		e.ligatureWidth = before.ligatureWidth;
		e.fallback = before.fallback;
		e.unligate = before.ligature && BoolOf(context, object, "unligate");
		e.em = NumberOf(context, object, "em", before.em);
		e.charIndex = before.charIndex;
		e.unit = before.unit;
		Value limits(context, GetProperty(context, object, "limits"));
		if (JS_IsObject(limits.Get()))
		{
			e.limits.set = true;
			e.limits.shrink = NumberOf(context, limits.Get(), "shrink", 0.0);
			e.limits.stretch = NumberOf(context, limits.Get(), "stretch", 0.0);
			e.limits.more = PartsOf(context, limits.Get(), "more");
		}
		return e;
	}

	/** A space as glue sees it (modifiers/README.md): an expansion without
		after and count, with where it is in the text, and a letter gap's unit. */
	JSValue SpaceToJS(JSContext* context, const PtsExpansion& e)
	{
		JSValue object = ExpansionToJS(context, e);
		JS_DeleteProperty(context, object, AtomOf(context, "after"), 0);
		JS_DeleteProperty(context, object, AtomOf(context, "count"), 0);
		SetNumber(context, object, "char", e.charIndex);
		if (e.unit > 0.0)
		{
			SetNumber(context, object, "unit", e.unit);
		}
		if (e.ligature)
		{
			JSValue ligature = JS_NewObject(context);
			SetNumber(context, ligature, "width", e.ligatureWidth);
			SetProperty(context, object, "ligature", ligature);
		}
		if (e.fallback)
		{
			SetProperty(context, object, "fallback", JS_NewBool(context, true));
		}
		if (e.unligate)
		{
			SetProperty(context, object, "unligate", JS_NewBool(context, true)); // as an earlier modifier left it
		}
		return object;
	}

	JSValue SpanToJS(JSContext* context, const PtsSpan& span);

	/** A line tried as rag, align and pins see it: no items or expansions. */
	/** A light line as the hooks see it. With alignGetter, a function, and
		align not yet known, line.align is that getter's, so it's asked for
		only if read. */
	JSValue LightToJS(JSContext* context, const PtsLightLine& line, JSValueConst alignGetter = JS_UNDEFINED)
	{
		JSValue object = JS_NewObject(context);
		SetProperty(context, object, "span", SpanToJS(context, line.span));
		SetNumber(context, object, "naturalWidth", line.naturalWidth);
		SetNumber(context, object, "shrink", line.shrink);
		SetNumber(context, object, "stretch", line.stretch);
		const auto sums = [&](double natural, double stretch)
		{
			JSValue value = JS_NewObject(context);
			SetNumber(context, value, "natural", natural);
			SetNumber(context, value, "stretch", stretch);
			return value;
		};
		SetProperty(context, object, "spaces", sums(line.spaceNatural, line.spaceStretch));
		SetProperty(context, object, "soft", sums(line.softNatural, line.softStretch));
		SetNumber(context, object, "endChar", line.endChar);
		if (!line.alignKnown && JS_IsFunction(context, alignGetter))
		{
			JS_DefinePropertyGetSet(context, object, AtomOf(context, "align"), JS_DupValue(context, alignGetter), JS_UNDEFINED,
									JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE);
		}
		else
		{
			SetNumber(context, object, "align", line.align);
		}
		if (std::isfinite(line.ragZone))
		{
			SetNumber(context, object, "ragZone", line.ragZone);
		}
		if (std::isfinite(line.ragTarget))
		{
			SetNumber(context, object, "ragTarget", line.ragTarget);
		}
		SetProperty(context, object, "ragLastLine", JS_NewBool(context, line.ragLastLine));
		SetNumber(context, object, "baseline", line.baseline);
		return object;
	}

	const char* BreakKindName(PtsBreakCandidate::Kind kind)
	{
		switch (kind)
		{
		case PtsBreakCandidate::kEnd: return "end";
		case PtsBreakCandidate::kLineEnd: return "line-end";
		case PtsBreakCandidate::kInside: return "inside";
		case PtsBreakCandidate::kHyphen: return "hyphen";
		case PtsBreakCandidate::kDash: return "dash";
		case PtsBreakCandidate::kChar: return "char";
		case PtsBreakCandidate::kTab: return "tab";
		case PtsBreakCandidate::kSpace: break;
		}
		return "space";
	}

	/** A break candidate as engine.js's: { end, kind, char, penalty }. */
	JSValue CandidateToJS(JSContext* context, const PtsBreakCandidate& candidate)
	{
		JSValue object = JS_NewObject(context);
		SetNumber(context, object, "end", candidate.end);
		SetProperty(context, object, "kind", JS_NewString(context, BreakKindName(candidate.kind)));
		SetNumber(context, object, "char", candidate.charIndex);
		SetNumber(context, object, "penalty", candidate.penalty);
		return object;
	}

	JSValue SpanToJS(JSContext* context, const PtsSpan& span)
	{
		JSValue object = JS_NewObject(context);
		SetNumber(context, object, "x0", span.x0);
		SetNumber(context, object, "x1", span.x1);
		return object;
	}

	JSValue PinToJS(JSContext* context, const PtsPin& pin)
	{
		JSValue object = JS_NewObject(context);
		const char* at = pin.at == PtsPin::kEnd ? "end" : pin.at == PtsPin::kExpansion ? "expansion" :
						 pin.at == PtsPin::kItem ? "item" : pin.at == PtsPin::kSpace ? "space" :
						 pin.at == PtsPin::kLetter ? "letter" : "start";
		SetProperty(context, object, "at", JS_NewString(context, at));
		if (pin.at == PtsPin::kExpansion || pin.at == PtsPin::kItem)
		{
			SetNumber(context, object, pin.at == PtsPin::kExpansion ? "expansion" : "item", pin.index);
		}
		SetNumber(context, object, "x", pin.x);
		SetProperty(context, object, "required", JS_NewBool(context, pin.required));
		return object;
	}

	/** Each item's width, isSpace, char and x, for ItemsGetter. */
	const size_t kItemValues = 4;

	/** The host module's pts.items. Defined after the host's state. */
	JSValue MakeItemsOf(JSContext* context);

	/** Items at x 0, from the host's objects kept by char. Defined after the host's state. */
	JSValue ItemsAtZero(JSContext* context, const double* values, size_t count);

	/** Items as plan.md's: { width, isSpace, char, x }, from an ArrayBuffer
		of their values (ItemValues), made by pts.items. */
	JSValue ItemsFromBuffer(JSContext* context, JSValueConst buffer)
	{
		JSValue items = JS_Call(context, MakeItemsOf(context), JS_UNDEFINED, 1, &buffer);
		if (JS_IsException(items))
		{
			TakeException(context);
			return JS_NewArray(context);
		}
		return items;
	}

	/** @param share IN false for a placed line's, which placeLine may give baseline shifts. */
	JSValue ItemsToJS(JSContext* context, const double* values, size_t count, bool share = true)
	{
		bool atZero = share;
		for (size_t k = 0; atZero && k < count; k++)
		{
			atZero = values[k * kItemValues + 3] == 0.0;
		}
		if (atZero)
		{
			return ItemsAtZero(context, values, count);
		}
		JSValue buffer = JS_NewArrayBufferCopy(context, reinterpret_cast<const uint8_t*>(values), count * kItemValues * sizeof(double));
		JSValue items = ItemsFromBuffer(context, buffer);
		JS_FreeValue(context, buffer);
		return items;
	}

	/** The values ItemsToJS makes items of, at x 0 or the solution's. */
	std::vector<double> ItemValues(const std::vector<PtsSolverItem>& items, const PtsEvaluation* solved = nullptr)
	{
		std::vector<double> values(items.size() * kItemValues);
		for (size_t k = 0; k < items.size(); k++)
		{
			double* value = values.data() + k * kItemValues;
			value[0] = items[k].width;
			value[1] = items[k].isSpace ? 1.0 : 0.0;
			value[2] = items[k].charIndex;
			const bool placed = solved != nullptr && k < solved->solution.xs.size();
			value[3] = placed ? solved->solution.xs[k] : 0.0;
		}
		return values;
	}

	/** line.items: made when a hook first reads it, as most never do, from
		the items in the getter's data, and whether they may be shared. It is
		then an ordinary property. */
	JSValue ItemsGetter(JSContext* context, JSValueConst thisValue, int argc, JSValueConst* argv, int magic, JSValue* data)
	{
		size_t size = 0;
		const uint8_t* bytes = JS_GetArrayBuffer(context, &size, data[0]);
		const size_t count = bytes != nullptr ? size / (kItemValues * sizeof(double)) : 0;
		JSValue items = ItemsToJS(context, reinterpret_cast<const double*>(bytes), count, JS_ToBool(context, data[1]) > 0);
		if (JS_IsObject(thisValue))
		{
			SetProperty(context, thisValue, "items", JS_DupValue(context, items));
		}
		return items;
	}

	/** line.items = ...: an ordinary property from then on. */
	JSValue ItemsSetter(JSContext* context, JSValueConst thisValue, int argc, JSValueConst* argv)
	{
		if (JS_IsObject(thisValue))
		{
			SetProperty(context, thisValue, "items", JS_DupValue(context, argc > 0 ? argv[0] : JS_UNDEFINED));
		}
		return JS_UNDEFINED;
	}

	/** The setter all lines share. Defined after the host's state. */
	JSValue ItemsSetterOf(JSContext* context);

	JSValue ExpansionsToJS(JSContext* context, const std::vector<PtsExpansion>& expansions)
	{
		JSValue array = JS_NewArray(context);
		for (size_t i = 0; i < expansions.size(); i++)
		{
			JS_DefinePropertyValueUint32(context, array, static_cast<uint32_t>(i), ExpansionToJS(context, expansions[i]), JS_PROP_C_W_E);
		}
		return array;
	}

	/** Whether ctx would be made the same, but for measure. */
	bool SameContext(const PtsLineContext& a, const PtsLineContext& b)
	{
		return a.lineIndex == b.lineIndex && a.startChar == b.startChar && a.lineState == b.lineState && a.state == b.state && a.isLastLine == b.isLastLine &&
			   a.span.x0 == b.span.x0 && a.span.x1 == b.span.x1 && a.text == b.text && a.nextText == b.nextText &&
			   a.frame.x == b.frame.x && a.frame.y == b.frame.y && a.frame.width == b.frame.width &&
			   a.frame.height == b.frame.height && a.style.fontSize == b.style.fontSize && a.style.leading == b.style.leading &&
			   a.style.autoLeading == b.style.autoLeading && a.style.wordSpacing.min == b.style.wordSpacing.min &&
			   a.style.wordSpacing.desired == b.style.wordSpacing.desired && a.style.wordSpacing.max == b.style.wordSpacing.max &&
			   a.style.letterSpacing.min == b.style.letterSpacing.min &&
			   a.style.letterSpacing.desired == b.style.letterSpacing.desired &&
			   a.style.letterSpacing.max == b.style.letterSpacing.max && a.style.glyphScaling.min == b.style.glyphScaling.min &&
			   a.style.glyphScaling.desired == b.style.glyphScaling.desired && a.style.glyphScaling.max == b.style.glyphScaling.max &&
			   a.style.indents.left == b.style.indents.left && a.style.indents.right == b.style.indents.right &&
			   a.style.indents.firstLine == b.style.indents.firstLine;
	}

	/** A line as plan.md's Line, as far as the engine has it: items at x 0,
		expansions, span, natural width and align. With a solution, as lineEnd
		sees it: items at their x, the pins kept, cost, penalty and fitness.
		Its items are made only if a hook reads them (ItemsGetter). */
	JSValue LineToJS(JSContext* context, const PtsSolverLine& line, const PtsEvaluation* solved = nullptr)
	{
		JSValue object = JS_NewObject(context);
		const std::vector<double> values = ItemValues(line.items, solved);
		JSValue data[2] = {
			JS_NewArrayBufferCopy(context, reinterpret_cast<const uint8_t*>(values.data()), values.size() * sizeof(double)),
			JS_NewBool(context, solved == nullptr)};
		JSValue getter = JS_NewCFunctionData(context, ItemsGetter, 0, 0, 2, data);
		JS_FreeValue(context, data[0]);
		JS_DefinePropertyGetSet(context, object, AtomOf(context, "items"), getter, JS_DupValue(context, ItemsSetterOf(context)),
								JS_PROP_CONFIGURABLE | JS_PROP_ENUMERABLE);
		if (solved != nullptr && !solved->shifts.empty())
		{
			// The shifts an earlier placeLine gave, as engine.js's hooks share the line.
			Value items(context, GetProperty(context, object, "items"));
			for (size_t k = 0; k < solved->shifts.size(); k++)
			{
				Value item(context, JS_GetPropertyUint32(context, items.Get(), static_cast<uint32_t>(k)));
				if (solved->shifts[k] != 0.0 && JS_IsObject(item.Get()))
				{
					SetNumber(context, item.Get(), "baselineShift", solved->shifts[k]);
				}
			}
		}
		SetProperty(context, object, "expansions", ExpansionsToJS(context, line.expansions));
		SetProperty(context, object, "span", SpanToJS(context, line.span));
		SetNumber(context, object, "naturalWidth", line.naturalWidth);
		SetNumber(context, object, "align", line.align);
		if (std::isfinite(line.ragZone))
		{
			SetNumber(context, object, "ragZone", line.ragZone);
		}
		if (std::isfinite(line.ragTarget))
		{
			SetNumber(context, object, "ragTarget", line.ragTarget);
		}
		if (line.ragLastLine)
		{
			SetProperty(context, object, "ragLastLine", JS_NewBool(context, true));
		}
		SetNumber(context, object, "lead", line.lead);
		SetNumber(context, object, "baseline", line.baseline);
		JSValue pins = JS_NewArray(context);
		if (solved != nullptr)
		{
			for (size_t n = 0; n < solved->solution.kept.size(); n++)
			{
				JS_DefinePropertyValueUint32(context, pins, static_cast<uint32_t>(n), PinToJS(context, solved->solution.kept[n]), JS_PROP_C_W_E);
			}
			SetNumber(context, object, "cost", solved->solution.cost.total);
			SetNumber(context, object, "penalty", solved->penalty);
			SetNumber(context, object, "fitness", solved->solution.fitness);
		}
		SetProperty(context, object, "pins", pins);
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
		SetProperty(context, object, "meta", JS_IsUndefined(meta) ? JS_NewObject(context) : meta);
		return object;
	}

	/** Each item's baselineShift, as placeLine left them: empty if none has
		one, or no hook read the items, so none could set one. */
	std::vector<double> ShiftsOf(JSContext* context, JSValueConst line, size_t count)
	{
		JSPropertyDescriptor descriptor;
		if (JS_GetOwnProperty(context, &descriptor, line, AtomOf(context, "items")) <= 0)
		{
			return {};
		}
		const bool made = (descriptor.flags & JS_PROP_GETSET) == 0;
		JS_FreeValue(context, descriptor.getter);
		JS_FreeValue(context, descriptor.setter);
		JS_FreeValue(context, descriptor.value);
		if (!made)
		{
			return {};
		}
		Value items(context, GetProperty(context, line, "items"));
		const size_t length = std::min(count, static_cast<size_t>(std::max(0, LengthOf(context, items.Get()))));
		std::vector<double> shifts(count, 0.0);
		bool any = false;
		for (size_t k = 0; k < length; k++)
		{
			Value item(context, JS_GetPropertyUint32(context, items.Get(), static_cast<uint32_t>(k)));
			const double shift = JS_IsObject(item.Get()) ? NumberOf(context, item.Get(), "baselineShift", 0.0) : 0.0;
			if (std::isfinite(shift) && shift != 0.0)
			{
				shifts[k] = shift;
				any = true;
			}
		}
		return any ? shifts : std::vector<double>();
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
struct PtsScriptHost::State
{
	/** Recursive: a pins hook reading line.align calls the align hooks (AlignGetter). */
	std::recursive_mutex mutex;
	JSRuntime* runtime = nullptr;
	JSContext* context = nullptr;
	std::string directory;
	/** The folder of users' modifier files; empty for none. */
	std::string userDirectory;
	PtsScriptLog log;
	JSValue pts = JS_UNDEFINED;
	JSValue call = JS_UNDEFINED;
	/** pts.glueEach (GlueEach). */
	JSValue glueEach = JS_UNDEFINED;
	JSValue empty = JS_UNDEFINED;
	/** pts.items (ItemsToJS). */
	JSValue makeItems = JS_UNDEFINED;
	/** Items at x 0, those of lines not yet set, by char, with the width and
		isSpace they were made with: the same from one line tried to the next,
		so given again, as the demo's lines share their paragraph's items. */
	std::vector<JSValue> itemsAtZero;
	std::vector<std::pair<double, bool>> itemsAtZeroMadeOf;
	/** The last paragraph text made a string, kept for the next call. */
	std::u16string text;
	JSValue textValue = JS_UNDEFINED;
	/** The last states made frozen objects, likewise, by their JSON text. */
	std::map<PtsState, JSValue> states;
	std::chrono::steady_clock::time_point deadline;
	/** The ctx of the hook being called, for ctx.measure. */
	const PtsLineContext* current = nullptr;
	/** ctx.measure: calls the current ctx's measure. */
	JSValue measure = JS_UNDEFINED;
	/** The light line of the pins hook being called, and the getter of its
		align, which asks for it when read (PtsLightLine::GetAlign). */
	const PtsLightLine* alignLine = nullptr;
	JSValue alignGetter = JS_UNDEFINED;
	/** Hooks that threw, by modifier id and hook, logged once. */
	std::set<std::string> failed;
	/** Property names as atoms, by their string literal's address (AtomOf). */
	std::unordered_map<const char*, JSAtom> atoms;
	/** line.items's setter, which every line shares (ItemsSetter). */
	JSValue itemsSetter = JS_UNDEFINED;
	/** The last next paragraph's text made a string, kept as text is. */
	std::u16string nextText;
	JSValue nextTextValue = JS_UNDEFINED;
	/** The ctx last made for a line's hooks (CtxValue): given again to
		every hook while what it shows is the same, as the demo gives one
		ctx to every line tried from a line's start. */
	JSValue evaluationCtx = JS_UNDEFINED;
	/** What evaluationCtx was made from, without its measure, and its texts' contents. */
	PtsLineContext ctxShown;
	std::u16string ctxText;
	std::u16string ctxNextText;
	/** The items last given to lineSpan, and those made of them: later lines'
		are the end of them, given as a slice, as the demo's are. */
	std::vector<PtsSolverItem> spanItems;
	JSValue spanItemsValue = JS_UNDEFINED;

	~State()
	{
		if (context != nullptr)
		{
			JS_FreeValue(context, evaluationCtx);
			JS_FreeValue(context, spanItemsValue);
			JS_FreeValue(context, nextTextValue);
			JS_FreeValue(context, itemsSetter);
			JS_FreeValue(context, textValue);
			for (const std::pair<const PtsState, JSValue>& state : states)
			{
				JS_FreeValue(context, state.second);
			}
			JS_FreeValue(context, empty);
			JS_FreeValue(context, makeItems);
			for (JSValue item : itemsAtZero)
			{
				JS_FreeValue(context, item);
			}
			JS_FreeValue(context, measure);
			JS_FreeValue(context, alignGetter);
			JS_FreeValue(context, call);
			JS_FreeValue(context, glueEach);
			JS_FreeValue(context, pts);
			for (const std::pair<const char* const, JSAtom>& atom : atoms)
			{
				JS_FreeAtom(context, atom.second);
			}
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

	JSValue NextTextValue(const std::u16string* next)
	{
		if (next == nullptr)
		{
			return JS_NULL;
		}
		if (JS_IsUndefined(nextTextValue) || *next != nextText)
		{
			JS_FreeValue(context, nextTextValue);
			const std::string utf8 = ToUTF8(*next);
			nextTextValue = JS_NewStringLen(context, utf8.data(), utf8.size());
			nextText = *next;
		}
		return JS_DupValue(context, nextTextValue);
	}

	/** The items left in the paragraph, for lineSpan: a slice of those made
		for an earlier line if they end them, as the demo slices its
		paragraph's items, else made. */
	JSValue RemainingValue(const std::vector<PtsSolverItem>& remaining)
	{
		const size_t count = remaining.size();
		bool ends = JS_IsArray(context, spanItemsValue) && count <= spanItems.size();
		const size_t from = ends ? spanItems.size() - count : 0;
		for (size_t k = 0; ends && k < count; k++)
		{
			const PtsSolverItem& a = remaining[k];
			const PtsSolverItem& b = spanItems[from + k];
			ends = a.width == b.width && a.isSpace == b.isSpace && a.charIndex == b.charIndex;
		}
		if (!ends)
		{
			JS_FreeValue(context, spanItemsValue);
			const std::vector<double> values = ItemValues(remaining);
			spanItemsValue = ItemsToJS(context, values.data(), count);
			spanItems = remaining;
			return JS_DupValue(context, spanItemsValue);
		}
		if (from == 0)
		{
			return JS_DupValue(context, spanItemsValue);
		}
		Value slice(context, GetProperty(context, spanItemsValue, "slice"));
		JSValue start = JS_NewFloat64(context, static_cast<double>(from));
		JSValue sliced = JS_Call(context, slice.Get(), spanItemsValue, 1, &start);
		JS_FreeValue(context, start);
		return sliced;
	}

	/** ctx for a line's hook: the one made before while it shows the same,
		so the lines tried from a start share one, as in the demo; a hook
		outside an evaluation gets its own. The texts by their contents: a
		paragraph's text may be where an earlier one's was. */
	JSValue CtxValue(const PtsLineContext& ctx)
	{
		if (ctx.evaluation == 0)
		{
			return this->ContextToJS(ctx);
		}
		const std::u16string none;
		const std::u16string& text = ctx.text != nullptr ? *ctx.text : none;
		const std::u16string& nextText = ctx.nextText != nullptr ? *ctx.nextText : none;
		// By memcmp: the paragraph's text is compared for every hook called.
		const auto same = [](const std::u16string& a, const std::u16string& b)
		{
			return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(char16_t)) == 0;
		};
		if (!JS_IsObject(evaluationCtx) || !SameContext(ctx, ctxShown) || ctx.style.rtl != ctxShown.style.rtl ||
			(ctx.nextText == nullptr) != (ctxShown.nextText == nullptr) || !same(text, ctxText) || !same(nextText, ctxNextText))
		{
			JS_FreeValue(context, evaluationCtx);
			evaluationCtx = this->ContextToJS(ctx);
			ctxText = text;
			ctxNextText = nextText;
			ctxShown = ctx;
			// Not its measure, which holds the paragraph's first run, and with it
			// InDesign objects: the host outlives InDesign's, and releasing them
			// as it is destroyed, when InDesign quits, crashed it.
			ctxShown.measure = nullptr;
		}
		return JS_DupValue(context, evaluationCtx);
	}

	/** A state as a frozen object: {} if empty or not an object. */
	JSValue StateValue(const PtsState& state)
	{
		if (state.empty())
		{
			return JS_DupValue(context, empty);
		}
		std::map<PtsState, JSValue>::const_iterator found = states.find(state);
		if (found == states.end())
		{
			if (states.size() >= 64)
			{
				for (const std::pair<const PtsState, JSValue>& old : states)
				{
					JS_FreeValue(context, old.second);
				}
				states.clear();
			}
			Value function(context, GetProperty(context, pts, "state"));
			JSValue argument = JS_NewStringLen(context, state.data(), state.size());
			JSValue value = JS_Call(context, function.Get(), pts, 1, &argument);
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
	PtsState StateOf(JSValueConst value)
	{
		if (!JS_IsObject(value))
		{
			return PtsState();
		}
		Value json(context, JS_JSONStringify(context, value, JS_UNDEFINED, JS_UNDEFINED));
		if (JS_IsException(json.Get()))
		{
			TakeException(context);
			return PtsState();
		}
		return JS_IsString(json.Get()) ? ToString(context, json.Get()) : PtsState();
	}

	/** ctx, as far as the engine has it. */
	JSValue ContextToJS(const PtsLineContext& ctx)
	{
		JSValue object = JS_NewObject(context);
		SetNumber(context, object, "lineIndex", ctx.lineIndex);
		SetNumber(context, object, "startChar", ctx.startChar);
		SetProperty(context, object, "isLastLine", JS_NewBool(context, ctx.isLastLine));
		SetProperty(context, object, "span", SpanToJS(context, ctx.span));
		SetProperty(context, object, "text", this->TextValue(ctx.text));
		SetProperty(context, object, "state", this->StateValue(ctx.state));
		SetProperty(context, object, "lineState", this->StateValue(ctx.lineState));
		SetProperty(context, object, "nextText", this->NextTextValue(ctx.nextText));
		JSValue frame = JS_NewObject(context);
		SetNumber(context, frame, "x", ctx.frame.x);
		SetNumber(context, frame, "y", ctx.frame.y);
		SetNumber(context, frame, "width", ctx.frame.width);
		SetNumber(context, frame, "height", ctx.frame.height);
		SetProperty(context, object, "frame", frame);
		SetProperty(context, object, "measure", JS_DupValue(context, measure));
		// The direction always, the rest only when known.
		JSValue style = JS_NewObject(context);
		SetProperty(context, style, "direction", JS_NewString(context, ctx.style.rtl ? "rtl" : "ltr"));
		if (ctx.style.fontSize > 0.0)
		{
			SetNumber(context, style, "fontSize", ctx.style.fontSize);
			if (ctx.style.autoLeading)
			{
				SetProperty(context, style, "leading", JS_NewString(context, "auto"));
			}
			else
			{
				SetNumber(context, style, "leading", ctx.style.leading);
			}
			JSValue wordSpacing = JS_NewObject(context);
			SetNumber(context, wordSpacing, "min", ctx.style.wordSpacing.min);
			SetNumber(context, wordSpacing, "desired", ctx.style.wordSpacing.desired);
			SetNumber(context, wordSpacing, "max", ctx.style.wordSpacing.max);
			SetProperty(context, style, "wordSpacing", wordSpacing);
			JSValue letterSpacing = JS_NewObject(context);
			SetNumber(context, letterSpacing, "min", ctx.style.letterSpacing.min);
			SetNumber(context, letterSpacing, "desired", ctx.style.letterSpacing.desired);
			SetNumber(context, letterSpacing, "max", ctx.style.letterSpacing.max);
			SetProperty(context, style, "letterSpacing", letterSpacing);
			JSValue glyphScaling = JS_NewObject(context);
			SetNumber(context, glyphScaling, "min", ctx.style.glyphScaling.min);
			SetNumber(context, glyphScaling, "desired", ctx.style.glyphScaling.desired);
			SetNumber(context, glyphScaling, "max", ctx.style.glyphScaling.max);
			SetProperty(context, style, "glyphScaling", glyphScaling);
			JSValue indents = JS_NewObject(context);
			SetNumber(context, indents, "left", ctx.style.indents.left);
			SetNumber(context, indents, "right", ctx.style.indents.right);
			SetNumber(context, indents, "firstLine", ctx.style.indents.firstLine);
			SetProperty(context, style, "indents", indents);
		}
		SetProperty(context, object, "style", style);
		return object;
	}

	/** Calls a modifier's hook with its line (or candidate, or lines), ctx and params. */
	JSValue Call(JSValueConst modifier, const std::string& id, const char* hook, JSValueConst line, const PtsLineContext& ctx,
				 JSValueConst params)
	{
		return this->Call(modifier, id, hook, std::vector<JSValueConst>{line}, ctx, params);
	}

	/** Calls a modifier's hook, with the modifier as this, with its first
		arguments, then ctx and params. The hook is a string literal.
		@return its result, or JS_EXCEPTION after logging why. */
	JSValue Call(JSValueConst modifier, const std::string& id, const char* hook, const std::vector<JSValueConst>& first,
				 const PtsLineContext& ctx, JSValueConst params)
	{
		std::vector<JSValue> args;
		for (JSValueConst value : first)
		{
			args.push_back(JS_DupValue(context, value));
		}
		args.push_back(this->CtxValue(ctx));
		args.push_back(JS_DupValue(context, params));
		const PtsLineContext* outer = current;
		current = &ctx;
		Value function(context, GetProperty(context, modifier, hook));
		JSValue result;
		if (std::strcmp(hook, "glue") == 0)
		{
			// Each of a line's spaces: pts.glueEach(modifier, spaces, ctx, params).
			args.insert(args.begin(), JS_DupValue(context, modifier));
			result = JS_Call(context, glueEach, pts, static_cast<int>(args.size()), args.data());
		}
		else
		{
			result = JS_Call(context, function.Get(), modifier, static_cast<int>(args.size()), args.data());
		}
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
	JSAtom AtomOf(JSContext* context, const char* name)
	{
		PtsScriptHost::State* state = static_cast<PtsScriptHost::State*>(JS_GetContextOpaque(context));
		std::unordered_map<const char*, JSAtom>::const_iterator found = state->atoms.find(name);
		if (found == state->atoms.end())
		{
			found = state->atoms.emplace(name, JS_NewAtom(context, name)).first;
		}
		return found->second;
	}

	JSValue MakeItemsOf(JSContext* context)
	{
		return static_cast<PtsScriptHost::State*>(JS_GetContextOpaque(context))->makeItems;
	}

	JSValue ItemsAtZero(JSContext* context, const double* values, size_t count)
	{
		PtsScriptHost::State* state = static_cast<PtsScriptHost::State*>(JS_GetContextOpaque(context));
		JSValue items = JS_NewArray(context);
		for (size_t k = 0; k < count; k++)
		{
			const double* value = values + k * kItemValues;
			const double width = value[0];
			const bool isSpace = value[1] != 0.0;
			const int charIndex = static_cast<int>(value[2]);
			JSValue item = JS_UNDEFINED;
			if (charIndex >= 0 && charIndex < (1 << 20))
			{
				const size_t c = static_cast<size_t>(charIndex);
				if (c >= state->itemsAtZero.size())
				{
					state->itemsAtZero.resize(c + 1, JS_UNDEFINED);
					state->itemsAtZeroMadeOf.resize(c + 1);
				}
				if (JS_IsUndefined(state->itemsAtZero[c]) || state->itemsAtZeroMadeOf[c] != std::make_pair(width, isSpace))
				{
					JS_FreeValue(context, state->itemsAtZero[c]);
					JSValue made = JS_NewObject(context);
					SetNumber(context, made, "width", width);
					SetProperty(context, made, "isSpace", JS_NewBool(context, isSpace));
					SetNumber(context, made, "char", charIndex);
					SetNumber(context, made, "x", 0.0);
					state->itemsAtZero[c] = made;
					state->itemsAtZeroMadeOf[c] = std::make_pair(width, isSpace);
				}
				item = JS_DupValue(context, state->itemsAtZero[c]);
			}
			else
			{
				item = JS_NewObject(context); // a hyphen or a lead's, not kept
				SetNumber(context, item, "width", width);
				SetProperty(context, item, "isSpace", JS_NewBool(context, isSpace));
				SetNumber(context, item, "char", charIndex);
				SetNumber(context, item, "x", 0.0);
			}
			JS_DefinePropertyValueUint32(context, items, static_cast<uint32_t>(k), item, JS_PROP_C_W_E);
		}
		return items;
	}

	JSValue ItemsSetterOf(JSContext* context)
	{
		PtsScriptHost::State* state = static_cast<PtsScriptHost::State*>(JS_GetContextOpaque(context));
		if (JS_IsUndefined(state->itemsSetter))
		{
			state->itemsSetter = JS_NewCFunction(context, ItemsSetter, "items", 1);
		}
		return state->itemsSetter;
	}

	/** line.align in a pins hook: the stack's Align, asked for the first
		time it's read; 0 once the hook has returned. */
	JSValue AlignGetter(JSContext* context, JSValueConst thisValue, int argc, JSValueConst* argv)
	{
		const PtsScriptHost::State* state = static_cast<const PtsScriptHost::State*>(JS_GetContextOpaque(context));
		const PtsLightLine* line = state != nullptr ? state->alignLine : nullptr;
		return JS_NewFloat64(context, line != nullptr ? line->GetAlign() : 0.0);
	}

	/** ctx.measure(text): the width of the text in the paragraph's style. */
	JSValue Measure(JSContext* context, JSValueConst thisValue, int argc, JSValueConst* argv)
	{
		const PtsScriptHost::State* state = static_cast<const PtsScriptHost::State*>(JS_GetContextOpaque(context));
		if (state == nullptr || state->current == nullptr || !state->current->measure || argc < 1)
		{
			return JS_NewFloat64(context, 0.0);
		}
		const std::u16string text = ToUTF16(ToString(context, argv[0]));
		return JS_NewFloat64(context, state->current->measure(text));
	}

	int Interrupt(JSRuntime* runtime, void* opaque)
	{
		const PtsScriptHost::State* state = static_cast<const PtsScriptHost::State*>(opaque);
		return std::chrono::steady_clock::now() > state->deadline ? 1 : 0;
	}

	/** The .js files in a folder, by name, as absolute paths; none if it is empty or missing. */
	std::vector<std::string> UserFiles(const std::string& directory)
	{
		std::vector<std::string> files;
		DIR* folder = directory.empty() ? nullptr : ::opendir(directory.c_str());
		if (folder == nullptr)
		{
			return files;
		}
		for (const dirent* entry = ::readdir(folder); entry != nullptr; entry = ::readdir(folder))
		{
			const std::string name = entry->d_name;
			if (name.size() > 3 && name[0] != '.' && name.compare(name.size() - 3, 3, ".js") == 0)
			{
				files.push_back(directory + "/" + name);
			}
		}
		::closedir(folder);
		std::sort(files.begin(), files.end());
		return files;
	}

	/** The prefix that names the built-in modules from users' files, as
		"public-typesetting-system/util.js". */
	const std::string kBuiltInPrefix = "public-typesetting-system/";

	char* NormalizeModule(JSContext* context, const char* base, const char* name, void* opaque)
	{
		const PtsScriptHost::State* state = static_cast<const PtsScriptHost::State*>(opaque);
		const std::string module = name;
		if (module.compare(0, kBuiltInPrefix.size(), kBuiltInPrefix) == 0)
		{
			return js_strdup(context, Resolve("", state->directory + "/" + module.substr(kBuiltInPrefix.size())).c_str());
		}
		return js_strdup(context, Resolve(base, name).c_str());
	}

	bool IsIn(const std::string& path, const std::string& directory)
	{
		return !directory.empty() && path.compare(0, directory.size() + 1, directory + "/") == 0;
	}

	/** Loads modules from the modifier files' folder and the users' folder, and only from there. */
	JSModuleDef* LoadModule(JSContext* context, const char* name, void* opaque)
	{
		const PtsScriptHost::State* state = static_cast<const PtsScriptHost::State*>(opaque);
		const std::string path = name;
		std::string source;
		if (!IsIn(path, state->directory) && !IsIn(path, state->userDirectory))
		{
			JS_ThrowReferenceError(context, "module \"%s\" isn't in the modifier files' folders", name);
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
	class ScriptModifier : public PtsModifier
	{
	public:
		ScriptModifier(const std::shared_ptr<PtsScriptHost::State>& state, const std::string& id, JSValue object,
					   JSValue params, const std::set<std::string>& hooks)
			: fState(state), fID(id), fObject(object), fParams(params),
			  fGlue(hooks.count("glue") > 0), fRag(hooks.count("rag") > 0), fAlign(hooks.count("align") > 0), fPins(hooks.count("pins") > 0),
			  fBreakPenalty(hooks.count("breakPenalty") > 0), fLineEnd(hooks.count("lineEnd") > 0),
			  fParagraphEnd(hooks.count("paragraphEnd") > 0), fLineSpan(hooks.count("lineSpan") > 0),
			  fPlaceLine(hooks.count("placeLine") > 0), fFirstBaseline(hooks.count("firstBaseline") > 0),
			  fLineStart(hooks.count("lineStart") > 0), fStyleRuns(hooks.count("styleRuns") > 0),
			  fDirection(hooks.count("direction") > 0), fLanguageSettings(hooks.count("languageSettings") > 0)
		{
		}

		~ScriptModifier() override
		{
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			JS_FreeValue(fState->context, fParams);
			JS_FreeValue(fState->context, fObject);
		}

		const char* GetID() const override { return fID.c_str(); }

		void Glue(PtsExpansion& space, const PtsLineContext& ctx) const override
		{
			std::vector<PtsExpansion> one = {space};
			this->GlueEach(one, ctx);
			space = one[0];
		}

		/** One call into the script for all of a line's spaces (pts.glueEach). */
		void GlueEach(std::vector<PtsExpansion>& spaces, const PtsLineContext& ctx) const override
		{
			if (!fGlue || spaces.empty())
			{
				return;
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value array(context, JS_NewArray(context));
			for (size_t n = 0; n < spaces.size(); n++)
			{
				JS_DefinePropertyValueUint32(context, array.Get(), static_cast<uint32_t>(n), SpaceToJS(context, spaces[n]), JS_PROP_C_W_E);
			}
			Value result(context, fState->Call(fObject, fID, "glue", array.Get(), ctx, fParams));
			if (JS_IsException(result.Get()))
			{
				return;
			}
			// Glue changes each space in place.
			for (size_t n = 0; n < spaces.size(); n++)
			{
				Value space(context, JS_GetPropertyUint32(context, array.Get(), static_cast<uint32_t>(n)));
				if (JS_IsObject(space.Get()))
				{
					spaces[n] = ExpansionOf(context, space.Get(), spaces[n]);
				}
			}
		}

		bool Rag(const PtsLightLine& line, const PtsLineContext& ctx, PtsRag& rag) const override
		{
			if (!fRag)
			{
				return false;
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value object(context, LightToJS(context, line));
			Value result(context, fState->Call(fObject, fID, "rag", object.Get(), ctx, fParams));
			if (!JS_IsObject(result.Get()))
			{
				return false;
			}
			rag.zone = FiniteOf(context, result.Get(), "zone");
			rag.target = FiniteOf(context, result.Get(), "target");
			Value lastLine(context, GetProperty(context, result.Get(), "lastLine"));
			if (!JS_IsUndefined(lastLine.Get()))
			{
				rag.lastLine = JS_ToBool(context, lastLine.Get()) ? 1 : 0;
			}
			return true;
		}

		bool Align(const PtsLightLine& line, const PtsLineContext& ctx, double* align) const override
		{
			if (!fAlign)
			{
				return false;
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value object(context, LightToJS(context, line));
			Value result(context, fState->Call(fObject, fID, "align", object.Get(), ctx, fParams));
			if (!JS_IsNumber(result.Get()))
			{
				return false;
			}
			JS_ToFloat64(context, align, result.Get());
			return std::isfinite(*align);
		}

		void Pins(const PtsLightLine& line, const PtsLineContext& ctx, std::vector<PtsPinGroup>& groups) const override
		{
			if (!fPins)
			{
				return;
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value object(context, LightToJS(context, line, fState->alignGetter));
			const PtsLightLine* outer = fState->alignLine;
			fState->alignLine = &line;
			Value result(context, fState->Call(fObject, fID, "pins", object.Get(), ctx, fParams));
			fState->alignLine = outer;
			// Its pins are one group, but for those marked alone: each of those
			// is its own group, after it.
			PtsPinGroup pins;
			std::vector<PtsPinGroup> alone;
			if (JS_IsArray(context, result.Get()))
			{
				const int count = LengthOf(context, result.Get());
				for (int n = 0; n < count; n++)
				{
					Value pin(context, JS_GetPropertyUint32(context, result.Get(), n));
					PtsPin value;
					const std::string at = StringOf(context, pin.Get(), "at");
					if (at == "end")
					{
						value.at = PtsPin::kEnd;
					}
					else if (at == "expansion")
					{
						value.at = PtsPin::kExpansion;
						value.index = static_cast<int>(NumberOf(context, pin.Get(), "expansion", 0.0));
					}
					else if (at == "item")
					{
						value.at = PtsPin::kItem;
						value.index = static_cast<int>(NumberOf(context, pin.Get(), "item", 0.0));
					}
					else if (at == "space" || at == "letter")
					{
						// An anchor, which the engine turns into a pin (PtsEvaluateLine).
						value.at = at == "space" ? PtsPin::kSpace : PtsPin::kLetter;
						value.near = NumberOf(context, pin.Get(), "near", 0.0);
						const std::u16string letter = ToUTF16(StringOf(context, pin.Get(), "letter"));
						value.letter = 0;
						if (!letter.empty())
						{
							value.letter = letter[0];
							if (letter.size() > 1 && letter[0] >= 0xD800 && letter[0] < 0xDC00 && letter[1] >= 0xDC00 && letter[1] < 0xE000)
							{
								value.letter = 0x10000 + ((static_cast<char32_t>(letter[0]) - 0xD800) << 10) + (letter[1] - 0xDC00);
							}
						}
						value.matchCase = BoolOf(context, pin.Get(), "matchCase");
					}
					value.x = NumberOf(context, pin.Get(), "x", 0.0);
					value.required = BoolOf(context, pin.Get(), "required");
					value.dropCost = FiniteOf(context, pin.Get(), "dropCost");
					value.limit = FiniteOf(context, pin.Get(), "limit");
					if (BoolOf(context, pin.Get(), "alone"))
					{
						alone.push_back({ value });
					}
					else
					{
						pins.push_back(value);
					}
				}
			}
			// A hook that returns nothing, or throws, adds an empty group.
			groups.push_back(pins);
			groups.insert(groups.end(), alone.begin(), alone.end());
		}

		double BreakPenalty(const PtsBreakCandidate& candidate, const PtsLineContext& ctx) const override
		{
			if (!fBreakPenalty)
			{
				return 0.0;
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value object(context, CandidateToJS(context, candidate));
			Value result(context, fState->Call(fObject, fID, "breakPenalty", object.Get(), ctx, fParams));
			double penalty = 0.0;
			if (JS_IsNumber(result.Get()))
			{
				JS_ToFloat64(context, &penalty, result.Get());
			}
			return std::isnan(penalty) ? 0.0 : penalty;
		}

		bool HasLineEnd() const override { return fLineEnd; }

		PtsState LineEnd(const PtsEvaluation& evaluation, const PtsLineContext& ctx) const override
		{
			if (!fLineEnd)
			{
				return PtsState();
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value object(context, LineToJS(context, evaluation.line, &evaluation));
			Value result(context, fState->Call(fObject, fID, "lineEnd", object.Get(), ctx, fParams));
			return fState->StateOf(result.Get());
		}

		bool LineSpan(PtsSpan& span, const std::vector<PtsSolverItem>& remaining, const PtsLineContext& ctx) const override
		{
			if (!fLineSpan)
			{
				return false;
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value spanValue(context, SpanToJS(context, span));
			Value itemsValue(context, fState->RemainingValue(remaining));
			Value result(context, fState->Call(fObject, fID, "lineSpan", std::vector<JSValueConst>{spanValue.Get(), itemsValue.Get()}, ctx, fParams));
			if (!JS_IsObject(result.Get()))
			{
				return false; // returning nothing keeps the span
			}
			span.x0 = NumberOf(context, result.Get(), "x0", span.x0);
			span.x1 = NumberOf(context, result.Get(), "x1", span.x1);
			return true;
		}

		bool FirstBaseline(double& baseline, const PtsLineContext& ctx) const override
		{
			if (!fFirstBaseline)
			{
				return false;
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value proposed(context, JS_NewFloat64(context, baseline));
			Value result(context, fState->Call(fObject, fID, "firstBaseline", proposed.Get(), ctx, fParams));
			if (!JS_IsNumber(result.Get()))
			{
				return false; // returning nothing keeps it
			}
			JS_ToFloat64(context, &baseline, result.Get());
			return true;
		}

		bool Direction(PtsParagraphDirection& direction, const PtsLineContext& ctx) const override
		{
			if (!fDirection)
			{
				return false;
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value result(context, fState->Call(fObject, fID, "direction", std::vector<JSValueConst>(), ctx, fParams));
			if (!JS_IsString(result.Get()))
			{
				return false; // returning nothing leaves it to the style
			}
			const std::string value = ToString(context, result.Get());
			if (value == "ltr" || value == "rtl" || value == "auto")
			{
				direction = value == "ltr" ? kPtsParagraphLeftToRight : value == "rtl" ? kPtsParagraphRightToLeft : kPtsParagraphAuto;
				return true;
			}
			return false;
		}

		bool LanguageSettings(PtsLanguageSettings& settings, const PtsLineContext& ctx) const override
		{
			if (!fLanguageSettings)
			{
				return false;
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value result(context, fState->Call(fObject, fID, "languageSettings", std::vector<JSValueConst>(), ctx, fParams));
			if (!JS_IsObject(result.Get()))
			{
				return false;
			}
			const auto flag = [context](JSValueConst object, const char* name)
			{
				Value value(context, GetProperty(context, object, name));
				return JS_IsBool(value.Get()) ? (JS_ToBool(context, value.Get()) > 0 ? 1 : 0) : -1;
			};
			const auto text = [context](JSValueConst object, const char* name)
			{
				Value value(context, GetProperty(context, object, name));
				return JS_IsString(value.Get()) ? ToString(context, value.Get()) : std::string();
			};
			bool any = false;
			Value wordGap(context, GetProperty(context, result.Get(), "wordGap"));
			if (JS_IsObject(wordGap.Get()))
			{
				settings.wordGapMax = FiniteOf(context, wordGap.Get(), "max");
				settings.wordGapDistribute = flag(wordGap.Get(), "distribute");
				any = true;
			}
			settings.lineBreak = text(result.Get(), "lineBreak");
			any = any || !settings.lineBreak.empty();
			Value cjk(context, GetProperty(context, result.Get(), "cjk"));
			if (JS_IsObject(cjk.Get()))
			{
				settings.autospace = flag(cjk.Get(), "autospace");
				settings.cjkMax = FiniteOf(context, cjk.Get(), "max");
				const std::string head = text(cjk.Get(), "lineHead");
				settings.lineHead = head == "solid" ? PtsCjk::kHeadSolid : head == "half" ? PtsCjk::kHeadHalf
					: head == "first-half" ? PtsCjk::kHeadFirstHalf : -1;
				const std::string end = text(cjk.Get(), "lineEnd");
				settings.jis = end == "jis" ? 1 : end == "jlreq" ? 0 : -1;
				settings.hang = flag(cjk.Get(), "hang");
				const std::string adjust = text(cjk.Get(), "adjust");
				settings.pushIn = adjust == "push-in-first" ? 1 : adjust == "cost" ? 0 : -1;
				any = true;
			}
			return any;
		}

		bool LineStart(PtsLead& lead, const PtsLineContext& ctx) const override
		{
			if (!fLineStart)
			{
				return false;
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value result(context, fState->Call(fObject, fID, "lineStart", std::vector<JSValueConst>(), ctx, fParams));
			if (!JS_IsObject(result.Get()))
			{
				return false;
			}
			lead.text = ToUTF16(StringOf(context, result.Get(), "text"));
			lead.space = NumberOf(context, result.Get(), "space", 0.0);
			return true;
		}

		bool HasStyleRuns() const override { return fStyleRuns; }

		bool StyleRuns(std::vector<PtsStyleRun>& runs, const PtsLineContext& ctx) const override
		{
			if (!fStyleRuns)
			{
				return false;
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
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
					SetProperty(context, run, "leading", JS_NewString(context, "auto"));
				}
				else
				{
					SetNumber(context, run, "leading", runs[n].leading);
				}
				if (runs[n].noBreak)
				{
					SetProperty(context, run, "noBreak", JS_NewBool(context, true));
				}
				JS_SetPropertyUint32(context, given.Get(), static_cast<uint32_t>(n), run);
			}
			Value result(context, fState->Call(fObject, fID, "styleRuns", given.Get(), ctx, fParams));
			if (!JS_IsArray(context, result.Get()))
			{
				return false; // returning nothing keeps them
			}
			// Size, leading and No Break: anything else a run has is ignored.
			std::vector<PtsStyleRun> restyled;
			const int count = LengthOf(context, result.Get());
			for (int n = 0; n < count; n++)
			{
				Value object(context, JS_GetPropertyUint32(context, result.Get(), n));
				if (!JS_IsObject(object.Get()))
				{
					continue;
				}
				PtsStyleRun run;
				run.start = static_cast<int>(NumberOf(context, object.Get(), "start", 0.0));
				run.end = static_cast<int>(NumberOf(context, object.Get(), "end", 0.0));
				run.fontSize = std::max(NumberOf(context, object.Get(), "fontSize", 0.0), 0.0);
				Value leading(context, GetProperty(context, object.Get(), "leading"));
				if (JS_IsString(leading.Get()))
				{
					run.autoLeading = ToString(context, leading.Get()) == "auto";
				}
				else
				{
					run.leading = std::max(NumberOf(context, object.Get(), "leading", 0.0), 0.0);
				}
				run.noBreak = BoolOf(context, object.Get(), "noBreak");
				restyled.push_back(run);
			}
			runs = restyled;
			return true;
		}

		bool HasPlaceLine() const override { return fPlaceLine; }

		void PlaceLine(PtsEvaluation& line, const PtsLineContext& ctx) const override
		{
			if (!fPlaceLine)
			{
				return;
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value object(context, LineToJS(context, line.line, &line));
			Value result(context, fState->Call(fObject, fID, "placeLine", object.Get(), ctx, fParams));
			if (JS_IsException(result.Get()))
			{
				return;
			}
			// Only the meta and baseline shifts are kept: positions come from
			// the solver alone, so a rebuilt line is the line that was chosen.
			Value meta(context, GetProperty(context, object.Get(), "meta"));
			line.meta = fState->StateOf(meta.Get());
			line.shifts = ShiftsOf(context, object.Get(), line.line.items.size());
		}

		bool HasParagraphEnd() const override { return fParagraphEnd; }

		PtsState ParagraphEnd(const std::vector<PtsEvaluation>& lines, const PtsLineContext& ctx) const override
		{
			if (!fParagraphEnd)
			{
				return PtsState();
			}
			std::lock_guard<std::recursive_mutex> lock(fState->mutex);
			fState->Enter();
			JSContext* context = fState->context;
			Value array(context, JS_NewArray(context));
			for (size_t n = 0; n < lines.size(); n++)
			{
				JS_SetPropertyUint32(context, array.Get(), static_cast<uint32_t>(n), LineToJS(context, lines[n].line, &lines[n]));
			}
			Value result(context, fState->Call(fObject, fID, "paragraphEnd", array.Get(), ctx, fParams));
			return fState->StateOf(result.Get());
		}

	private:
		std::shared_ptr<PtsScriptHost::State> fState;
		const std::string fID;
		/** The modifier, its hooks' this. */
		const JSValue fObject;
		const JSValue fParams;
		const bool fGlue;
		const bool fRag;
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
		const bool fDirection;
		const bool fLanguageSettings;
	};
}

std::shared_ptr<PtsScriptHost> PtsScriptHost::Load(const std::string& directory, const PtsScriptLog& log, std::string& error)
{
	return Load(directory, std::string(), log, error);
}

std::shared_ptr<PtsScriptHost> PtsScriptHost::Load(const std::string& directory, const std::string& userDirectory,
												   const PtsScriptLog& log, std::string& error)
{
	std::shared_ptr<State> state = std::make_shared<State>();
	state->directory = Resolve("", directory);
	state->userDirectory = userDirectory.empty() ? std::string() : Resolve("", userDirectory);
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
	state->alignGetter = JS_NewCFunction(context, AlignGetter, "align", 0);

	std::lock_guard<std::recursive_mutex> lock(state->mutex);
	state->Enter(kLoadTimeLimit);
	{
		// What the host module loads besides index.js, and the hooks it refuses in them.
		Value global(context, JS_GetGlobalObject(context));
		JSValue files = JS_NewArray(context);
		const std::vector<std::string> paths = UserFiles(state->userDirectory);
		for (size_t n = 0; n < paths.size(); n++)
		{
			JS_DefinePropertyValueUint32(context, files, static_cast<uint32_t>(n), JS_NewString(context, paths[n].c_str()), JS_PROP_C_W_E);
		}
		JS_SetPropertyStr(context, global.Get(), "ptsUserFiles", files);
		JSValue hooks = JS_NewArray(context);
		uint32_t count = 0;
		for (const char* hook : kHooksToCome)
		{
			JS_DefinePropertyValueUint32(context, hooks, count++, JS_NewString(context, hook), JS_PROP_C_W_E);
		}
		JS_SetPropertyStr(context, global.Get(), "ptsHooksToCome", hooks);
	}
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
		Value stack(context, JS_IsObject(reason.Get()) ? GetProperty(context, reason.Get(), "stack") : JS_UNDEFINED);
		if (JS_IsString(stack.Get()))
		{
			error += "\n" + ToString(context, stack.Get());
		}
		return nullptr;
	}
	Value global(context, JS_GetGlobalObject(context));
	state->pts = GetProperty(context, global.Get(), "pts");
	state->call = GetProperty(context, state->pts, "call");
	state->glueEach = GetProperty(context, state->pts, "glueEach");
	state->empty = GetProperty(context, state->pts, "empty");
	state->makeItems = GetProperty(context, state->pts, "items");
	if (!JS_IsFunction(context, state->call))
	{
		error = "the host module didn't run";
		return nullptr;
	}
	if (log)
	{
		for (const char* list : {"loaded", "problems"})
		{
			Value function(context, GetProperty(context, state->pts, list));
			Value lines(context, JS_Call(context, function.Get(), state->pts, 0, nullptr));
			const int count = JS_IsArray(context, lines.Get()) ? LengthOf(context, lines.Get()) : 0;
			for (int n = 0; n < count; n++)
			{
				Value line(context, JS_GetPropertyUint32(context, lines.Get(), n));
				log(std::string(list[0] == 'l' ? "Loaded the user's modifier " : "A user's modifier file is left out, ") +
					ToString(context, line.Get()));
			}
		}
	}
	return std::shared_ptr<PtsScriptHost>(new PtsScriptHost(state));
}

std::vector<std::string> PtsScriptHost::GetIDs() const
{
	std::lock_guard<std::recursive_mutex> lock(fState->mutex);
	fState->Enter();
	JSContext* context = fState->context;
	std::vector<std::string> ids;
	Value function(context, GetProperty(context, fState->pts, "ids"));
	Value array(context, JS_Call(context, function.Get(), fState->pts, 0, nullptr));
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

bool PtsScriptHost::Describe(const std::string& id, std::string& json) const
{
	std::lock_guard<std::recursive_mutex> lock(fState->mutex);
	fState->Enter();
	JSContext* context = fState->context;
	Value function(context, GetProperty(context, fState->pts, "describe"));
	JSValue argument = JS_NewString(context, id.c_str());
	Value result(context, JS_Call(context, function.Get(), fState->pts, 1, &argument));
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

std::shared_ptr<const PtsModifier> PtsScriptHost::Find(const std::string& id, const std::string& params, std::string& error) const
{
	std::lock_guard<std::recursive_mutex> lock(fState->mutex);
	fState->Enter();
	JSContext* context = fState->context;

	Value hooksFunction(context, GetProperty(context, fState->pts, "hooks"));
	JSValue idArgument = JS_NewString(context, id.c_str());
	Value hookNames(context, JS_Call(context, hooksFunction.Get(), fState->pts, 1, &idArgument));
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
		error = "\"" + id + "\" uses " + toCome + ", which PTS for InDesign doesn't call yet";
		return nullptr;
	}

	Value paramsFunction(context, GetProperty(context, fState->pts, "params"));
	JSValue paramsArguments[] = {JS_NewString(context, id.c_str()), JS_NewStringLen(context, params.data(), params.size())};
	JSValue resolved = JS_Call(context, paramsFunction.Get(), fState->pts, 2, paramsArguments);
	JS_FreeValue(context, paramsArguments[0]);
	JS_FreeValue(context, paramsArguments[1]);
	if (JS_IsException(resolved))
	{
		error = "the params of \"" + id + "\": " + TakeException(context);
		return nullptr;
	}
	Value modifierFunction(context, GetProperty(context, fState->pts, "modifier"));
	idArgument = JS_NewString(context, id.c_str());
	JSValue object = JS_Call(context, modifierFunction.Get(), fState->pts, 1, &idArgument);
	JS_FreeValue(context, idArgument);
	if (!JS_IsObject(object))
	{
		JS_FreeValue(context, object);
		JS_FreeValue(context, resolved);
		error = "no modifier \"" + id + "\"";
		return nullptr;
	}
	return std::make_shared<ScriptModifier>(fState, id, object, resolved, hooks);
}

// End, PtsScript.cpp.
