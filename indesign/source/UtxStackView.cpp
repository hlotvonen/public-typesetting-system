//========================================================================================
//
//  A modifier stack's rows and params, in a panel's widgets.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>

// Interface includes:
#include "IBooleanControlData.h"
#include "IControlView.h"
#include "IDropDownListController.h"
#include "IObserver.h"
#include "IPanelControlData.h"
#include "IStringListControlData.h"
#include "ISubject.h"
#include "IStyleInfo.h"
#include "ITextAttributes.h"
#include "ITextAttrWideString.h"
#include "ITextControlData.h"
#include "ITriStateControlData.h"

// General includes:
#include "CoreResTypes.h"
#include "CreateObject.h"
#include "LocaleSetting.h"
#include "RsrcSpec.h"
#include "StringUtils.h"
#include "TextID.h"

// Project includes:
#include "UtxID.h"
#include "UtxParagraphSettings.h"
#include "UtxStackView.h"

namespace
{
	/** Row heights, and the parts of a row: its checkbox (on, and its name),
		then buttons to see its params, move it up and down, and remove it. */
	const PMReal kRowHeight(22.0);
	const PMReal kParamHeight(24.0);
	enum RowControl { kRowCheck, kRowEdit, kRowUp, kRowDown, kRowRemove };
	/** The parts of a param: its label, and a control for each type, of which one is shown. */
	enum ParamPart { kParamLabel, kParamText, kParamCheck, kParamMenu, kParamParts };

	PMString Untranslated(const std::string& utf8)
	{
		PMString text;
		text.SetUTF8String(utf8);
		text.SetTranslatable(kFalse);
		return text;
	}

	WidgetID RowWidgetID(int row, int control)
	{
		return WidgetID(kUtxRowWidgetBase + row * kUtxRowControls + control);
	}

	WidgetID ParamWidgetID(int param, int part)
	{
		return WidgetID(kUtxParamWidgetBase + kParamParts * param + part);
	}

	void ShowView(IControlView* view, bool show)
	{
		if (view != nil && (view->GetVisibleState() != kFalse) != show)
		{
			view->ShowView(show);
		}
	}

	void SetChecked(IControlView* view, bool on)
	{
		InterfacePtr<ITriStateControlData> state(view, UseDefaultIID());
		if (state == nil)
		{
			return;
		}
		if (on)
		{
			state->Select(kTrue, kFalse);
		}
		else
		{
			state->Deselect(kTrue, kFalse);
		}
	}

	void SetLabel(IControlView* view, const std::string& utf8)
	{
		InterfacePtr<ITextControlData> text(view, UseDefaultIID());
		if (text != nil)
		{
			text->SetString(Untranslated(utf8), kTrue, kFalse);
		}
	}
}

UtxStackView::UtxStackView(IPMUnknown* panel, IObserver* observer, const PMIID& observerIID)
: fPanel(panel), fObserver(observer), fObserverIID(observerIID)
{
}

void UtxStackView::Attach()
{
	fEditor.SetInfos(UtxModifierInfos());
	this->FillAddList();
	this->MakeRowsAndParams();
	this->Attach(this->Find(kUtxAddButtonWidgetID), IID_IBOOLEANCONTROLDATA);
	for (const std::pair<WidgetID, PMIID>& control : fAttached)
	{
		this->Attach(this->Find(control.first), control.second);
	}
}

void UtxStackView::Detach()
{
	this->Detach(this->Find(kUtxAddButtonWidgetID), IID_IBOOLEANCONTROLDATA);
	for (const std::pair<WidgetID, PMIID>& control : fAttached)
	{
		this->Detach(this->Find(control.first), control.second);
	}
}

void UtxStackView::Show(const std::vector<UtxModifierUse>& stack)
{
	fEditor.SetStack(stack);
	this->Rebuild();
}

void UtxStackView::EnableEditing(bool16 enable)
{
	for (const WidgetID& id : {kUtxAddListWidgetID, kUtxAddButtonWidgetID})
	{
		IControlView* view = this->Find(id);
		const bool16 on = enable && (id != kUtxAddButtonWidgetID || fEditor.Count() < kUtxMaxRows);
		if (view != nil && view->IsEnabled() != on)
		{
			view->Enable(on);
		}
	}
}

void UtxStackView::SetText(const WidgetID& id, const std::string& utf8)
{
	SetLabel(this->Find(id), utf8);
}

UtxStackView::Result UtxStackView::Update(const ClassID& change, ISubject* subject, const PMIID& protocol, void* data)
{
	InterfacePtr<IControlView> view(subject, UseDefaultIID());
	const WidgetID id = view != nil ? view->GetWidgetID() : kInvalidWidgetID;
	if (protocol == IID_IBOOLEANCONTROLDATA && change == kTrueStateMessage)
	{
		return this->Clicked(id);
	}
	if (protocol == IID_ITRISTATECONTROLDATA && (change == kTrueStateMessage || change == kFalseStateMessage))
	{
		return this->Toggled(id, change == kTrueStateMessage);
	}
	if (protocol == IID_ITEXTCONTROLDATA && change == kUtxNudgeMessage && data != nil)
	{
		return this->Nudged(view, *static_cast<UtxNudge*>(data));
	}
	if (protocol == IID_ITEXTCONTROLDATA && change == kTextChangeStateMessage)
	{
		InterfacePtr<ITextControlData> text(view, UseDefaultIID());
		return this->ParamChanged(id, text != nil ? text->GetString().GetUTF8String() : std::string());
	}
	if (protocol == IID_ISTRINGLISTCONTROLDATA && change == kPopupChangeStateMessage)
	{
		return this->Chose(id, view);
	}
	return kNotHandled;
}

// ----- Widgets

IControlView* UtxStackView::Find(const WidgetID& id) const
{
	InterfacePtr<IPanelControlData> panel(fPanel, UseDefaultIID());
	return panel != nil ? panel->FindWidget(id) : nil;
}

void UtxStackView::Attach(IControlView* view, const PMIID& protocol)
{
	InterfacePtr<ISubject> subject(view, UseDefaultIID());
	if (subject != nil && !subject->IsAttached(fObserver, protocol, fObserverIID))
	{
		subject->AttachObserver(fObserver, protocol, fObserverIID);
	}
}

void UtxStackView::Detach(IControlView* view, const PMIID& protocol)
{
	InterfacePtr<ISubject> subject(view, UseDefaultIID());
	if (subject != nil && subject->IsAttached(fObserver, protocol, fObserverIID))
	{
		subject->DetachObserver(fObserver, protocol, fObserverIID);
	}
}

/** A control made from one of the plug-in's view resources, put in a
	container at a frame given in the container's coordinates, hidden, and
	to be observed with protocol, unless it is kInvalidInterfaceID. */
IControlView* UtxStackView::Make(const WidgetID& containerID, RsrcID rsrcID, const WidgetID& id, const PMRect& frame,
								 const PMIID& protocol)
{
	IControlView* container = this->Find(containerID);
	InterfacePtr<IPanelControlData> panel(container, UseDefaultIID());
	if (panel == nil)
	{
		return nil;
	}
	InterfacePtr<IControlView> view(static_cast<IControlView*>(::CreateObject(::GetDataBase(container),
		RsrcSpec(LocaleSetting::GetLocale(), kUtxPluginID, kViewRsrcType, rsrcID), IID_ICONTROLVIEW)));
	if (view == nil)
	{
		return nil;
	}
	view->SetWidgetID(id);
	view->SetFrame(frame); // in the container's coordinates, as a child's frame is
	view->HideView();
	panel->AddWidget(view);
	if (protocol != kInvalidInterfaceID)
	{
		fAttached.push_back(std::make_pair(id, protocol));
	}
	return view;
}

/** Makes every row's and param's controls, hidden, once: the panel keeps
	them while it lives, and showing a stack shows and labels them. Controls
	are never removed while the panel is open, as one can be in the middle of
	its own click: a dialog's keyboard focus then goes to a deleted widget. */
void UtxStackView::MakeRowsAndParams()
{
	InterfacePtr<IPanelControlData> rows(this->Find(kUtxRowsWidgetID), UseDefaultIID());
	if (rows == nil || rows->Length() > 0)
	{
		return; // made already
	}
	fAttached.clear();
	for (int row = 0; row < kUtxMaxRows; row++)
	{
		const PMReal y = row * kRowHeight;
		this->Make(kUtxRowsWidgetID, kUtxRowCheckRsrcID, RowWidgetID(row, kRowCheck), PMRect(0, y + 2, 170, y + 20),
				   IID_ITRISTATECONTROLDATA);
		const struct { int control; int x0; int x1; const char* label; } buttons[] = {
			{kRowEdit, 172, 214, "Edit"}, {kRowUp, 218, 244, "\xE2\x86\x91"},
			{kRowDown, 246, 272, "\xE2\x86\x93"}, {kRowRemove, 274, 300, "\xC3\x97"}};
		for (const auto& button : buttons)
		{
			IControlView* view = this->Make(kUtxRowsWidgetID, kUtxSmallButtonRsrcID, RowWidgetID(row, button.control),
											PMRect(button.x0, y, button.x1, y + 20), IID_IBOOLEANCONTROLDATA);
			SetLabel(view, button.label);
		}
	}
	for (int p = 0; p < kUtxMaxParams; p++)
	{
		const PMReal y = p * kParamHeight;
		const PMRect frame(155, y, 300, y + 20);
		this->Make(kUtxParamsWidgetID, kUtxLabelRsrcID, ParamWidgetID(p, kParamLabel), PMRect(0, y + 3, 150, y + 19),
				   kInvalidInterfaceID);
		this->Make(kUtxParamsWidgetID, kUtxEditRsrcID, ParamWidgetID(p, kParamText), frame, IID_ITEXTCONTROLDATA);
		this->Make(kUtxParamsWidgetID, kUtxRowCheckRsrcID, ParamWidgetID(p, kParamCheck), frame, IID_ITRISTATECONTROLDATA);
		this->Make(kUtxParamsWidgetID, kUtxDropDownRsrcID, ParamWidgetID(p, kParamMenu), frame, IID_ISTRINGLISTCONTROLDATA);
	}
}

void UtxStackView::FillAddList()
{
	InterfacePtr<IStringListControlData> list(this->Find(kUtxAddListWidgetID), UseDefaultIID());
	InterfacePtr<IDropDownListController> controller(this->Find(kUtxAddListWidgetID), UseDefaultIID());
	if (list == nil || controller == nil)
	{
		return;
	}
	list->Clear(kFalse, kFalse);
	for (const UtxModifierInfo& info : fEditor.GetInfos())
	{
		list->AddString(Untranslated(info.name), IStringListControlData::kEnd, kFalse, kFalse);
	}
	if (list->Length() > 0)
	{
		controller->Select(0, kTrue, kFalse);
	}
}

// ----- Showing the stack

/** Shows the editor's rows and the selected row's params, in the controls there are. */
void UtxStackView::Rebuild()
{
	const int count = std::min(fEditor.Count(), static_cast<int>(kUtxMaxRows));
	for (int row = 0; row < kUtxMaxRows; row++)
	{
		const bool shown = row < count;
		IControlView* check = this->Find(RowWidgetID(row, kRowCheck));
		if (shown)
		{
			// The row whose params are shown is marked with a triangle.
			SetLabel(check, (row == fEditor.GetSelected() ? "\xE2\x96\xB8 " : "") + fEditor.NameOf(row));
			SetChecked(check, fEditor.GetStack()[row].enabled);
		}
		for (int control = kRowCheck; control <= kRowRemove; control++)
		{
			ShowView(this->Find(RowWidgetID(row, control)), shown);
		}
	}
	IControlView* add = this->Find(kUtxAddButtonWidgetID);
	if (add != nil && add->IsEnabled() != (fEditor.Count() < kUtxMaxRows))
	{
		add->Enable(fEditor.Count() < kUtxMaxRows);
	}
	this->RebuildParams();
}

/** The selected row's params: a label and a control each. */
void UtxStackView::RebuildParams()
{
	const int row = fEditor.GetSelected();
	const UtxModifierInfo* info = fEditor.InfoOf(row);
	const int count = row >= 0 && info != nullptr ? std::min(static_cast<int>(info->params.size()), static_cast<int>(kUtxMaxParams)) : 0;
	if (row < 0)
	{
		this->SetText(kUtxSettingsTitleWidgetID, fEditor.Count() == 0 ? "No modifiers: add one below." : "");
	}
	else if (info == nullptr || info->params.empty())
	{
		this->SetText(kUtxSettingsTitleWidgetID, fEditor.NameOf(row) + (info == nullptr ? ": not a known modifier" : ": no settings"));
	}
	else
	{
		this->SetText(kUtxSettingsTitleWidgetID, info->name + " settings:");
	}
	for (int p = 0; p < kUtxMaxParams; p++)
	{
		int part = -1;
		if (p < count)
		{
			const UtxParamInfo& param = info->params[p];
			const std::string value = fEditor.GetParam(row, param.key);
			SetLabel(this->Find(ParamWidgetID(p, kParamLabel)), param.label);
			if (param.type == "boolean")
			{
				part = kParamCheck;
				SetChecked(this->Find(ParamWidgetID(p, part)), value == "true");
			}
			else if (param.type == "select")
			{
				part = kParamMenu;
				IControlView* menu = this->Find(ParamWidgetID(p, part));
				InterfacePtr<IStringListControlData> list(menu, UseDefaultIID());
				InterfacePtr<IDropDownListController> controller(menu, UseDefaultIID());
				if (list != nil && controller != nil)
				{
					list->Clear(kFalse, kFalse);
					int selected = 0;
					for (size_t n = 0; n < param.options.size(); n++)
					{
						list->AddString(Untranslated(param.options[n].second), IStringListControlData::kEnd, kFalse, kFalse);
						if (param.options[n].first == value)
						{
							selected = static_cast<int>(n);
						}
					}
					if (list->Length() > 0)
					{
						controller->Select(selected, kTrue, kFalse);
					}
				}
			}
			else
			{
				part = kParamText;
				SetLabel(this->Find(ParamWidgetID(p, part)), value);
			}
		}
		ShowView(this->Find(ParamWidgetID(p, kParamLabel)), p < count);
		for (int other = kParamText; other < kParamParts; other++)
		{
			ShowView(this->Find(ParamWidgetID(p, other)), other == part);
		}
	}
}

// ----- Changes

/** @return the row of a row's widget, and which of its controls it is, or -1. */
int UtxStackView::RowOf(const WidgetID& id, int* control) const
{
	const int n = static_cast<int>(id.Get()) - static_cast<int>(kUtxRowWidgetBase);
	if (n < 0 || n >= kUtxMaxRows * kUtxRowControls)
	{
		return -1;
	}
	*control = n % kUtxRowControls;
	return n / kUtxRowControls;
}

/** @return the param of a param's control, or -1. */
int UtxStackView::ParamOf(const WidgetID& id) const
{
	const int n = static_cast<int>(id.Get()) - static_cast<int>(kUtxParamWidgetBase);
	return n >= 0 && n < kParamParts * kUtxMaxParams && n % kParamParts != kParamLabel ? n / kParamParts : -1;
}

const UtxParamInfo* UtxStackView::ParamInfoOf(int param) const
{
	const UtxModifierInfo* info = fEditor.InfoOf(fEditor.GetSelected());
	return info != nullptr && param >= 0 && param < static_cast<int>(info->params.size()) ? &info->params[param] : nullptr;
}

UtxStackView::Result UtxStackView::Clicked(const WidgetID& id)
{
	if (id == kUtxAddButtonWidgetID)
	{
		InterfacePtr<IDropDownListController> controller(this->Find(kUtxAddListWidgetID), UseDefaultIID());
		const int chosen = controller != nil ? controller->GetSelected() : -1;
		if (chosen < 0 || chosen >= static_cast<int>(fEditor.GetInfos().size()) || fEditor.Count() >= kUtxMaxRows)
		{
			return kHandled;
		}
		fEditor.Add(fEditor.GetInfos()[chosen].id);
		this->Rebuild();
		return kChanged;
	}
	int control = 0;
	const int row = this->RowOf(id, &control);
	if (row < 0)
	{
		return kNotHandled;
	}
	switch (control)
	{
	case kRowEdit:
		fEditor.Select(row);
		this->Rebuild();
		return kHandled; // choosing which params to see isn't an edit
	case kRowUp:
		fEditor.Move(row, -1);
		break;
	case kRowDown:
		fEditor.Move(row, +1);
		break;
	case kRowRemove:
		fEditor.Remove(row);
		break;
	default:
		return kHandled;
	}
	this->Rebuild();
	return kChanged;
}

UtxStackView::Result UtxStackView::Toggled(const WidgetID& id, bool on)
{
	int control = 0;
	const int row = this->RowOf(id, &control);
	if (row >= 0 && control == kRowCheck)
	{
		fEditor.SetEnabled(row, on);
		return kChanged;
	}
	const UtxParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
	if (param == nullptr)
	{
		return row >= 0 ? kHandled : kNotHandled;
	}
	std::string error;
	fEditor.SetParam(fEditor.GetSelected(), param->key, on ? "true" : "false", error);
	return kChanged;
}

/** A field's text, as it is typed: one that isn't a value the param takes
	is left in the field as typed, and the message says why. */
UtxStackView::Result UtxStackView::ParamChanged(const WidgetID& id, const std::string& text)
{
	const UtxParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
	if (param == nullptr)
	{
		return kNotHandled;
	}
	std::string error;
	if (!fEditor.SetParam(fEditor.GetSelected(), param->key, text, error))
	{
		this->SetText(kUtxMessageWidgetID, error);
		return kHandled;
	}
	return kChanged;
}

/** A number param's field, a step up or down: its text set, and taken as typed. */
UtxStackView::Result UtxStackView::Nudged(IControlView* view, UtxNudge& nudge)
{
	const WidgetID id = view != nil ? view->GetWidgetID() : kInvalidWidgetID;
	const UtxParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
	InterfacePtr<ITextControlData> text(view, UseDefaultIID());
	if (param == nullptr || text == nil)
	{
		return kNotHandled;
	}
	const std::string next = fEditor.Nudged(fEditor.GetSelected(), param->key, text->GetString().GetUTF8String(), nudge.steps);
	if (next.empty())
	{
		return kNotHandled; // not a number: the key moves the caret
	}
	nudge.handled = true;
	text->SetString(Untranslated(next), kTrue, kFalse);
	return this->ParamChanged(id, next);
}

UtxStackView::Result UtxStackView::Chose(const WidgetID& id, IControlView* view)
{
	const UtxParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
	InterfacePtr<IDropDownListController> controller(view, UseDefaultIID());
	const int chosen = controller != nil ? controller->GetSelected() : -1;
	if (param == nullptr)
	{
		return kNotHandled;
	}
	if (chosen < 0 || chosen >= static_cast<int>(param->options.size()))
	{
		return kHandled;
	}
	std::string error;
	fEditor.SetParam(fEditor.GetSelected(), param->key, param->options[chosen].first, error);
	return kChanged;
}

std::string UtxStackOfStyle(IDataBase* db, UID styleUID, std::string* from)
{
	// Based On can't loop, but a damaged document's might: stop after many.
	for (int n = 0; n < 100 && db != nil && styleUID != kInvalidUID; n++)
	{
		InterfacePtr<const ITextAttributes> attributes(db, styleUID, UseDefaultIID());
		InterfacePtr<const IStyleInfo> styleInfo(db, styleUID, UseDefaultIID());
		if (attributes == nil || styleInfo == nil)
		{
			break;
		}
		InterfacePtr<const ITextAttrWideString> value(static_cast<const ITextAttrWideString*>(
			attributes->QueryByClassID(kUtxModifiersAttrBoss, IID_ITEXTATTRWIDESTRING)));
		if (value != nil)
		{
			std::string json;
			StringUtils::ConvertWideStringToUTF8(value->GetString(), json);
			if (!json.empty())
			{
				if (from != nullptr)
				{
					*from = styleInfo->GetName().GetUTF8String();
				}
				return json;
			}
		}
		const UID basedOn = styleInfo->GetBasedOn();
		styleUID = basedOn != styleUID ? basedOn : kInvalidUID;
	}
	if (from != nullptr)
	{
		from->clear();
	}
	return std::string();
}

std::string UtxNormalStack(const std::string& json)
{
	std::vector<UtxModifierUse> stack;
	std::string error;
	return !json.empty() && UtxParseModifierStack(json, stack, error) ? UtxStackText(stack) : json;
}

// End, UtxStackView.cpp.
