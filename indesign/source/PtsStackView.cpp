//========================================================================================
//
//  A modifier stack's rows and params, in a panel's widgets.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <cstdio>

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
#include "PtsID.h"
#include "PtsLog.h"
#include "PtsParagraphSettings.h"
#include "PtsStackView.h"

namespace
{
	/** Row heights, and the parts of a row: its checkbox (on), buttons to
		see its params (shown only if it has some), move it up and down, and
		remove it, and its name, which a click on sees its params too. */
	const PMReal kRowHeight(22.0);
	const PMReal kParamHeight(24.0);
	enum RowControl { kRowCheck, kRowEdit, kRowUp, kRowDown, kRowRemove, kRowName };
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
		return WidgetID(kPtsRowWidgetBase + row * kPtsRowControls + control);
	}

	WidgetID ParamWidgetID(int param, int part)
	{
		return WidgetID(kPtsParamWidgetBase + kParamParts * param + part);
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

	const char* ResultName(PtsStackView::Result result)
	{
		return result == PtsStackView::kChanged ? "changed" : result == PtsStackView::kHandled ? "handled" : "not handled";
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

PtsStackView::PtsStackView(IPMUnknown* panel, IObserver* observer, const PMIID& observerIID)
: fPanel(panel), fObserver(observer), fObserverIID(observerIID)
{
	PtsLog("Stack view %p: made, panel %p, observer %p\n", this, fPanel, fObserver);
}

PtsStackView::~PtsStackView()
{
	PtsLog("Stack view %p: deleted\n", this);
}

void PtsStackView::Attach()
{
	fEditor.SetInfos(PtsModifierInfos());
	this->FillAddList();
	this->MakeRowsAndParams();
	this->Attach(this->Find(kPtsAddButtonWidgetID), IID_IBOOLEANCONTROLDATA);
	int found = 0;
	for (const std::pair<WidgetID, PMIID>& control : fAttached)
	{
		IControlView* view = this->Find(control.first);
		found += view != nil ? 1 : 0;
		this->Attach(view, control.second);
	}
	InterfacePtr<ISubject> add(this->Find(kPtsAddButtonWidgetID), UseDefaultIID());
	PtsLog("Stack view %p: attached, Add button %s, %d of %d controls found, %d modifiers to add\n", this,
		   add == nil ? "missing" : add->IsAttached(fObserver, IID_IBOOLEANCONTROLDATA, fObserverIID) ? "observed" : "not observed",
		   found, static_cast<int>(fAttached.size()), static_cast<int>(fEditor.GetInfos().size()));
}

void PtsStackView::Detach()
{
	PtsLog("Stack view %p: detached, %d controls\n", this, static_cast<int>(fAttached.size()));
	this->Detach(this->Find(kPtsAddButtonWidgetID), IID_IBOOLEANCONTROLDATA);
	for (const std::pair<WidgetID, PMIID>& control : fAttached)
	{
		this->Detach(this->Find(control.first), control.second);
	}
}

void PtsStackView::Show(const std::vector<PtsModifierUse>& stack)
{
	PtsLog("Stack view %p: shows %d modifiers\n", this, static_cast<int>(stack.size()));
	fEditor.SetStack(stack);
	this->Rebuild();
}

void PtsStackView::EnableEditing(bool16 enable)
{
	for (const WidgetID& id : {kPtsAddListWidgetID, kPtsAddButtonWidgetID})
	{
		IControlView* view = this->Find(id);
		const bool16 on = enable && (id != kPtsAddButtonWidgetID || fEditor.Count() < kPtsMaxRows);
		if (view != nil && view->IsEnabled() != on)
		{
			view->Enable(on);
		}
	}
}

void PtsStackView::SetText(const WidgetID& id, const std::string& utf8)
{
	SetLabel(this->Find(id), utf8);
}

PtsStackView::Result PtsStackView::Update(const ClassID& change, ISubject* subject, const PMIID& protocol, void* data)
{
	InterfacePtr<IControlView> view(subject, UseDefaultIID());
	const WidgetID id = view != nil ? view->GetWidgetID() : kInvalidWidgetID;
	Result result = kNotHandled;
	if (protocol == IID_IBOOLEANCONTROLDATA && change == kTrueStateMessage)
	{
		result = this->Clicked(id);
	}
	else if (protocol == IID_ITRISTATECONTROLDATA && (change == kTrueStateMessage || change == kFalseStateMessage))
	{
		result = this->Toggled(id, change == kTrueStateMessage);
	}
	else if (protocol == IID_ITEXTCONTROLDATA && change == kPtsNudgeMessage && data != nil)
	{
		result = this->Nudged(view, *static_cast<PtsNudge*>(data));
	}
	else if (protocol == IID_ITEXTCONTROLDATA && change == kTextChangeStateMessage)
	{
		InterfacePtr<ITextControlData> text(view, UseDefaultIID());
		result = this->ParamChanged(id, text != nil ? text->GetString().GetUTF8String() : std::string());
	}
	else if (protocol == IID_ISTRINGLISTCONTROLDATA && change == kPopupChangeStateMessage)
	{
		result = this->Chose(id, view);
	}
	// Selection and other messages to the panel's observer aren't from a control.
	if (view != nil)
	{
		PtsLog("Stack view %p: %s, change 0x%X, protocol 0x%X: %s; %d modifiers, row %d selected\n", this,
			   this->Describe(id).c_str(), static_cast<unsigned>(change.Get()), static_cast<unsigned>(protocol.Get()),
			   ResultName(result), fEditor.Count(), fEditor.GetSelected());
	}
	return result;
}

/** A control's name in the log: the Add button, a row's or a param's part, or its widget ID. */
std::string PtsStackView::Describe(const WidgetID& id) const
{
	static const char* const kRowNames[] = {"checkbox", "Edit", "up", "down", "remove", "name"};
	static const char* const kParamNames[] = {"label", "field", "checkbox", "menu"};
	char text[64];
	int control = 0;
	const int row = this->RowOf(id, &control);
	const int n = static_cast<int>(id.Get()) - static_cast<int>(kPtsParamWidgetBase);
	if (id == kPtsAddButtonWidgetID)
	{
		return "Add";
	}
	if (row >= 0)
	{
		std::snprintf(text, sizeof text, "row %d %s", row, control <= kRowName ? kRowNames[control] : "?");
	}
	else if (n >= 0 && n < kParamParts * kPtsMaxParams)
	{
		std::snprintf(text, sizeof text, "param %d %s", n / kParamParts, kParamNames[n % kParamParts]);
	}
	else
	{
		std::snprintf(text, sizeof text, "widget 0x%X", static_cast<unsigned>(id.Get()));
	}
	return text;
}

// ----- Widgets

IControlView* PtsStackView::Find(const WidgetID& id) const
{
	InterfacePtr<IPanelControlData> panel(fPanel, UseDefaultIID());
	return panel != nil ? panel->FindWidget(id) : nil;
}

void PtsStackView::Attach(IControlView* view, const PMIID& protocol)
{
	InterfacePtr<ISubject> subject(view, UseDefaultIID());
	if (subject != nil && !subject->IsAttached(fObserver, protocol, fObserverIID))
	{
		subject->AttachObserver(fObserver, protocol, fObserverIID);
	}
}

void PtsStackView::Detach(IControlView* view, const PMIID& protocol)
{
	InterfacePtr<ISubject> subject(view, UseDefaultIID());
	if (subject != nil && subject->IsAttached(fObserver, protocol, fObserverIID))
	{
		subject->DetachObserver(fObserver, protocol, fObserverIID);
	}
}

/** A control made from one of the plug-in's view resources, put in a
	container at a frame given in the container's coordinates, hidden, and
	to be observed with protocol, unless it is kInvalidInterfaceID. One
	there already, made by an earlier view of the panel, is kept and observed.
	@param made IN-OUT counts the controls made. */
IControlView* PtsStackView::Make(const WidgetID& containerID, RsrcID rsrcID, const WidgetID& id, const PMRect& frame,
								 const PMIID& protocol, int& made)
{
	if (protocol != kInvalidInterfaceID)
	{
		fAttached.push_back(std::make_pair(id, protocol));
	}
	IControlView* container = this->Find(containerID);
	InterfacePtr<IPanelControlData> panel(container, UseDefaultIID());
	if (panel == nil)
	{
		return nil;
	}
	if (IControlView* there = panel->FindWidget(id))
	{
		return there;
	}
	InterfacePtr<IControlView> view(static_cast<IControlView*>(::CreateObject(::GetDataBase(container),
		RsrcSpec(LocaleSetting::GetLocale(), kPtsPluginID, kViewRsrcType, rsrcID), IID_ICONTROLVIEW)));
	if (view == nil)
	{
		return nil;
	}
	view->SetWidgetID(id);
	view->SetFrame(frame); // in the container's coordinates, as a child's frame is
	view->HideView();
	panel->AddWidget(view);
	made++;
	return view;
}

/** Makes every row's and param's controls, hidden, once: the panel keeps
	them while it lives, and showing a stack shows and labels them. Controls
	are never removed while the panel is open, as one can be in the middle of
	its own click: a dialog's keyboard focus then goes to a deleted widget.
	The list of controls to observe is made every time, as the panel's
	controls may have been made by an earlier view of it. */
void PtsStackView::MakeRowsAndParams()
{
	InterfacePtr<IPanelControlData> rows(this->Find(kPtsRowsWidgetID), UseDefaultIID());
	InterfacePtr<IPanelControlData> params(this->Find(kPtsParamsWidgetID), UseDefaultIID());
	if (rows == nil || params == nil)
	{
		PtsLog("Stack view %p: no %s container\n", this, rows == nil ? "rows" : "params");
		return;
	}
	const int before = rows->Length() + params->Length();
	int made = 0;
	fAttached.clear();
	for (int row = 0; row < kPtsMaxRows; row++)
	{
		const PMReal y = row * kRowHeight;
		this->Make(kPtsRowsWidgetID, kPtsRowCheckRsrcID, RowWidgetID(row, kRowCheck), PMRect(0, y + 2, 18, y + 20),
				   IID_ITRISTATECONTROLDATA, made);
		this->Make(kPtsRowsWidgetID, kPtsNameRsrcID, RowWidgetID(row, kRowName), PMRect(20, y + 3, 170, y + 19),
				   IID_IBOOLEANCONTROLDATA, made);
		const struct { int control; int x0; int x1; const char* label; } buttons[] = {
			{kRowEdit, 172, 214, "Edit"}, {kRowUp, 218, 244, "\xE2\x86\x91"},
			{kRowDown, 246, 272, "\xE2\x86\x93"}, {kRowRemove, 274, 300, "\xC3\x97"}};
		for (const auto& button : buttons)
		{
			IControlView* view = this->Make(kPtsRowsWidgetID, kPtsSmallButtonRsrcID, RowWidgetID(row, button.control),
											PMRect(button.x0, y, button.x1, y + 20), IID_IBOOLEANCONTROLDATA, made);
			SetLabel(view, button.label);
		}
	}
	for (int p = 0; p < kPtsMaxParams; p++)
	{
		const PMReal y = p * kParamHeight;
		const PMRect frame(155, y, 300, y + 20);
		this->Make(kPtsParamsWidgetID, kPtsLabelRsrcID, ParamWidgetID(p, kParamLabel), PMRect(0, y + 3, 150, y + 19),
				   kInvalidInterfaceID, made);
		this->Make(kPtsParamsWidgetID, kPtsEditRsrcID, ParamWidgetID(p, kParamText), frame, IID_ITEXTCONTROLDATA, made);
		this->Make(kPtsParamsWidgetID, kPtsRowCheckRsrcID, ParamWidgetID(p, kParamCheck), frame, IID_ITRISTATECONTROLDATA, made);
		this->Make(kPtsParamsWidgetID, kPtsDropDownRsrcID, ParamWidgetID(p, kParamMenu), frame, IID_ISTRINGLISTCONTROLDATA, made);
	}
	PtsLog("Stack view %p: %d controls there before, %d made, %d to observe\n", this, before, made,
		   static_cast<int>(fAttached.size()));
}

void PtsStackView::FillAddList()
{
	InterfacePtr<IStringListControlData> list(this->Find(kPtsAddListWidgetID), UseDefaultIID());
	InterfacePtr<IDropDownListController> controller(this->Find(kPtsAddListWidgetID), UseDefaultIID());
	if (list == nil || controller == nil)
	{
		return;
	}
	list->Clear(kFalse, kFalse);
	for (const PtsModifierInfo& info : fEditor.GetInfos())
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
void PtsStackView::Rebuild()
{
	const int count = std::min(fEditor.Count(), static_cast<int>(kPtsMaxRows));
	for (int row = 0; row < kPtsMaxRows; row++)
	{
		const bool shown = row < count;
		const PtsModifierInfo* info = shown ? fEditor.InfoOf(row) : nullptr;
		if (shown)
		{
			// The row whose params are shown is marked with a triangle.
			SetLabel(this->Find(RowWidgetID(row, kRowName)), (row == fEditor.GetSelected() ? "\xE2\x96\xB8 " : "") + fEditor.NameOf(row));
			SetChecked(this->Find(RowWidgetID(row, kRowCheck)), fEditor.GetStack()[row].enabled);
		}
		for (int control = kRowCheck; control <= kRowName; control++)
		{
			// Edit only for a modifier with params to edit.
			ShowView(this->Find(RowWidgetID(row, control)), shown && (control != kRowEdit || (info != nullptr && !info->params.empty())));
		}
	}
	IControlView* add = this->Find(kPtsAddButtonWidgetID);
	if (add != nil && add->IsEnabled() != (fEditor.Count() < kPtsMaxRows))
	{
		add->Enable(fEditor.Count() < kPtsMaxRows);
	}
	this->RebuildParams();
}

/** The selected row's params: a label and a control each. */
void PtsStackView::RebuildParams()
{
	const int row = fEditor.GetSelected();
	const PtsModifierInfo* info = fEditor.InfoOf(row);
	const int count = row >= 0 && info != nullptr ? std::min(static_cast<int>(info->params.size()), static_cast<int>(kPtsMaxParams)) : 0;
	if (row < 0)
	{
		this->SetText(kPtsSettingsTitleWidgetID, fEditor.Count() == 0 ? "No modifiers: add one below." : "");
	}
	else if (info == nullptr || info->params.empty())
	{
		this->SetText(kPtsSettingsTitleWidgetID, fEditor.NameOf(row) + (info == nullptr ? ": not a known modifier" : ": no settings"));
	}
	else
	{
		this->SetText(kPtsSettingsTitleWidgetID, info->name + " settings:");
	}
	for (int p = 0; p < kPtsMaxParams; p++)
	{
		int part = -1;
		if (p < count)
		{
			const PtsParamInfo& param = info->params[p];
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
int PtsStackView::RowOf(const WidgetID& id, int* control) const
{
	const int n = static_cast<int>(id.Get()) - static_cast<int>(kPtsRowWidgetBase);
	if (n < 0 || n >= kPtsMaxRows * kPtsRowControls)
	{
		return -1;
	}
	*control = n % kPtsRowControls;
	return n / kPtsRowControls;
}

/** @return the param of a param's control, or -1. */
int PtsStackView::ParamOf(const WidgetID& id) const
{
	const int n = static_cast<int>(id.Get()) - static_cast<int>(kPtsParamWidgetBase);
	return n >= 0 && n < kParamParts * kPtsMaxParams && n % kParamParts != kParamLabel ? n / kParamParts : -1;
}

const PtsParamInfo* PtsStackView::ParamInfoOf(int param) const
{
	const PtsModifierInfo* info = fEditor.InfoOf(fEditor.GetSelected());
	return info != nullptr && param >= 0 && param < static_cast<int>(info->params.size()) ? &info->params[param] : nullptr;
}

PtsStackView::Result PtsStackView::Clicked(const WidgetID& id)
{
	if (id == kPtsAddButtonWidgetID)
	{
		InterfacePtr<IDropDownListController> controller(this->Find(kPtsAddListWidgetID), UseDefaultIID());
		const int chosen = controller != nil ? controller->GetSelected() : -1;
		if (chosen < 0 || chosen >= static_cast<int>(fEditor.GetInfos().size()) || fEditor.Count() >= kPtsMaxRows)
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
	case kRowName:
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

PtsStackView::Result PtsStackView::Toggled(const WidgetID& id, bool on)
{
	int control = 0;
	const int row = this->RowOf(id, &control);
	if (row >= 0 && control == kRowCheck)
	{
		fEditor.SetEnabled(row, on);
		return kChanged;
	}
	const PtsParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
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
PtsStackView::Result PtsStackView::ParamChanged(const WidgetID& id, const std::string& text)
{
	const PtsParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
	if (param == nullptr)
	{
		return kNotHandled;
	}
	std::string error;
	if (!fEditor.SetParam(fEditor.GetSelected(), param->key, text, error))
	{
		this->SetText(kPtsMessageWidgetID, error);
		return kHandled;
	}
	return kChanged;
}

/** A number param's field, a step up or down: its text set, and taken as typed. */
PtsStackView::Result PtsStackView::Nudged(IControlView* view, PtsNudge& nudge)
{
	const WidgetID id = view != nil ? view->GetWidgetID() : kInvalidWidgetID;
	const PtsParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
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

PtsStackView::Result PtsStackView::Chose(const WidgetID& id, IControlView* view)
{
	const PtsParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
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

std::string PtsStackOfStyle(IDataBase* db, UID styleUID, std::string* from)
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
			attributes->QueryByClassID(kPtsModifiersAttrBoss, IID_ITEXTATTRWIDESTRING)));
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

std::string PtsNormalStack(const std::string& json)
{
	std::vector<PtsModifierUse> stack;
	std::string error;
	return !json.empty() && PtsParseModifierStack(json, stack, error) ? PtsStackText(stack) : json;
}

// End, PtsStackView.cpp.
