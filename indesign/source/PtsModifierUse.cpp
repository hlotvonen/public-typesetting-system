//========================================================================================
//
//  A modifier stack as the PTS modifiers attribute holds it.
//
//========================================================================================

#include "PtsModifierUse.h"

#include "PtsJson.h"

namespace
{
	/** A stack from a JSON list of modifiers. */
	bool StackOf(const PtsJson& list, std::vector<PtsModifierUse>& stack, std::string& error)
	{
		stack.clear();
		for (const PtsJson& entry : list.array)
		{
			const PtsJson* id = entry.type == PtsJson::kObject ? entry.Find("id") : nullptr;
			if (id == nullptr || id->type != PtsJson::kString)
			{
				error = "a modifier has no \"id\"";
				return false;
			}
			PtsModifierUse use;
			use.id = id->string;
			const PtsJson* enabled = entry.Find("enabled");
			if (enabled != nullptr && enabled->type == PtsJson::kBool)
			{
				use.enabled = enabled->flag;
			}
			const PtsJson* params = entry.Find("params");
			if (params != nullptr && params->type != PtsJson::kNull)
			{
				if (params->type != PtsJson::kObject)
				{
					error = "the params of \"" + use.id + "\" aren't an object";
					return false;
				}
				use.params = PtsJsonText(*params);
			}
			stack.push_back(use);
		}
		return true;
	}
}

bool PtsParseModifierStack(const std::string& text, std::vector<PtsModifierUse>& stack, std::string& error)
{
	stack.clear();
	PtsJson list;
	if (!PtsParseJson(text, list, error))
	{
		return false;
	}
	if (list.type != PtsJson::kArray)
	{
		error = "expected a list of modifiers";
		return false;
	}
	return StackOf(list, stack, error);
}

std::string PtsStackText(const std::vector<PtsModifierUse>& stack)
{
	if (stack.empty())
	{
		return "[]";
	}
	std::string text = "[";
	for (size_t n = 0; n < stack.size(); n++)
	{
		PtsJson id;
		id.type = PtsJson::kString;
		id.string = stack[n].id;
		text += std::string(n > 0 ? "," : "") + "\n  {\"id\": " + PtsJsonText(id);
		if (!stack[n].enabled)
		{
			text += ", \"enabled\": false";
		}
		if (!stack[n].params.empty())
		{
			text += ", \"params\": " + stack[n].params;
		}
		text += "}";
	}
	return text + "\n]";
}

// End, PtsModifierUse.cpp.
