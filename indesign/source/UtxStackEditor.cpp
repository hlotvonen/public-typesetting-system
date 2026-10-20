//========================================================================================
//
//  Editing a modifier stack against the modifiers' params declarations.
//
//========================================================================================

#include "UtxStackEditor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
	/** A number as its shortest text that reads back the same: in decimals,
		as a field shows it (50, 0.33), unless it is too large or small for them. */
	std::string NumberText(double number)
	{
		char text[64];
		const double size = std::fabs(number);
		if (size == 0.0 || (size >= 1e-6 && size < 1e15))
		{
			for (int decimals = 0; decimals <= 17; decimals++)
			{
				std::snprintf(text, sizeof(text), "%.*f", decimals, number);
				if (std::strtod(text, nullptr) == number)
				{
					return text;
				}
			}
		}
		for (int digits = 1; digits <= 17; digits++)
		{
			std::snprintf(text, sizeof(text), "%.*g", digits, number);
			if (std::strtod(text, nullptr) == number)
			{
				break;
			}
		}
		return text;
	}

	/** A value as its control shows it. */
	std::string ControlText(const UtxJson& value)
	{
		switch (value.type)
		{
		case UtxJson::kNumber: return NumberText(value.number);
		case UtxJson::kBool: return value.flag ? "true" : "false";
		case UtxJson::kString: return value.string;
		default: return std::string();
		}
	}

	UtxJson ObjectOf(const std::string& params)
	{
		UtxJson object;
		object.type = UtxJson::kObject;
		std::string error;
		if (!params.empty())
		{
			UtxJson read;
			if (UtxParseJson(params, read, error) && read.type == UtxJson::kObject)
			{
				object = read;
			}
		}
		return object;
	}

	bool Equal(const UtxJson& a, const UtxJson& b)
	{
		return UtxJsonText(a) == UtxJsonText(b);
	}
}

bool UtxParseModifierInfo(const std::string& id, const std::string& json, UtxModifierInfo& info, std::string& error)
{
	info = UtxModifierInfo();
	info.id = id;
	UtxJson root;
	if (!UtxParseJson(json, root, error))
	{
		return false;
	}
	if (root.type != UtxJson::kObject)
	{
		error = "expected { name, params }";
		return false;
	}
	const UtxJson* name = root.Find("name");
	info.name = name != nullptr && name->type == UtxJson::kString ? name->string : id;
	const UtxJson* params = root.Find("params");
	if (params == nullptr || params->type != UtxJson::kObject)
	{
		return true;
	}
	for (const std::pair<std::string, UtxJson>& entry : params->object)
	{
		const UtxJson& spec = entry.second;
		if (spec.type != UtxJson::kObject)
		{
			continue;
		}
		UtxParamInfo param;
		param.key = entry.first;
		const UtxJson* type = spec.Find("type");
		param.type = type != nullptr && type->type == UtxJson::kString ? type->string : "text";
		const UtxJson* label = spec.Find("label");
		param.label = label != nullptr && label->type == UtxJson::kString ? label->string : entry.first;
		if (const UtxJson* value = spec.Find("default"))
		{
			param.defaultValue = *value;
		}
		if (const UtxJson* min = spec.Find("min"))
		{
			param.hasMin = min->type == UtxJson::kNumber;
			param.min = min->number;
		}
		if (const UtxJson* max = spec.Find("max"))
		{
			param.hasMax = max->type == UtxJson::kNumber;
			param.max = max->number;
		}
		if (const UtxJson* step = spec.Find("step"))
		{
			if (step->type == UtxJson::kNumber && step->number > 0.0)
			{
				param.step = step->number;
			}
		}
		if (const UtxJson* options = spec.Find("options"))
		{
			for (const UtxJson& option : options->array)
			{
				const UtxJson* value = option.Find("value");
				const UtxJson* optionLabel = option.Find("label");
				if (value != nullptr)
				{
					param.options.push_back(std::make_pair(ControlText(*value),
						optionLabel != nullptr && optionLabel->type == UtxJson::kString ? optionLabel->string : ControlText(*value)));
				}
			}
		}
		info.params.push_back(param);
	}
	return true;
}

void UtxStackEditor::SetStack(const std::vector<UtxModifierUse>& stack)
{
	fStack = stack;
	fSelected = fStack.empty() ? -1 : 0;
}

const UtxModifierInfo* UtxStackEditor::InfoOf(int row) const
{
	if (row < 0 || row >= this->Count())
	{
		return nullptr;
	}
	for (const UtxModifierInfo& info : fInfos)
	{
		if (info.id == fStack[row].id)
		{
			return &info;
		}
	}
	return nullptr;
}

std::string UtxStackEditor::NameOf(int row) const
{
	const UtxModifierInfo* info = this->InfoOf(row);
	return info != nullptr ? info->name : (row >= 0 && row < this->Count() ? fStack[row].id : std::string());
}

bool UtxStackEditor::Add(const std::string& id)
{
	for (const UtxModifierInfo& info : fInfos)
	{
		if (info.id == id)
		{
			UtxModifierUse use;
			use.id = id;
			fStack.push_back(use);
			fSelected = this->Count() - 1;
			return true;
		}
	}
	return false;
}

void UtxStackEditor::Remove(int row)
{
	if (row < 0 || row >= this->Count())
	{
		return;
	}
	fStack.erase(fStack.begin() + row);
	if (fSelected >= this->Count() || fSelected > row)
	{
		fSelected--;
	}
	if (fSelected < 0 && !fStack.empty())
	{
		fSelected = 0;
	}
}

void UtxStackEditor::Move(int row, int delta)
{
	const int to = row + delta;
	if (row < 0 || row >= this->Count() || to < 0 || to >= this->Count())
	{
		return;
	}
	std::swap(fStack[row], fStack[to]);
	if (fSelected == row)
	{
		fSelected = to;
	}
	else if (fSelected == to)
	{
		fSelected = row;
	}
}

void UtxStackEditor::SetEnabled(int row, bool enabled)
{
	if (row >= 0 && row < this->Count())
	{
		fStack[row].enabled = enabled;
	}
}

void UtxStackEditor::Select(int row)
{
	if (row >= -1 && row < this->Count())
	{
		fSelected = row;
	}
}

const UtxParamInfo* UtxStackEditor::ParamOf(int row, const std::string& key) const
{
	const UtxModifierInfo* info = this->InfoOf(row);
	if (info == nullptr)
	{
		return nullptr;
	}
	for (const UtxParamInfo& param : info->params)
	{
		if (param.key == key)
		{
			return &param;
		}
	}
	return nullptr;
}

std::string UtxStackEditor::GetParam(int row, const std::string& key) const
{
	const UtxParamInfo* param = this->ParamOf(row, key);
	if (param == nullptr)
	{
		return std::string();
	}
	const UtxJson params = ObjectOf(fStack[row].params);
	const UtxJson* value = params.Find(key);
	return ControlText(value != nullptr ? *value : param->defaultValue);
}

std::string UtxStackEditor::Nudged(int row, const std::string& key, const std::string& text, int steps) const
{
	const UtxParamInfo* param = this->ParamOf(row, key);
	if (param == nullptr || param->type != "number")
	{
		return std::string();
	}
	const char* begin = text.c_str();
	char* end = nullptr;
	double number = std::strtod(begin, &end);
	if (end == begin || *end != '\0' || !std::isfinite(number))
	{
		number = std::strtod(this->GetParam(row, key).c_str(), nullptr);
	}
	number += steps * param->step;
	number = std::round(number * 1e10) / 1e10; // 0.3, not 0.30000000000000004
	if (param->hasMin)
	{
		number = std::max(number, param->min);
	}
	if (param->hasMax)
	{
		number = std::min(number, param->max);
	}
	return NumberText(number);
}

bool UtxStackEditor::SetParam(int row, const std::string& key, const std::string& text, std::string& error)
{
	const UtxParamInfo* param = this->ParamOf(row, key);
	if (param == nullptr)
	{
		error = "no param \"" + key + "\"";
		return false;
	}
	UtxJson value;
	if (param->type == "number")
	{
		const char* begin = text.c_str();
		char* end = nullptr;
		const double number = std::strtod(begin, &end);
		if (end == begin || *end != '\0' || !std::isfinite(number))
		{
			error = param->label + ": not a number";
			return false;
		}
		if ((param->hasMin && number < param->min) || (param->hasMax && number > param->max))
		{
			error = param->label + ": from " + NumberText(param->min) + " to " + NumberText(param->max);
			return false;
		}
		value.type = UtxJson::kNumber;
		value.number = number;
	}
	else if (param->type == "boolean")
	{
		value.type = UtxJson::kBool;
		value.flag = text == "true";
	}
	else
	{
		if (param->type == "select")
		{
			bool known = false;
			for (const std::pair<std::string, std::string>& option : param->options)
			{
				known = known || option.first == text;
			}
			if (!known)
			{
				error = param->label + ": not one of its options";
				return false;
			}
		}
		value.type = UtxJson::kString;
		value.string = text;
	}

	// The stack keeps only what differs from the default.
	UtxJson params = ObjectOf(fStack[row].params);
	std::vector<std::pair<std::string, UtxJson>> members;
	for (const std::pair<std::string, UtxJson>& member : params.object)
	{
		if (member.first != key)
		{
			members.push_back(member);
		}
	}
	if (!Equal(value, param->defaultValue))
	{
		members.push_back(std::make_pair(key, value));
	}
	params.object = members;
	fStack[row].params = members.empty() ? std::string() : UtxJsonText(params);
	return true;
}

// End, UtxStackEditor.cpp.
