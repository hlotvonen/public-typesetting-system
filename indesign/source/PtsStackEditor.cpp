//========================================================================================
//
//  Editing a modifier stack against the modifiers' params declarations.
//
//========================================================================================

#include "PtsStackEditor.h"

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
	std::string ControlText(const PtsJson& value)
	{
		switch (value.type)
		{
		case PtsJson::kNumber: return NumberText(value.number);
		case PtsJson::kBool: return value.flag ? "true" : "false";
		case PtsJson::kString: return value.string;
		default: return std::string();
		}
	}

	PtsJson ObjectOf(const std::string& params)
	{
		PtsJson object;
		object.type = PtsJson::kObject;
		std::string error;
		if (!params.empty())
		{
			PtsJson read;
			if (PtsParseJson(params, read, error) && read.type == PtsJson::kObject)
			{
				object = read;
			}
		}
		return object;
	}

	bool Equal(const PtsJson& a, const PtsJson& b)
	{
		return PtsJsonText(a) == PtsJsonText(b);
	}
}

bool PtsParseModifierInfo(const std::string& id, const std::string& json, PtsModifierInfo& info, std::string& error)
{
	info = PtsModifierInfo();
	info.id = id;
	PtsJson root;
	if (!PtsParseJson(json, root, error))
	{
		return false;
	}
	if (root.type != PtsJson::kObject)
	{
		error = "expected { name, params }";
		return false;
	}
	const PtsJson* name = root.Find("name");
	info.name = name != nullptr && name->type == PtsJson::kString ? name->string : id;
	const PtsJson* params = root.Find("params");
	if (params == nullptr || params->type != PtsJson::kObject)
	{
		return true;
	}
	for (const std::pair<std::string, PtsJson>& entry : params->object)
	{
		const PtsJson& spec = entry.second;
		if (spec.type != PtsJson::kObject)
		{
			continue;
		}
		PtsParamInfo param;
		param.key = entry.first;
		const PtsJson* type = spec.Find("type");
		param.type = type != nullptr && type->type == PtsJson::kString ? type->string : "text";
		const PtsJson* label = spec.Find("label");
		param.label = label != nullptr && label->type == PtsJson::kString ? label->string : entry.first;
		if (const PtsJson* value = spec.Find("default"))
		{
			param.defaultValue = *value;
		}
		const PtsJson* unit = spec.Find("unit");
		if (param.type == "number" && unit != nullptr && unit->type == PtsJson::kString &&
			(unit->string == "length" || unit->string == "size"))
		{
			param.unit = unit->string;
		}
		if (const PtsJson* min = spec.Find("min"))
		{
			param.hasMin = min->type == PtsJson::kNumber;
			param.min = min->number;
		}
		if (const PtsJson* max = spec.Find("max"))
		{
			param.hasMax = max->type == PtsJson::kNumber;
			param.max = max->number;
		}
		if (const PtsJson* step = spec.Find("step"))
		{
			if (step->type == PtsJson::kNumber && step->number > 0.0)
			{
				param.step = step->number;
			}
		}
		if (const PtsJson* options = spec.Find("options"))
		{
			for (const PtsJson& option : options->array)
			{
				const PtsJson* value = option.Find("value");
				const PtsJson* optionLabel = option.Find("label");
				if (value != nullptr)
				{
					param.options.push_back(std::make_pair(ControlText(*value),
						optionLabel != nullptr && optionLabel->type == PtsJson::kString ? optionLabel->string : ControlText(*value)));
				}
			}
		}
		info.params.push_back(param);
	}
	return true;
}

void PtsStackEditor::SetStack(const std::vector<PtsModifierUse>& stack)
{
	fStack = stack;
	fSelected = fStack.empty() ? -1 : 0;
}

const PtsModifierInfo* PtsStackEditor::InfoOf(int row) const
{
	if (row < 0 || row >= this->Count())
	{
		return nullptr;
	}
	for (const PtsModifierInfo& info : fInfos)
	{
		if (info.id == fStack[row].id)
		{
			return &info;
		}
	}
	return nullptr;
}

std::string PtsStackEditor::NameOf(int row) const
{
	const PtsModifierInfo* info = this->InfoOf(row);
	return info != nullptr ? info->name : (row >= 0 && row < this->Count() ? fStack[row].id : std::string());
}

bool PtsStackEditor::Add(const std::string& id)
{
	for (const PtsModifierInfo& info : fInfos)
	{
		if (info.id == id)
		{
			PtsModifierUse use;
			use.id = id;
			fStack.push_back(use);
			fSelected = this->Count() - 1;
			return true;
		}
	}
	return false;
}

void PtsStackEditor::Remove(int row)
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

void PtsStackEditor::Move(int row, int delta)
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

void PtsStackEditor::SetEnabled(int row, bool enabled)
{
	if (row >= 0 && row < this->Count())
	{
		fStack[row].enabled = enabled;
	}
}

void PtsStackEditor::Select(int row)
{
	if (row >= -1 && row < this->Count())
	{
		fSelected = row;
	}
}

const PtsParamInfo* PtsStackEditor::ParamOf(int row, const std::string& key) const
{
	const PtsModifierInfo* info = this->InfoOf(row);
	if (info == nullptr)
	{
		return nullptr;
	}
	for (const PtsParamInfo& param : info->params)
	{
		if (param.key == key)
		{
			return &param;
		}
	}
	return nullptr;
}

std::string PtsStackEditor::GetParam(int row, const std::string& key) const
{
	const PtsParamInfo* param = this->ParamOf(row, key);
	if (param == nullptr)
	{
		return std::string();
	}
	const PtsJson params = ObjectOf(fStack[row].params);
	const PtsJson* value = params.Find(key);
	return ControlText(value != nullptr ? *value : param->defaultValue);
}

std::string PtsStackEditor::Nudged(int row, const std::string& key, const std::string& text, int steps) const
{
	const PtsParamInfo* param = this->ParamOf(row, key);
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

bool PtsStackEditor::SetParam(int row, const std::string& key, const std::string& text, std::string& error)
{
	const PtsParamInfo* param = this->ParamOf(row, key);
	if (param == nullptr)
	{
		error = "no param \"" + key + "\"";
		return false;
	}
	PtsJson value;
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
		value.type = PtsJson::kNumber;
		value.number = number;
	}
	else if (param->type == "boolean")
	{
		value.type = PtsJson::kBool;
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
		value.type = PtsJson::kString;
		value.string = text;
	}

	// The stack keeps only what differs from the default.
	PtsJson params = ObjectOf(fStack[row].params);
	std::vector<std::pair<std::string, PtsJson>> members;
	for (const std::pair<std::string, PtsJson>& member : params.object)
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
	fStack[row].params = members.empty() ? std::string() : PtsJsonText(params);
	return true;
}

// End, PtsStackEditor.cpp.
