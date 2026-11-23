//========================================================================================
//
//  A modifier stack's rows and params, in a panel's widgets.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>

// Interface includes:
#include "IBooleanControlData.h"
#include "IControlView.h"
#include "ICounterControlData.h"
#include "IDropDownListController.h"
#include "IEventHandler.h"
#include "IIdleTask.h"
#include "IKeyFocusHandler.h"
#include "IObserver.h"
#include "IPanelControlData.h"
#include "IStringListControlData.h"
#include "ISubject.h"
#include "IStyleInfo.h"
#include "ITextAttrClassID.h"
#include "ITextValue.h"
#include "ITextAttributes.h"
#include "ITextAttrWideString.h"
#include "ITextControlData.h"
#include "ITreeViewController.h"
#include "ITreeViewMgr.h"
#include "ITriStateControlData.h"
#include "IWidgetParent.h"

// General includes:
#include "CoreResTypes.h"
#include "CreateObject.h"
#include "LocaleSetting.h"
#include "RsrcSpec.h"
#include "StringUtils.h"
#include "TextID.h"

// Project includes:
#include "TextAttrID.h"

#include "PtsID.h"
#include "PtsLog.h"
#include "PtsParagraphSettings.h"
#include "PtsRowsTree.h"
#include "PtsStackView.h"

namespace
{
	const PMReal kParamHeight(24.0);
	/** The parts of a param: its label, and a control for each type, of
		which one is shown: a length's and a type size's are InDesign's
		measure fields, in the document's units. */
	enum ParamPart { kParamLabel, kParamText, kParamCheck, kParamMenu, kParamLength, kParamSize, kParamParts };

	/** A measure field's value, in points, as a param's text: to a
		thousandth of a point, which a value typed in other units is
		rounded to, without trailing zeros. */
	std::string PointsText(PMReal points)
	{
		char text[32];
		std::snprintf(text, sizeof text, "%.3f", ::ToDouble(points));
		std::string out(text);
		while (!out.empty() && out.back() == '0')
		{
			out.pop_back();
		}
		if (!out.empty() && out.back() == '.')
		{
			out.pop_back();
		}
		return out == "-0" ? "0" : out;
	}

	bool IsMeasure(int part)
	{
		return part == kParamLength || part == kParamSize;
	}

	PMString Untranslated(const std::string& utf8)
	{
		PMString text;
		text.SetUTF8String(utf8);
		text.SetTranslatable(kFalse);
		return text;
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

	/** The views there are, and those whose rows are to be shown once InDesign is idle. */
	std::set<PtsStackView*>& LiveViews()
	{
		static std::set<PtsStackView*> views;
		return views;
	}

	std::set<PtsStackView*>& PendingViews()
	{
		static std::set<PtsStackView*> views;
		return views;
	}

	NodeID RowNode(int row)
	{
		return NodeID(PtsRowNodeID::Create(row));
	}

	/** Takes the keyboard focus from a row's control, which a click gives
		it, to the rows' tree view, before the tree deletes a node's widget:
		focus left on a deleted widget crashed InDesign at the next click on
		another control, in DVHostedWidgetView::KeyfocusChangeCallback.
		@return what the focus was on: "none", "elsewhere", "moved" or "not moved". */
	const char* TakeRowFocus(IControlView* tree)
	{
		InterfacePtr<IEventHandler> treeHandler(tree, UseDefaultIID());
		InterfacePtr<IKeyFocusHandler> focus(treeHandler != nil ? QueryKeyFocusHandler(treeHandler) : nil);
		IEventHandler* target = focus != nil ? focus->GetCurrentTargetEventHandler() : nil; // not AddRef'd
		if (target == nil)
		{
			return "none";
		}
		if (target == treeHandler.get())
		{
			return "elsewhere";
		}
		InterfacePtr<IWidgetParent> parent(target, UseDefaultIID());
		InterfacePtr<IPtsRowsData> rows(parent != nil ? static_cast<IPtsRowsData*>(parent->QueryParentFor(IID_IPTSROWSDATA)) : nil);
		InterfacePtr<IControlView> rowsView(rows, UseDefaultIID());
		if (rowsView == nil || rowsView.get() != tree)
		{
			return "elsewhere";
		}
		if (focus->SetCurrentTargetEventHandler(treeHandler, kFalse) || focus->SetCurrentTargetEventHandler(nil, kFalse))
		{
			return "moved";
		}
		return "not moved";
	}
}

PtsStackView::PtsStackView(IPMUnknown* panel, IObserver* observer, const PMIID& observerIID)
: fPanel(panel), fObserver(observer), fObserverIID(observerIID)
{
	PtsLog("Stack view %p: made, panel %p, observer %p\n", this, fPanel, fObserver);
	LiveViews().insert(this);
}

PtsStackView::~PtsStackView()
{
	PtsLog("Stack view %p: deleted\n", this);
	LiveViews().erase(this);
	PendingViews().erase(this);
}

void PtsStackView::Attach()
{
	fEditor.SetInfos(PtsModifierInfos());
	this->FillAddList();
	this->MakeParams();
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
		if (view != nil && view->IsEnabled() != enable)
		{
			view->Enable(enable);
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
	else if (protocol == IID_ITEXTCONTROLDATA && change == kTextChangeStateMessage && IsMeasure(this->PartOf(id)))
	{
		result = this->MeasureChanged(view);
	}
	else if (protocol == IID_ITEXTCONTROLDATA && change == kTextChangeStateMessage)
	{
		InterfacePtr<ITextControlData> text(view, UseDefaultIID());
		result = this->ParamChanged(id, text != nil ? text->GetString().GetUTF8String() : std::string());
	}
	else if (protocol == IID_ICOUNTERCONTROLDATA && change == kCounterChangeStateMessage && id == kPtsParamsScrollWidgetID)
	{
		InterfacePtr<ICounterControlData> counter(view, UseDefaultIID());
		if (counter != nil && counter->GetValue() != fParamTop)
		{
			fParamTop = counter->GetValue();
			this->RebuildParams();
		}
		result = kHandled;
	}
	else if (protocol == IID_ISTRINGLISTCONTROLDATA && change == kPopupChangeStateMessage)
	{
		result = this->Chose(id, view);
	}
	else if (protocol == IID_IPTSROWACTION && change == kPtsRowActionMessage && data != nil)
	{
		result = this->RowAction(*static_cast<PtsRowAction*>(data));
	}
	else if (protocol == IID_ITREEVIEWCONTROLLER && (change == kListSelectionChangedMessage || change == kListSelectionChangedByUserMessage))
	{
		result = fRefreshing ? kHandled : this->SelectionChanged(view);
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

/** A control's name in the log: the Add button, the rows, a param's part, or its widget ID. */
std::string PtsStackView::Describe(const WidgetID& id) const
{
	static const char* const kParamNames[] = {"label", "field", "checkbox", "menu", "length field", "size field"};
	char text[64];
	const int n = static_cast<int>(id.Get()) - static_cast<int>(kPtsParamWidgetBase);
	if (id == kPtsAddButtonWidgetID)
	{
		return "Add";
	}
	if (id == kPtsRowsWidgetID)
	{
		return "rows";
	}
	if (id == kPtsParamsScrollWidgetID)
	{
		return "params' scroll bar";
	}
	if (n >= 0 && n < kParamParts * kPtsMaxParams)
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

/** Makes every param's controls, hidden, once: the panel keeps them while
	it lives, and showing a stack shows and labels them. Controls are never
	removed while the panel is open, as one can be in the middle of its own
	click: a dialog's keyboard focus then goes to a deleted widget. The list
	of controls to observe is made every time, as the panel's controls may
	have been made by an earlier view of it; the rows' tree view is
	observed for its selection and its rows' clicks. */
void PtsStackView::MakeParams()
{
	InterfacePtr<IPanelControlData> params(this->Find(kPtsParamsWidgetID), UseDefaultIID());
	fAttached.clear();
	fAttached.push_back(std::make_pair(kPtsRowsWidgetID, PMIID(IID_ITREEVIEWCONTROLLER)));
	fAttached.push_back(std::make_pair(kPtsRowsWidgetID, PMIID(IID_IPTSROWACTION)));
	if (params == nil)
	{
		PtsLog("Stack view %p: no params container\n", this);
		return;
	}
	const int before = params->Length();
	int made = 0;
	for (int p = 0; p < kPtsMaxParams; p++)
	{
		const PMReal y = p * kParamHeight;
		const PMRect frame(155, y, 282, y + 20); // the scroll bar's to their right
		this->Make(kPtsParamsWidgetID, kPtsLabelRsrcID, ParamWidgetID(p, kParamLabel), PMRect(0, y + 3, 150, y + 19),
				   kInvalidInterfaceID, made);
		this->Make(kPtsParamsWidgetID, kPtsEditRsrcID, ParamWidgetID(p, kParamText), frame, IID_ITEXTCONTROLDATA, made);
		this->Make(kPtsParamsWidgetID, kPtsRowCheckRsrcID, ParamWidgetID(p, kParamCheck), frame, IID_ITRISTATECONTROLDATA, made);
		this->Make(kPtsParamsWidgetID, kPtsDropDownRsrcID, ParamWidgetID(p, kParamMenu), frame, IID_ISTRINGLISTCONTROLDATA, made);
		this->Make(kPtsParamsWidgetID, kPtsLengthRsrcID, ParamWidgetID(p, kParamLength), frame, IID_ITEXTCONTROLDATA, made);
		this->Make(kPtsParamsWidgetID, kPtsSizeRsrcID, ParamWidgetID(p, kParamSize), frame, IID_ITEXTCONTROLDATA, made);
	}
	this->Make(kPtsParamsWidgetID, kPtsScrollRsrcID, kPtsParamsScrollWidgetID,
			   PMRect(287, 0, 300, kPtsMaxParams * kParamHeight - 4), IID_ICOUNTERCONTROLDATA, made);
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

/** Shows the selected row's params now, and the rows once InDesign is idle. */
void PtsStackView::Rebuild()
{
	this->RebuildParams();
	PendingViews().insert(this);
	InterfacePtr<IIdleTask> refresher(GetExecutionContextSession(), IID_IPTSROWSREFRESHER);
	if (refresher != nil)
	{
		refresher->InstallTask(0);
	}
	else
	{
		PtsLog("Stack view %p: no rows refresher\n", this);
	}
}

void PtsStackView::RefreshPending()
{
	std::set<PtsStackView*> pending;
	pending.swap(PendingViews());
	for (PtsStackView* view : pending)
	{
		if (LiveViews().count(view) > 0)
		{
			view->RefreshRows();
		}
	}
}

/** Shows the editor's rows in the tree view, as few of its node widgets
	deleted and made as can be: a node is a row by its index, so the nodes
	past the stack's end go, those up to it are shown again, and the tree
	keeps where it is scrolled to. A row's control the keyboard focus is
	on gives it up first (TakeRowFocus). Then selects the row whose params are
	shown, and scrolls to fReveal. */
void PtsStackView::RefreshRows()
{
	IControlView* tree = this->Find(kPtsRowsWidgetID);
	InterfacePtr<IPtsRowsData> data(tree, UseDefaultIID());
	InterfacePtr<ITreeViewMgr> manager(tree, UseDefaultIID());
	InterfacePtr<ITreeViewController> controller(tree, UseDefaultIID());
	if (data == nil || manager == nil || controller == nil)
	{
		PtsLog("Stack view %p: no rows tree view\n", this);
		return;
	}
	std::vector<PtsRowShown> rows(fEditor.Count());
	for (int row = 0; row < fEditor.Count(); row++)
	{
		rows[row].name = fEditor.NameOf(row);
		rows[row].enabled = fEditor.GetStack()[row].enabled;
	}
	const int before = static_cast<int>(data->Get().size());
	const int after = static_cast<int>(rows.size());
	fRefreshing = true;
	const char* focus = TakeRowFocus(tree);
	if (before == 0 || after == 0)
	{
		data->Set(rows);
		manager->ChangeRoot(kTrue);
	}
	else
	{
		for (int row = before - 1; row >= after; row--)
		{
			manager->BeforeNodeDeleted(RowNode(row));
		}
		data->Set(rows);
		for (int row = before; row < after; row++)
		{
			manager->NodeAdded(RowNode(row));
		}
		for (int row = 0; row < std::min(before, after); row++)
		{
			manager->NodeChanged(RowNode(row));
		}
	}
	const int selected = fEditor.GetSelected();
	controller->DeselectAll(kFalse, kTrue);
	if (selected >= 0 && selected < after)
	{
		controller->Select(RowNode(selected), kFalse, kTrue);
	}
	if (fReveal >= 0 && fReveal < after)
	{
		manager->ScrollToNode(RowNode(fReveal), ITreeViewMgr::eScrollIntoView);
	}
	fReveal = -1;
	fRefreshing = false;
	PtsLog("Stack view %p: rows shown, %d before, %d now, row %d selected; keyboard focus %s\n", this, before, after, selected, focus);
}

/** The selected row's params: a label and a control each, kPtsMaxParams
	from fParamTop, and the scroll bar when it has more. */
void PtsStackView::RebuildParams()
{
	const int row = fEditor.GetSelected();
	const PtsModifierInfo* info = fEditor.InfoOf(row);
	const int total = row >= 0 && info != nullptr ? static_cast<int>(info->params.size()) : 0;
	const int hidden = std::max(total - static_cast<int>(kPtsMaxParams), 0);
	if (row != fParamTopRow)
	{
		fParamTop = 0;
		fParamTopRow = row;
	}
	fParamTop = std::min(std::max(fParamTop, 0), hidden);
	const int count = std::min(total - fParamTop, static_cast<int>(kPtsMaxParams));
	IControlView* scroll = this->Find(kPtsParamsScrollWidgetID);
	InterfacePtr<ICounterControlData> counter(scroll, UseDefaultIID());
	if (counter != nil)
	{
		counter->SetMinimum(0);
		counter->SetMaximum(hidden);
		// A page of one param: a scroll bar whose range is less than a
		// page hides itself (Nov 23, 2026: shown for 7 params hidden, not 2).
		counter->SetPageSize(1);
		counter->SetIncrementMultiple(1);
		counter->SetValue(fParamTop, kTrue, kFalse);
	}
	ShowView(scroll, hidden > 0);
	if (scroll != nil)
	{
		const PMRect frame = scroll->GetFrame();
		PtsLog("Stack view %p: params %d to %d of %d; scroll bar shown %d, visible %d, enabled %d, frame %g %g %g %g, "
			   "value %d of %d to %d\n", this, fParamTop, fParamTop + count, total, scroll->GetVisibleState() != kFalse,
			   scroll->IsVisible() != kFalse, scroll->IsEnabled() != kFalse, ::ToDouble(frame.Left()), ::ToDouble(frame.Top()),
			   ::ToDouble(frame.Right()), ::ToDouble(frame.Bottom()), counter != nil ? counter->GetValue() : -1,
			   counter != nil ? counter->GetMinimum() : -1, counter != nil ? counter->GetMaximum() : -1);
	}
	else
	{
		PtsLog("Stack view %p: params %d to %d of %d; no scroll bar\n", this, fParamTop, fParamTop + count, total);
	}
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
			const PtsParamInfo& param = info->params[fParamTop + p];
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
			else if (!param.unit.empty())
			{
				part = param.unit == "size" ? kParamSize : kParamLength;
				InterfacePtr<ITextValue> measure(this->Find(ParamWidgetID(p, part)), UseDefaultIID());
				if (measure != nil)
				{
					measure->SetTextFromValue(PMReal(std::atof(value.c_str())), kTrue, kFalse);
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

/** @return which part of its param a param's control is, or -1. */
int PtsStackView::PartOf(const WidgetID& id) const
{
	const int n = static_cast<int>(id.Get()) - static_cast<int>(kPtsParamWidgetBase);
	return n >= 0 && n < kParamParts * kPtsMaxParams ? n % kParamParts : -1;
}

/** @return the param of a param's control, or -1: the one it shows, scrolled to. */
int PtsStackView::ParamOf(const WidgetID& id) const
{
	const int n = static_cast<int>(id.Get()) - static_cast<int>(kPtsParamWidgetBase);
	return n >= 0 && n < kParamParts * kPtsMaxParams && n % kParamParts != kParamLabel ? fParamTop + n / kParamParts : -1;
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
		if (chosen < 0 || chosen >= static_cast<int>(fEditor.GetInfos().size()))
		{
			return kHandled;
		}
		fEditor.Add(fEditor.GetInfos()[chosen].id);
		fReveal = fEditor.Count() - 1;
		this->Rebuild();
		return kChanged;
	}
	return kNotHandled;
}

/** A click on a row's checkbox or button. A row's widget isn't deleted
	here, as the click is still being handled: the rows are shown once
	InDesign is idle (Rebuild). */
PtsStackView::Result PtsStackView::RowAction(const PtsRowAction& action)
{
	const int row = action.row;
	if (row < 0 || row >= fEditor.Count())
	{
		return kHandled; // a row since removed
	}
	if (action.control == kPtsRowCheckWidgetID)
	{
		fEditor.SetEnabled(row, action.on);
	}
	else if (action.control == kPtsRowUpWidgetID && row > 0)
	{
		fEditor.Move(row, -1);
		fReveal = row - 1;
	}
	else if (action.control == kPtsRowDownWidgetID && row + 1 < fEditor.Count())
	{
		fEditor.Move(row, +1);
		fReveal = row + 1;
	}
	else if (action.control == kPtsRowRemoveWidgetID)
	{
		fEditor.Remove(row);
	}
	else
	{
		return kHandled;
	}
	PtsLog("Stack view %p: row %d, control 0x%X\n", this, row, static_cast<unsigned>(action.control.Get()));
	this->Rebuild();
	return kChanged;
}

/** A row selected in the tree view: its params are shown. Not an edit. A
	click that leaves none selected selects the row shown again. */
PtsStackView::Result PtsStackView::SelectionChanged(IControlView* tree)
{
	InterfacePtr<ITreeViewController> controller(tree, UseDefaultIID());
	if (tree == nil || tree->GetWidgetID() != kPtsRowsWidgetID || controller == nil)
	{
		return kNotHandled;
	}
	NodeIDList selected;
	controller->GetSelectedItems(selected);
	int row = -1;
	if (!selected.empty())
	{
		TreeNodePtr<PtsRowNodeID> node(selected[0]);
		row = node != nil ? node->Row() : -1;
	}
	if (row < 0 || row >= fEditor.Count())
	{
		this->Rebuild();
		return kHandled;
	}
	if (row != fEditor.GetSelected())
	{
		fEditor.Select(row);
		this->RebuildParams();
	}
	return kHandled;
}

PtsStackView::Result PtsStackView::Toggled(const WidgetID& id, bool on)
{
	const PtsParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
	if (param == nullptr)
	{
		return kNotHandled;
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

/** A length's or size's measure field, committed: its value, in points,
	whatever units were typed, then shown again in the document's units. */
PtsStackView::Result PtsStackView::MeasureChanged(IControlView* view)
{
	const WidgetID id = view != nil ? view->GetWidgetID() : kInvalidWidgetID;
	const PtsParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
	InterfacePtr<ITextValue> measure(view, UseDefaultIID());
	if (param == nullptr || measure == nil)
	{
		return kNotHandled;
	}
	bool16 error = kFalse;
	bool16 blank = kFalse;
	const PMReal points = measure->GetTextAsValue(&error, &blank);
	if (error || blank)
	{
		this->SetText(kPtsMessageWidgetID, param->label + ": not a measurement");
		return kHandled;
	}
	const std::string text = PointsText(points);
	const Result result = this->ParamChanged(id, text);
	if (result == kChanged)
	{
		measure->SetTextFromValue(PMReal(std::atof(text.c_str())), kTrue, kFalse);
	}
	return result;
}

/** A number param's field, a step up or down: its text set, and taken as
	typed. A measure field steps in points, by the param's step. */
PtsStackView::Result PtsStackView::Nudged(IControlView* view, PtsNudge& nudge)
{
	const WidgetID id = view != nil ? view->GetWidgetID() : kInvalidWidgetID;
	const PtsParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
	InterfacePtr<ITextControlData> text(view, UseDefaultIID());
	if (param == nullptr || text == nil)
	{
		return kNotHandled;
	}
	if (IsMeasure(this->PartOf(id)))
	{
		InterfacePtr<ITextValue> measure(view, UseDefaultIID());
		bool16 error = kFalse;
		const PMReal points = measure != nil ? measure->GetTextAsValue(&error) : PMReal(0);
		const std::string from = measure != nil && !error ? PointsText(points) : std::string();
		const std::string next = fEditor.Nudged(fEditor.GetSelected(), param->key, from, nudge.steps);
		if (next.empty() || measure == nil)
		{
			return kNotHandled;
		}
		nudge.handled = true;
		measure->SetTextFromValue(PMReal(std::atof(next.c_str())), kTrue, kFalse);
		return this->ParamChanged(id, next);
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

ClassID PtsComposerOfStyle(IDataBase* db, UID styleUID)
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
		InterfacePtr<const ITextAttrClassID> composer(static_cast<const ITextAttrClassID*>(
			attributes->QueryByClassID(kTextAttrComposerBoss, IID_ITEXTATTRCLASSID)));
		if (composer != nil)
		{
			return composer->GetClassData();
		}
		const UID basedOn = styleInfo->GetBasedOn();
		styleUID = basedOn != styleUID ? basedOn : kInvalidUID;
	}
	return kInvalidClass;
}

bool16 PtsIsPublicComposer(const ClassID& composer)
{
	return composer == kPtsParagraphComposerBoss || composer == kPtsSingleLineComposerBoss;
}

std::string PtsComposerWarning(bool16 hasModifiers, const std::vector<ClassID>& composers, bool16 style)
{
	if (!hasModifiers)
	{
		return std::string();
	}
	const size_t public_ = std::count_if(composers.begin(), composers.end(), PtsIsPublicComposer);
	if (!composers.empty() && public_ == composers.size())
	{
		return std::string();
	}
	// Justification is where the composer is chosen, in a style and in the Paragraph panel's menu.
	const std::string whose = style ? "the style's" : public_ > 0 ? "some paragraphs'" : "the paragraph's";
	return "\xE2\x9A\xA0 Change " + whose + " composer to Public Paragraph Composer for modifiers to apply.";
}

std::string PtsNormalStack(const std::string& json)
{
	std::vector<PtsModifierUse> stack;
	std::string error;
	return !json.empty() && PtsParseModifierStack(json, stack, error) ? PtsStackText(stack) : json;
}

// End, PtsStackView.cpp.
