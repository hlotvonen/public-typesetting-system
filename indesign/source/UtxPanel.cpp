//========================================================================================
//
//  The Untext panel: the selected text's modifier stack, to edit.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

// Interface includes:
#include "IBooleanControlData.h"
#include "IControlView.h"
#include "IDropDownListController.h"
#include "IPanelControlData.h"
#include "ISelectionManager.h"
#include "ISelectionMessages.h"
#include "IStringListControlData.h"
#include "IStyleInfo.h"
#include "IStyleUtils.h"
#include "ISubject.h"
#include "ITextAttributeSuite.h"
#include "ITextAttrWideString.h"
#include "ITextControlData.h"
#include "ITriStateControlData.h"

// General includes:
#include "CmdUtils.h"
#include "CoreResTypes.h"
#include "CreateObject.h"
#include "LocaleSetting.h"
#include "RsrcSpec.h"
#include "SelectionObserver.h"
#include "StringUtils.h"
#include "Utils.h"
#include "WideString.h"

// Project includes:
#include "UtxID.h"
#include "UtxModifierUse.h"
#include "UtxParagraphSettings.h"
#include "UtxStackEditor.h"

namespace
{
	/** Row heights, and the parts of a row: its checkbox (on, and its name),
		then buttons to see its params, move it up and down, and remove it. */
	const PMReal kRowHeight(22.0);
	const PMReal kParamHeight(24.0);
	enum RowControl { kRowCheck, kRowEdit, kRowUp, kRowDown, kRowRemove };

	/** The panel's own buttons. */
	const WidgetID kButtons[] = {kUtxApplyStyleWidgetID, kUtxApplyParagraphsWidgetID, kUtxAddButtonWidgetID, kUtxRevertWidgetID};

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
		return WidgetID(kUtxParamWidgetBase + 2 * param + part);
	}
}

/** The Untext panel's observer: shows the selected text's modifier stack
	(its Untext modifiers attribute, UtxModifiersAttr.cpp), a row for each
	modifier, and the selected row's params; and applies the edited stack to
	the selection's paragraph style or, as an override, to its paragraphs.
	The stack is edited in a UtxStackEditor. Edits stay until they are
	applied or reverted, also while other text is selected, so they can be
	applied to it. Through ITextAttributeSuite on the active selection and
	IStyleUtils's edit style command, so both can be undone.
*/
class UtxPanelObserver : public ActiveSelectionObserver
{
public:
	UtxPanelObserver(IPMUnknown* boss) : ActiveSelectionObserver(boss)
	{
	}

	virtual void AutoAttach()
	{
		ActiveSelectionObserver::AutoAttach();
		fEditor.SetInfos(UtxModifierInfos());
		this->FillAddList();
		for (const WidgetID id : kButtons)
		{
			this->Attach(this->Find(id), IID_IBOOLEANCONTROLDATA);
		}
		this->Load();
	}

	virtual void AutoDetach()
	{
		this->DetachAll();
		for (const WidgetID id : kButtons)
		{
			this->Detach(this->Find(id), IID_IBOOLEANCONTROLDATA);
		}
		ActiveSelectionObserver::AutoDetach();
	}

	virtual void Update(const ClassID& change, ISubject* subject, const PMIID& protocol, void* data)
	{
		InterfacePtr<IControlView> view(subject, UseDefaultIID());
		const WidgetID id = view != nil ? view->GetWidgetID() : kInvalidWidgetID;
		if (protocol == IID_IBOOLEANCONTROLDATA && change == kTrueStateMessage)
		{
			this->Clicked(id);
		}
		else if (protocol == IID_ITRISTATECONTROLDATA && (change == kTrueStateMessage || change == kFalseStateMessage))
		{
			this->Toggled(id, change == kTrueStateMessage);
		}
		else if (protocol == IID_ITEXTCONTROLDATA && change == kTextChangeStateMessage)
		{
			InterfacePtr<ITextControlData> text(view, UseDefaultIID());
			this->ParamChanged(id, text != nil ? text->GetString().GetUTF8String() : std::string());
		}
		else if (protocol == IID_ISTRINGLISTCONTROLDATA && change == kPopupChangeStateMessage)
		{
			this->Chose(id, view);
		}
		else
		{
			ActiveSelectionObserver::Update(change, subject, protocol, data);
		}
	}

protected:
	virtual void HandleSelectionChanged(const ISelectionMessage* message)
	{
		if (!fEdited)
		{
			this->Load();
		}
		else
		{
			this->ShowStyle();
		}
	}

	virtual void HandleSelectionAttributeChanged(const ISelectionMessage* message)
	{
		if (message != nil && message->WasSuiteAffected(ITextAttributeSuite::kDefaultIID) && !fEdited)
		{
			this->Load();
		}
	}

private:
	// ----- Widgets

	IControlView* Find(const WidgetID& id) const
	{
		InterfacePtr<IPanelControlData> panel(this, UseDefaultIID());
		return panel != nil ? panel->FindWidget(id) : nil;
	}

	void Attach(IControlView* view, const PMIID& protocol)
	{
		InterfacePtr<ISubject> subject(view, UseDefaultIID());
		if (subject != nil && !subject->IsAttached(this, protocol))
		{
			subject->AttachObserver(this, protocol);
		}
	}

	void Detach(IControlView* view, const PMIID& protocol)
	{
		InterfacePtr<ISubject> subject(view, UseDefaultIID());
		if (subject != nil && subject->IsAttached(this, protocol))
		{
			subject->DetachObserver(this, protocol);
		}
	}

	void SetText(const WidgetID& id, const std::string& utf8)
	{
		InterfacePtr<ITextControlData> text(this->Find(id), UseDefaultIID());
		if (text != nil)
		{
			text->SetString(Untranslated(utf8), kTrue, kFalse);
		}
	}

	void Enable(const WidgetID& id, bool16 enable)
	{
		IControlView* view = this->Find(id);
		if (view != nil && view->IsEnabled() != enable)
		{
			view->Enable(enable);
		}
	}

	/** A control made from one of the panel's view resources, put in a
		container at a frame given in the container's coordinates, and
		observed with protocol, unless it is kInvalidInterfaceID. */
	IControlView* Make(const WidgetID& containerID, RsrcID rsrcID, const WidgetID& id, const PMRect& frame,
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
		panel->AddWidget(view);
		if (protocol != kInvalidInterfaceID)
		{
			this->Attach(view, protocol);
			fAttached.push_back(std::make_pair(id, protocol));
		}
		return view;
	}

	/** Detaches from the rows' and params' controls, and removes them. */
	void DetachAll()
	{
		for (const std::pair<WidgetID, PMIID>& attached : fAttached)
		{
			this->Detach(this->Find(attached.first), attached.second);
		}
		fAttached.clear();
		for (const WidgetID container : {kUtxRowsWidgetID, kUtxParamsWidgetID})
		{
			InterfacePtr<IPanelControlData> panel(this->Find(container), UseDefaultIID());
			if (panel != nil)
			{
				while (panel->Length() > 0)
				{
					panel->RemoveWidget(panel->Length() - 1, kTrue, kTrue);
				}
			}
		}
	}

	void FillAddList()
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

	// ----- Showing the stack

	ITextAttributeSuite* QuerySuite() const
	{
		if (fCurrentSelection == nil)
		{
			return nil;
		}
		InterfacePtr<ITextAttributeSuite> suite(fCurrentSelection, UseDefaultIID());
		return suite != nil && suite->CanQueryAttributes() ? suite.forget() : nil;
	}

	/** The selection's paragraph style, if it has one only. */
	UID StyleOf(ITextAttributeSuite* suite) const
	{
		return suite->CountParagraphStyles() == 1 ? suite->GetNthParagraphStyle(0) : kInvalidUID;
	}

	void ShowStyle()
	{
		InterfacePtr<ITextAttributeSuite> suite(this->QuerySuite());
		if (suite == nil)
		{
			this->SetText(kUtxStyleNameWidgetID, "Select text to see its modifiers");
			return;
		}
		std::string style = "Several paragraph styles";
		const UID styleUID = this->StyleOf(suite);
		InterfacePtr<IStyleInfo> styleInfo(fCurrentSelection->GetDataBase(), styleUID, UseDefaultIID());
		if (styleUID != kInvalidUID && styleInfo != nil)
		{
			style = "Paragraph style: " + styleInfo->GetName().GetUTF8String();
		}
		this->SetText(kUtxStyleNameWidgetID, style);
	}

	/** Shows the selection's stack, not edited. */
	void Load()
	{
		fEdited = false;
		this->ShowStyle();
		InterfacePtr<ITextAttributeSuite> suite(this->QuerySuite());
		std::vector<UtxModifierUse> stack;
		std::string message;
		if (suite != nil && suite->CountAttributes(kUtxModifiersAttrBoss) > 1)
		{
			message = "The selected paragraphs have different modifiers.";
		}
		else if (suite != nil)
		{
			std::string json;
			InterfacePtr<const ITextAttrWideString> value(static_cast<const ITextAttrWideString*>(
				suite->QueryAttributeN(0, kUtxModifiersAttrBoss, IID_ITEXTATTRWIDESTRING)));
			if (value != nil)
			{
				StringUtils::ConvertWideStringToUTF8(value->GetString(), json);
			}
			std::string error;
			if (json.empty())
			{
				message = "Not set: InDesign's alignment.";
			}
			else if (!UtxParseModifierStack(json, stack, error))
			{
				message = "Can't be read: " + error;
			}
		}
		fEditor.SetStack(stack);
		this->Rebuild();
		this->SetText(kUtxMessageWidgetID, message);
		const bool16 enable = suite != nil;
		for (const WidgetID id : kButtons)
		{
			this->Enable(id, enable);
		}
		this->Enable(kUtxAddListWidgetID, enable);
		this->Enable(kUtxAddButtonWidgetID, enable && fEditor.Count() < kUtxMaxRows);
	}

	/** Makes the rows and the selected row's params again, from the editor. */
	void Rebuild()
	{
		this->DetachAll();
		const int count = std::min(fEditor.Count(), static_cast<int>(kUtxMaxRows));
		for (int row = 0; row < count; row++)
		{
			const PMReal y = row * kRowHeight;
			const bool selected = row == fEditor.GetSelected();
			IControlView* check = this->Make(kUtxRowsWidgetID, kUtxRowCheckRsrcID, RowWidgetID(row, kRowCheck),
											 PMRect(0, y + 2, 170, y + 20), IID_ITRISTATECONTROLDATA);
			// The row whose params are shown is marked with a triangle.
			this->SetLabel(check, (selected ? "\xE2\x96\xB8 " : "") + fEditor.NameOf(row));
			this->SetChecked(check, fEditor.GetStack()[row].enabled);
			const struct { int control; int x0; int x1; const char* label; } buttons[] = {
				{kRowEdit, 172, 214, "Edit"}, {kRowUp, 218, 244, "\xE2\x86\x91"},
				{kRowDown, 246, 272, "\xE2\x86\x93"}, {kRowRemove, 274, 300, "\xC3\x97"}};
			for (const auto& button : buttons)
			{
				IControlView* view = this->Make(kUtxRowsWidgetID, kUtxSmallButtonRsrcID, RowWidgetID(row, button.control),
												PMRect(button.x0, y, button.x1, y + 20), IID_IBOOLEANCONTROLDATA);
				this->SetLabel(view, button.label);
			}
		}
		this->Enable(kUtxAddButtonWidgetID, fEditor.Count() < kUtxMaxRows);
		this->RebuildParams();
	}

	/** The selected row's params: a label and a control each. */
	void RebuildParams()
	{
		const int row = fEditor.GetSelected();
		const UtxModifierInfo* info = fEditor.InfoOf(row);
		if (row < 0)
		{
			this->SetText(kUtxSettingsTitleWidgetID, fEditor.Count() == 0 ? "No modifiers: add one below." : "");
			return;
		}
		if (info == nullptr || info->params.empty())
		{
			this->SetText(kUtxSettingsTitleWidgetID, fEditor.NameOf(row) + (info == nullptr ? ": not a known modifier" : ": no settings"));
			return;
		}
		this->SetText(kUtxSettingsTitleWidgetID, info->name + " settings:");
		const int count = std::min(static_cast<int>(info->params.size()), static_cast<int>(kUtxMaxParams));
		for (int p = 0; p < count; p++)
		{
			const UtxParamInfo& param = info->params[p];
			const PMReal y = p * kParamHeight;
			IControlView* label = this->Make(kUtxParamsWidgetID, kUtxLabelRsrcID, ParamWidgetID(p, 0),
											 PMRect(0, y + 3, 150, y + 19), kInvalidInterfaceID);
			this->SetLabel(label, param.label);
			const std::string value = fEditor.GetParam(row, param.key);
			const PMRect frame(155, y, 300, y + 20);
			if (param.type == "boolean")
			{
				IControlView* check = this->Make(kUtxParamsWidgetID, kUtxRowCheckRsrcID, ParamWidgetID(p, 1), frame, IID_ITRISTATECONTROLDATA);
				this->SetChecked(check, value == "true");
			}
			else if (param.type == "select")
			{
				IControlView* drop = this->Make(kUtxParamsWidgetID, kUtxDropDownRsrcID, ParamWidgetID(p, 1), frame, IID_ISTRINGLISTCONTROLDATA);
				InterfacePtr<IStringListControlData> list(drop, UseDefaultIID());
				InterfacePtr<IDropDownListController> controller(drop, UseDefaultIID());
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
				IControlView* edit = this->Make(kUtxParamsWidgetID, kUtxEditRsrcID, ParamWidgetID(p, 1), frame, IID_ITEXTCONTROLDATA);
				this->SetLabel(edit, value);
			}
		}
	}

	// ----- Changes

	void Edited()
	{
		fEdited = true;
		this->SetText(kUtxMessageWidgetID, "Edited: apply it, or revert.");
	}

	/** @return the row of a row's widget, and which of its controls it is, or -1. */
	int RowOf(const WidgetID& id, int* control) const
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
	int ParamOf(const WidgetID& id) const
	{
		const int n = static_cast<int>(id.Get()) - static_cast<int>(kUtxParamWidgetBase);
		return n >= 0 && n < 2 * kUtxMaxParams && n % 2 == 1 ? n / 2 : -1;
	}

	const UtxParamInfo* ParamInfoOf(int param) const
	{
		const UtxModifierInfo* info = fEditor.InfoOf(fEditor.GetSelected());
		return info != nullptr && param >= 0 && param < static_cast<int>(info->params.size()) ? &info->params[param] : nullptr;
	}

	void Clicked(const WidgetID& id)
	{
		if (id == kUtxApplyStyleWidgetID || id == kUtxApplyParagraphsWidgetID)
		{
			this->Apply(id);
			return;
		}
		if (id == kUtxRevertWidgetID)
		{
			this->Load();
			return;
		}
		if (id == kUtxAddButtonWidgetID)
		{
			InterfacePtr<IDropDownListController> controller(this->Find(kUtxAddListWidgetID), UseDefaultIID());
			const int chosen = controller != nil ? controller->GetSelected() : -1;
			if (chosen >= 0 && chosen < static_cast<int>(fEditor.GetInfos().size()) && fEditor.Count() < kUtxMaxRows)
			{
				fEditor.Add(fEditor.GetInfos()[chosen].id);
				this->Rebuild();
				this->Edited();
			}
			return;
		}
		int control = 0;
		const int row = this->RowOf(id, &control);
		if (row < 0)
		{
			return;
		}
		switch (control)
		{
		case kRowEdit:
			fEditor.Select(row);
			this->Rebuild();
			return; // choosing which params to see isn't an edit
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
			return;
		}
		this->Rebuild();
		this->Edited();
	}

	void Toggled(const WidgetID& id, bool on)
	{
		int control = 0;
		const int row = this->RowOf(id, &control);
		if (row >= 0 && control == kRowCheck)
		{
			fEditor.SetEnabled(row, on);
			this->Edited();
			return;
		}
		const UtxParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
		if (param != nullptr)
		{
			std::string error;
			fEditor.SetParam(fEditor.GetSelected(), param->key, on ? "true" : "false", error);
			this->Edited();
		}
	}

	void ParamChanged(const WidgetID& id, const std::string& text)
	{
		const UtxParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
		if (param == nullptr)
		{
			return;
		}
		std::string error;
		if (!fEditor.SetParam(fEditor.GetSelected(), param->key, text, error))
		{
			this->SetLabel(this->Find(id), fEditor.GetParam(fEditor.GetSelected(), param->key));
			this->SetText(kUtxMessageWidgetID, error);
			return;
		}
		this->Edited();
	}

	void Chose(const WidgetID& id, IControlView* view)
	{
		const UtxParamInfo* param = this->ParamInfoOf(this->ParamOf(id));
		InterfacePtr<IDropDownListController> controller(view, UseDefaultIID());
		const int chosen = controller != nil ? controller->GetSelected() : -1;
		if (param == nullptr || chosen < 0 || chosen >= static_cast<int>(param->options.size()))
		{
			return;
		}
		std::string error;
		fEditor.SetParam(fEditor.GetSelected(), param->key, param->options[chosen].first, error);
		this->Edited();
	}

	/** Applies the edited stack. With no modifiers, applying to the style
		takes its stack out, so it takes its Based On style's again;
		paragraphs take their style's again with InDesign's Clear Overrides. */
	void Apply(const WidgetID& id)
	{
		InterfacePtr<ITextAttributeSuite> suite(this->QuerySuite());
		if (suite == nil || !suite->CanApplyAttributes())
		{
			this->SetText(kUtxMessageWidgetID, "Select text to apply modifiers to.");
			return;
		}
		const bool empty = fEditor.Count() == 0;
		if (empty && id == kUtxApplyParagraphsWidgetID)
		{
			this->SetText(kUtxMessageWidgetID, "To take the style's modifiers again, use Clear Overrides.");
			return;
		}
		std::string error;
		if (!empty && !UtxCheckModifierStack(fEditor.GetStack(), error))
		{
			this->SetText(kUtxMessageWidgetID, "Not applied: " + error);
			return;
		}
		WideString value;
		StringUtils::ConvertUTF8ToWideString(empty ? std::string() : UtxStackText(fEditor.GetStack()), value);
		InterfacePtr<ITextAttrWideString> attribute(static_cast<ITextAttrWideString*>(
			::CreateObject(kUtxModifiersAttrBoss, IID_ITEXTATTRWIDESTRING)));
		if (attribute == nil)
		{
			return;
		}
		attribute->SetString(value);

		ErrorCode status = kFailure;
		if (id == kUtxApplyStyleWidgetID)
		{
			const UID styleUID = this->StyleOf(suite);
			InterfacePtr<IStyleInfo> styleInfo(fCurrentSelection->GetDataBase(), styleUID, UseDefaultIID());
			if (styleUID == kInvalidUID || styleInfo == nil)
			{
				this->SetText(kUtxMessageWidgetID, "Select text in one paragraph style to change it.");
				return;
			}
			InterfacePtr<ICommand> command(empty ? Utils<IStyleUtils>()->CreateEditStyleCmd(styleInfo, nil, kUtxModifiersAttrBoss)
												 : Utils<IStyleUtils>()->CreateEditStyleCmd(styleInfo, attribute));
			if (command != nil)
			{
				status = CmdUtils::ProcessCommand(command);
			}
		}
		else
		{
			status = suite->ApplyAttribute(attribute);
		}
		if (status == kSuccess)
		{
			this->Load();
		}
		this->SetText(kUtxMessageWidgetID, status == kSuccess ? "Applied." : "Couldn't be applied.");
	}

	UtxStackEditor fEditor;
	/** Edited and not applied: kept while other text is selected. */
	bool fEdited = false;
	/** The rows' and params' controls observed, to detach before they go. */
	std::vector<std::pair<WidgetID, PMIID>> fAttached;
};

CREATE_PMINTERFACE(UtxPanelObserver, kUtxPanelObserverImpl)

// End, UtxPanel.cpp.
