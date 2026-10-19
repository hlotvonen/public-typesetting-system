//========================================================================================
//
//  A modifier stack as the Untext modifiers attribute holds it.
//
//========================================================================================

#include "UtxModifierUse.h"

#include "UtxJson.h"

namespace
{
	/** A stack from a JSON list of modifiers. */
	bool StackOf(const UtxJson& list, std::vector<UtxModifierUse>& stack, std::string& error)
	{
		stack.clear();
		for (const UtxJson& entry : list.array)
		{
			const UtxJson* id = entry.type == UtxJson::kObject ? entry.Find("id") : nullptr;
			if (id == nullptr || id->type != UtxJson::kString)
			{
				error = "a modifier has no \"id\"";
				return false;
			}
			UtxModifierUse use;
			use.id = id->string;
			const UtxJson* enabled = entry.Find("enabled");
			if (enabled != nullptr && enabled->type == UtxJson::kBool)
			{
				use.enabled = enabled->flag;
			}
			const UtxJson* params = entry.Find("params");
			if (params != nullptr && params->type != UtxJson::kNull)
			{
				if (params->type != UtxJson::kObject)
				{
					error = "the params of \"" + use.id + "\" aren't an object";
					return false;
				}
				use.params = UtxJsonText(*params);
			}
			stack.push_back(use);
		}
		return true;
	}
}

bool UtxParseModifierStack(const std::string& text, std::vector<UtxModifierUse>& stack, std::string& error)
{
	stack.clear();
	UtxJson list;
	if (!UtxParseJson(text, list, error))
	{
		return false;
	}
	if (list.type != UtxJson::kArray)
	{
		error = "expected a list of modifiers";
		return false;
	}
	return StackOf(list, stack, error);
}

std::string UtxStackText(const std::vector<UtxModifierUse>& stack)
{
	if (stack.empty())
	{
		return "[]";
	}
	std::string text = "[";
	for (size_t n = 0; n < stack.size(); n++)
	{
		UtxJson id;
		id.type = UtxJson::kString;
		id.string = stack[n].id;
		text += std::string(n > 0 ? "," : "") + "\n  {\"id\": " + UtxJsonText(id);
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

// End, UtxModifierUse.cpp.
