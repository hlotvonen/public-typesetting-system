//========================================================================================
//
//  The PTS panel of Paragraph Style Options: the style's modifier stack.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

// Interface includes:
#include "IActiveContext.h"
#include "IApplication.h"
#include "IDialogController.h"
#include "IDialogMgr.h"
#include "ISelectableDialogSwitcher.h"
#include "IStartupShutdownService.h"
#include "IStringListControlData.h"
#include "ITreeViewMgr.h"
#include "IWindow.h"
#include "IControlView.h"
#include "IDialog.h"
#include "IIdleTask.h"
#include "IPanelControlData.h"
#include "ITextPanelData.h"
#include "ISession.h"
#include "IStyleGroupHierarchy.h"
#include "IStyleGroupManager.h"
#include "IStyleInfo.h"
#include "IStyleUtils.h"
#include "IUIDData.h"
#include "ITextAttributes.h"
#include "ITextAttrWideString.h"
#include "ITextAttrClassID.h"
#include "ITextControlData.h"
#include "IWidgetParent.h"
#include "IWorkspace.h"

// General includes:
#include "CDialogController.h"
#include "CIdleTask.h"
#include "CmdUtils.h"
#include "CObserver.h"
#include "CoreResTypes.h"
#include "CPMUnknown.h"
#include "LocaleSetting.h"
#include "RsrcSpec.h"
#include "CreateObject.h"
#include "StringUtils.h"
#include "TextID.h"
#include "TextStylePanelID.h"
#include "UIDList.h"
#include "Utils.h"
#include "WideString.h"

// Project includes:
#include "TextAttrID.h"

#include "PtsID.h"
#include "PtsLog.h"
#include "PtsModifierUse.h"
#include "PtsParagraphSettings.h"
#include "PtsStackView.h"

/*	Paragraph Style Options is a kTextSelectableParaDialogBoss, which holds
	the style being edited: its UID (IUIDData), its IStyleInfo (name, Based
	On) and its attributes (ITextAttributes). The panel reads the stack from
	those attributes, and puts edits in them too, but the dialog doesn't save
	them from there. So each edit is also written to the style at once, with
	an edit style command: while the dialog is open, InDesign's dialog
	command manager takes the commands fired, runs them at once with Preview
	on, holds them until OK with it off, and undoes them on Cancel
	(CDialogObserver.cpp). After the dialog, an idle task checks that the
	style has the stack it should, the edited one after OK and the one it
	had otherwise, and writes it if not. A new style has no UID yet: it is
	written after OK only, found by its name.

	Without those interfaces, the panel finds the style by the name in the
	dialog's General panel (kStyleNameObserverWID).
*/

namespace
{
	/** A stack a paragraph style should have after the dialog is done. */
	struct StyleWrite
	{
		/** The workspace (a document's, or the application's) the style is in. */
		UIDRef workspace;
		/** The style edited, or kInvalidUID for a new one, found by name. */
		UID style = kInvalidUID;
		std::string name;
		std::string location;
		/** The stack the style should have, as JSON; empty for none. */
		std::string json;
	};

	std::mutex gWritesMutex;
	std::vector<StyleWrite> gWrites;

	std::string TextOf(IControlView* view)
	{
		InterfacePtr<ITextControlData> text(view, UseDefaultIID());
		return text != nil ? text->GetString().GetUTF8String() : std::string();
	}

	/** The paragraph style with this name, in the location if several have it.
		@return kInvalidUID if there is none. */
	UID FindStyle(IWorkspace* workspace, const std::string& name, const std::string& location)
	{
		InterfacePtr<IStyleGroupManager> styles(workspace, IID_IPARASTYLEGROUPMANAGER);
		IStyleGroupHierarchy* root = styles != nil ? styles->GetRootHierarchy() : nil;
		if (root == nil || name.empty())
		{
			return kInvalidUID;
		}
		UIDList all(::GetDataBase(workspace));
		root->GetDescendents(&all, IID_ISTYLEINFO);
		UID found = kInvalidUID;
		int matches = 0;
		for (int32 i = 0; i < all.Length(); i++)
		{
			InterfacePtr<IStyleInfo> style(all.GetRef(i), UseDefaultIID());
			if (style == nil || style->GetName().GetUTF8String() != name)
			{
				continue;
			}
			matches++;
			InterfacePtr<IStyleGroupHierarchy> node(all.GetRef(i), UseDefaultIID());
			const std::string where = node != nil ? node->GetLocation(kTrue).GetUTF8String() : std::string();
			if (found == kInvalidUID || (!location.empty() && where == location))
			{
				found = all[i];
			}
		}
		if (matches > 1)
		{
			PtsLog("Paragraph Style Options: %d styles are called \"%s\"; taken the one in \"%s\"\n", matches, name.c_str(),
				   location.c_str());
		}
		return found;
	}

	/** The stack set in the style itself, not from its Based On; empty if none. */
	std::string OwnStack(IDataBase* db, UID style)
	{
		InterfacePtr<ITextAttributes> attributes(db, style, IID_ITEXTATTRIBUTES);
		InterfacePtr<const ITextAttrWideString> value(attributes != nil ? static_cast<const ITextAttrWideString*>(
			attributes->QueryByClassID(kPtsModifiersAttrBoss, IID_ITEXTATTRWIDESTRING)) : nil);
		std::string json;
		if (value != nil)
		{
			StringUtils::ConvertWideStringToUTF8(value->GetString(), json);
		}
		return json;
	}

	/** Sets the style's stack; empty takes it out, so it takes its Based On style's. */
	ErrorCode SetStack(IStyleInfo* style, const std::string& json)
	{
		WideString value;
		StringUtils::ConvertUTF8ToWideString(json, value);
		InterfacePtr<ITextAttrWideString> attribute(static_cast<ITextAttrWideString*>(
			::CreateObject(kPtsModifiersAttrBoss, IID_ITEXTATTRWIDESTRING)));
		if (attribute == nil)
		{
			return kFailure;
		}
		attribute->SetString(value);
		InterfacePtr<ICommand> command(json.empty() ? Utils<IStyleUtils>()->CreateEditStyleCmd(style, nil, kPtsModifiersAttrBoss)
													: Utils<IStyleUtils>()->CreateEditStyleCmd(style, attribute));
		return command != nil ? CmdUtils::ProcessCommand(command) : kFailure;
	}
}

/** Checks the stacks the dialog left, once, after the dialog's own changes,
	and writes those the style doesn't have. On the session, so it outlives
	the dialog. */
class PtsStyleWriter : public CIdleTask
{
public:
	PtsStyleWriter(IPMUnknown* boss) : CIdleTask(boss) {}

	virtual uint32 RunTask(uint32 appFlags, IdleTimer* timeCheck)
	{
		std::vector<StyleWrite> writes;
		{
			std::lock_guard<std::mutex> lock(gWritesMutex);
			writes.swap(gWrites);
		}
		for (const StyleWrite& write : writes)
		{
			this->Write(write);
		}
		this->UninstallTask();
		return kEndOfTime;
	}

	virtual const char* TaskName() { return "PTS style writer"; }

private:
	void Write(const StyleWrite& write)
	{
		IDataBase* db = write.workspace.GetDataBase();
		InterfacePtr<IWorkspace> workspace(write.workspace, UseDefaultIID());
		if (db == nil || workspace == nil)
		{
			return;
		}
		UID styleUID = write.style;
		InterfacePtr<IStyleInfo> existing(db, styleUID, UseDefaultIID());
		if (styleUID == kInvalidUID || existing == nil)
		{
			styleUID = FindStyle(workspace, write.name, write.location);
		}
		InterfacePtr<IStyleInfo> style(db, styleUID, UseDefaultIID());
		if (style == nil)
		{
			PtsLog("Paragraph Style Options: no style \"%s\" to set the modifiers of\n", write.name.c_str());
			return;
		}
		const std::string name = style->GetName().GetUTF8String();
		if (PtsNormalStack(OwnStack(db, styleUID)) == PtsNormalStack(write.json))
		{
			PtsLog("Paragraph Style Options: \"%s\" has the modifiers it should\n", name.c_str());
			return;
		}
		const ErrorCode status = SetStack(style, write.json);
		PtsLog("Paragraph Style Options: %s the modifiers of \"%s\"%s\n", write.json.empty() ? "took out" : "set",
			   name.c_str(), status == kSuccess ? "" : ": failed");
	}
};

CREATE_PMINTERFACE(PtsStyleWriter, kPtsStyleWriterImpl)

/** The panel's observer: its stack, in a PtsStackView, and the style it is
	for. The controller starts and ends it with the dialog. */
class PtsStyleDialogObserver : public CObserver
{
public:
	PtsStyleDialogObserver(IPMUnknown* boss)
	: CObserver(boss, IID_IPTSSTYLEDIALOGOBSERVER), fView(boss, this, IID_IPTSSTYLEDIALOGOBSERVER)
	{
		PtsLog("Paragraph Style Options: observer %p made, boss %p\n", this, boss);
	}

	virtual ~PtsStyleDialogObserver()
	{
		PtsLog("Paragraph Style Options: observer %p deleted\n", this);
	}

	/** Finds the style the dialog edits, and shows its stack. */
	void Begin(IActiveContext* context)
	{
		PtsLog("Paragraph Style Options: observer %p begins\n", this);
		fView.Detach();
		fView.Attach();
		// The dialog may start its panels again; once edited, the style has
		// the edit, so the stack it had is kept from before.
		if (!fEdited)
		{
			fCommitted = false;
			fOriginal.clear();
		}
		fStyle = kInvalidUID;
		IWorkspace* workspace = context != nil ? context->GetContextWorkspace() : nil;
		fWorkspace = workspace != nil ? ::GetUIDRef(workspace) : UIDRef();

		InterfacePtr<ITextAttributes> working(this->QueryDialog<ITextAttributes>(IID_ITEXTATTRIBUTES));
		InterfacePtr<IStyleInfo> info(this->QueryDialog<IStyleInfo>(IID_ISTYLEINFO));
		fInDialog = working != nil && info != nil;
		PtsLog("Paragraph Style Options: %s\n", fInDialog ? "editing the dialog's attributes" : "no dialog attributes: by name");
		if (fInDialog)
		{
			this->BeginInDialog(working, info);
			return;
		}

		std::string location;
		const std::string name = this->DialogStyleName(&location);
		if (workspace != nil)
		{
			fStyle = FindStyle(workspace, name, location);
		}
		PtsLog("Paragraph Style Options: \"%s\" in \"%s\", %s\n", name.c_str(), location.c_str(),
			   fStyle != kInvalidUID ? "found" : "a new style");

		std::vector<PtsModifierUse> stack;
		std::string message;
		if (fStyle == kInvalidUID)
		{
			message = name.empty() ? "The style's name can't be read: edits can't be kept."
								   : "A new style: it takes its Based On style's modifiers, unless edited.";
		}
		else
		{
			if (!fEdited)
			{
				fOriginal = OwnStack(fWorkspace.GetDataBase(), fStyle);
			}
			std::string from;
			const std::string json = PtsStackOfStyle(fWorkspace.GetDataBase(), fStyle, &from);
			std::string error;
			if (json.empty())
			{
				message = "Not set: InDesign's alignment.";
			}
			else if (!PtsParseModifierStack(json, stack, error))
			{
				message = "Can't be read: " + error;
			}
			else if (from != name)
			{
				message = "From " + from + ", its Based On: an edit sets them in this style.";
			}
		}
		fView.SetText(kPtsMessageWidgetID, message);
		fStatus = name.empty() ? "Modifiers of the new paragraph style." : "Modifiers of paragraph style \xE2\x80\x9C" + name + "\xE2\x80\x9D.";
		this->ShowComposerWarning(stack, fStyle != kInvalidUID ? PtsComposerOfStyle(fWorkspace.GetDataBase(), fStyle) : kInvalidClass);
		fView.Show(stack);
		fView.EnableEditing(kTrue);
	}

	/** Reads the style's composer again, and shows the warning again if it
		changed: the Justification panel changes it in the dialog's
		attributes, which tell no one. The watcher calls it while the dialog
		is open. */
	void RecheckComposer()
	{
		if (fWorkspace.GetDataBase() == nil)
		{
			return; // not begun
		}
		ClassID composer = kInvalidClass;
		InterfacePtr<ITextAttributes> working(this->QueryDialog<ITextAttributes>(IID_ITEXTATTRIBUTES));
		InterfacePtr<IStyleInfo> info(this->QueryDialog<IStyleInfo>(IID_ISTYLEINFO));
		if (working != nil && info != nil)
		{
			InterfacePtr<const ITextAttrClassID> own(static_cast<const ITextAttrClassID*>(
				working->QueryByClassID(kTextAttrComposerBoss, IID_ITEXTATTRCLASSID)));
			composer = own != nil ? own->GetClassData() : PtsComposerOfStyle(fWorkspace.GetDataBase(), info->GetBasedOn());
		}
		else if (fStyle != kInvalidUID)
		{
			composer = PtsComposerOfStyle(fWorkspace.GetDataBase(), fStyle);
		}
		if (composer != fComposer)
		{
			PtsLog("Paragraph Style Options: the composer is now 0x%X\n", static_cast<unsigned>(composer.Get()));
			this->ShowComposerWarning(fView.GetStack(), composer);
		}
	}

	/** Shows whose modifiers these are (fStatus), and warns if the style has modifiers but isn't set with a Public composer. */
	void ShowComposerWarning(const std::vector<PtsModifierUse>& stack, const ClassID& composer)
	{
		fComposer = composer;
		const bool16 hasModifiers = std::any_of(stack.begin(), stack.end(), [](const PtsModifierUse& use) { return use.enabled; });
		const std::string warning = PtsComposerWarning(hasModifiers, {composer}, kTrue);
		fView.SetText(kPtsStatusWidgetID, warning.empty() ? fStatus : fStatus + "\n" + warning);
	}

	/** After OK: has the style checked for the edited stack, once the dialog is done. */
	void Commit(const WidgetID& widgetId)
	{
		if (!fEdited || widgetId != kOKButtonWidgetID)
		{
			return;
		}
		std::string json;
		std::string error;
		if (!this->EditedStack(json, error))
		{
			PtsLog("Paragraph Style Options: the modifiers aren't kept: %s\n", error.c_str());
			return;
		}
		fCommitted = true;
		InterfacePtr<IStyleInfo> info(this->QueryDialog<IStyleInfo>(IID_ISTYLEINFO));
		std::string location;
		const std::string name = info != nil ? info->GetName().GetUTF8String() : this->DialogStyleName(&location);
		this->Check(name, location, json);
	}

	/** As the dialog closes: without OK, has the style checked for the stack
		it had, should an edit written live be left in it. */
	void End()
	{
		PtsLog("Paragraph Style Options: closing%s\n", !fEdited ? "" : fCommitted ? " after OK" : " without OK");
		if (fEdited && !fCommitted && fStyle != kInvalidUID)
		{
			InterfacePtr<IStyleInfo> style(fWorkspace.GetDataBase(), fStyle, UseDefaultIID());
			this->Check(style != nil ? style->GetName().GetUTF8String() : std::string(), std::string(), fOriginal);
		}
		fEdited = false;
		this->AutoDetach();
	}

	virtual void AutoAttach() {}

	virtual void AutoDetach()
	{
		fView.Detach();
	}

	virtual void Update(const ClassID& change, ISubject* subject, const PMIID& protocol, void* data)
	{
		if (fView.Update(change, subject, protocol, data) == PtsStackView::kChanged)
		{
			PtsLog("Paragraph Style Options: edited, %s\n", fInDialog ? "set in the dialog" : "written live");
			fEdited = true;
			if (fInDialog)
			{
				this->SetInDialog();
			}
			this->WriteLive();
			this->ShowComposerWarning(fView.GetStack(), fComposer);
		}
	}

private:
	/** The stack edited, as JSON; empty for none.
		@return false if it can't be kept, with why. */
	bool EditedStack(std::string& json, std::string& error) const
	{
		const std::vector<PtsModifierUse>& stack = fView.GetStack();
		if (!stack.empty() && !PtsCheckModifierStack(stack, error))
		{
			return false;
		}
		json = stack.empty() ? std::string() : PtsStackText(stack);
		return true;
	}

	/** Writes the edit to the style now, through the dialog's command
		manager, so Preview shows it and Cancel undoes it. A new style is
		written after OK only. */
	void WriteLive()
	{
		InterfacePtr<IStyleInfo> style(fWorkspace.GetDataBase(), fStyle, UseDefaultIID());
		if (style == nil)
		{
			fView.SetText(kPtsMessageWidgetID, "A new style: set in it when you click OK.");
			return;
		}
		std::string json;
		std::string error;
		if (!this->EditedStack(json, error))
		{
			fView.SetText(kPtsMessageWidgetID, "Not kept: " + error);
			return;
		}
		if (PtsNormalStack(OwnStack(fWorkspace.GetDataBase(), fStyle)) == PtsNormalStack(json))
		{
			return;
		}
		const ErrorCode status = SetStack(style, json);
		PtsLog("Paragraph Style Options: wrote the edit to \"%s\" live%s\n", style->GetName().GetUTF8String().c_str(),
			   status == kSuccess ? "" : ": failed");
		fView.SetText(kPtsMessageWidgetID, status == kSuccess ? "" : "Couldn't be written: set in the style when you click OK.");
	}

	/** Has the style checked for the stack, after the dialog. */
	void Check(const std::string& name, const std::string& location, const std::string& json)
	{
		StyleWrite write;
		write.workspace = fWorkspace;
		write.style = fStyle;
		write.name = name;
		write.location = location;
		write.json = json;
		{
			std::lock_guard<std::mutex> lock(gWritesMutex);
			gWrites.push_back(write);
		}
		InterfacePtr<IIdleTask> task(GetExecutionContextSession(), IID_IPTSSTYLEWRITER);
		if (task != nil)
		{
			task->InstallTask(0);
		}
	}

	/** The dialog's interface, from the panel's parents. */
	template <class T>
	T* QueryDialog(const PMIID& iid) const
	{
		InterfacePtr<IWidgetParent> parent(this, UseDefaultIID());
		return parent != nil ? static_cast<T*>(parent->QueryParentFor(iid)) : nil;
	}

	/** Shows the stack in the dialog's attributes; without one there, its Based On style's. */
	void BeginInDialog(ITextAttributes* working, IStyleInfo* info)
	{
		const std::string name = info->GetName().GetUTF8String();
		// The style's UID, unless it's new; checked to be one of the workspace's styles.
		InterfacePtr<IUIDData> uid(this->QueryDialog<IUIDData>(IID_IUIDDATA));
		InterfacePtr<IStyleInfo> style(fWorkspace.GetDataBase(), uid != nil ? uid->GetItemUID() : kInvalidUID, UseDefaultIID());
		fStyle = style != nil && uid->GetItemDataBase() == fWorkspace.GetDataBase() ? uid->GetItemUID() : kInvalidUID;
		if (fStyle == kInvalidUID)
		{
			InterfacePtr<IWorkspace> workspace(fWorkspace, UseDefaultIID());
			fStyle = workspace != nil ? FindStyle(workspace, name, std::string()) : kInvalidUID;
		}
		std::string json;
		InterfacePtr<const ITextAttrWideString> value(static_cast<const ITextAttrWideString*>(
			working->QueryByClassID(kPtsModifiersAttrBoss, IID_ITEXTATTRWIDESTRING)));
		if (value != nil)
		{
			StringUtils::ConvertWideStringToUTF8(value->GetString(), json);
		}
		if (!fEdited)
		{
			fOriginal = fStyle != kInvalidUID ? OwnStack(fWorkspace.GetDataBase(), fStyle) : std::string();
		}
		std::string message;
		if (json.empty())
		{
			std::string from;
			json = PtsStackOfStyle(fWorkspace.GetDataBase(), info->GetBasedOn(), &from);
			message = json.empty() ? "Not set: InDesign's alignment."
								   : "From " + from + ", its Based On: an edit sets them in this style.";
		}
		std::vector<PtsModifierUse> stack;
		std::string error;
		if (!json.empty() && !PtsParseModifierStack(json, stack, error))
		{
			message = "Can't be read: " + error;
		}
		PtsLog("Paragraph Style Options: \"%s\" (%s), %d attributes, modifiers %s\n", name.c_str(),
			   fStyle != kInvalidUID ? "found" : "a new style", static_cast<int>(working->CountBosses()),
			   json.empty() ? "not set" : json.c_str());
		fView.SetText(kPtsMessageWidgetID, message);
		// The composer as the dialog has it, the Justification panel's choice too; else its Based On style's.
		InterfacePtr<const ITextAttrClassID> composer(static_cast<const ITextAttrClassID*>(
			working->QueryByClassID(kTextAttrComposerBoss, IID_ITEXTATTRCLASSID)));
		fStatus = name.empty() ? "Modifiers of the new paragraph style." : "Modifiers of paragraph style \xE2\x80\x9C" + name + "\xE2\x80\x9D.";
		this->ShowComposerWarning(stack, composer != nil ? composer->GetClassData()
														 : PtsComposerOfStyle(fWorkspace.GetDataBase(), info->GetBasedOn()));
		fView.Show(stack);
		fView.EnableEditing(kTrue);
	}

	/** Puts the edited stack in the dialog's attributes; no modifiers takes it
		out, so the style takes its Based On style's. */
	void SetInDialog()
	{
		InterfacePtr<ITextAttributes> working(this->QueryDialog<ITextAttributes>(IID_ITEXTATTRIBUTES));
		if (working == nil)
		{
			return;
		}
		const std::vector<PtsModifierUse>& stack = fView.GetStack();
		if (stack.empty())
		{
			working->ClearOverride(kPtsModifiersAttrBoss);
			return;
		}
		std::string error;
		if (!PtsCheckModifierStack(stack, error))
		{
			fView.SetText(kPtsMessageWidgetID, "Not kept: " + error);
			return;
		}
		WideString value;
		StringUtils::ConvertUTF8ToWideString(PtsStackText(stack), value);
		InterfacePtr<ITextAttrWideString> attribute(static_cast<ITextAttrWideString*>(
			::CreateObject(kPtsModifiersAttrBoss, IID_ITEXTATTRWIDESTRING)));
		if (attribute != nil)
		{
			attribute->SetString(value);
			working->ApplyAttribute(attribute);
		}
	}

	/** The style's name in the dialog's General panel, and its location. */
	std::string DialogStyleName(std::string* location) const
	{
		location->clear();
		InterfacePtr<IWidgetParent> parent(this, UseDefaultIID());
		InterfacePtr<IDialog> dialog(parent != nil ? static_cast<IDialog*>(parent->QueryParentFor(IID_IDIALOG)) : nil);
		InterfacePtr<IPanelControlData> panel(dialog != nil ? dialog->GetDialogPanel() : nil, UseDefaultIID());
		if (panel == nil)
		{
			return std::string();
		}
		*location = TextOf(panel->FindWidget(kStyleLocationValueWidgetID));
		return TextOf(panel->FindWidget(kStyleNameObserverWID));
	}

	PtsStackView fView;
	UIDRef fWorkspace;
	UID fStyle = kInvalidUID;
	bool fEdited = false;
	/** The style's composer, as last read; kInvalidClass if none sets it. */
	ClassID fComposer = kInvalidClass;
	/** Which style's modifiers the panel shows, above the composer warning. */
	std::string fStatus;
	/** OK was clicked, with the edit kept. */
	bool fCommitted = false;
	/** The stack the style had itself, as JSON, put back without OK. */
	std::string fOriginal;
	/** Edited in the dialog's attributes, as well as in the style. */
	bool fInDialog = false;
};

CREATE_PMINTERFACE(PtsStyleDialogObserver, kPtsStyleDialogObserverImpl)

/** The panel's controller: starts its observer when the dialog opens, has
	it keep the stack on OK, and ends it as the dialog closes. */
class PtsStyleDialogController : public CDialogController
{
public:
	PtsStyleDialogController(IPMUnknown* boss) : CDialogController(boss) {}

	virtual void InitializeDialogFields(IActiveContext* context)
	{
		PtsStyleDialogObserver* observer = this->Observer();
		if (observer != nullptr)
		{
			observer->Begin(context);
		}
		this->SetInitialized(kTrue);
	}

	virtual WidgetID ValidateDialogFields(IActiveContext* context)
	{
		return kDefaultWidgetId;
	}

	virtual void ApplyDialogFields(IActiveContext* context, const WidgetID& widgetId)
	{
		PtsLog("Paragraph Style Options: applied by widget %d\n", static_cast<int>(widgetId.Get()));
		PtsStyleDialogObserver* observer = this->Observer();
		if (observer != nullptr)
		{
			observer->Commit(widgetId);
		}
	}

	virtual void ClosingDialog(IActiveContext* context)
	{
		PtsStyleDialogObserver* observer = this->Observer();
		if (observer != nullptr)
		{
			observer->End();
		}
	}

private:
	PtsStyleDialogObserver* Observer()
	{
		InterfacePtr<IObserver> observer(this, IID_IPTSSTYLEDIALOGOBSERVER);
		return static_cast<PtsStyleDialogObserver*>(observer.get());
	}
};

CREATE_PMINTERFACE(PtsStyleDialogController, kPtsStyleDialogControllerImpl)

/** What InDesign's text panel creator (kTextPanelSelectableCreatorImpl)
	puts in Paragraph Style Options, as for the dialog's own panels: the
	panel's view, and the IDList and IDListPair naming the dialog. */
CREATE_TEXTPANEL_DATA(PtsStyleDialogPanelData, kPtsStyleDialogPanelRsrcID, kPtsStyleDialogIDListRsrcID, kPtsPluginID,
					  IDialog::kMovableModal)

CREATE_PMINTERFACE(PtsStyleDialogPanelData, kPtsStyleDialogPanelDataImpl)

/** Puts the panel in Paragraph Style Options when it opens. The dialog
	doesn't ask the plug-in's panel creator for it (TextStylePanelID.h's
	service IDs, and InDesign's text panel creator, were tried), so this
	finds the dialog when it comes to the front, by its service ID
	(kTextStyleParaDialogBoss, from ISelectableDialogSwitcher), and adds the
	panel with the switcher's AddDialogPanel. The list of panels down the
	dialog's side is made as it opens, so a panel added after that is only
	in it the next time: the panel is shown (ShowDialogPanel), which puts it
	in the list, if it isn't there. Idle tasks run while a modal dialog is up. */
class PtsStyleDialogWatcher : public CIdleTask
{
public:
	PtsStyleDialogWatcher(IPMUnknown* boss) : CIdleTask(boss) {}

	virtual uint32 RunTask(uint32 appFlags, IdleTimer* timeCheck)
	{
		InterfacePtr<IApplication> application(GetExecutionContextSession()->QueryApplication());
		InterfacePtr<IDialogMgr> dialogs(application, UseDefaultIID());
		// Every time, not only when a dialog comes to the front: the dialog
		// may load its panels after it shows, which the panel can't precede.
		IWindow* window = dialogs != nil ? dialogs->GetFrontmostDialogWindow() : nil;
		InterfacePtr<IDialog> dialog(window, UseDefaultIID());
		IControlView* panel = dialog != nil ? dialog->GetDialogPanel() : nil;
		InterfacePtr<ISelectableDialogSwitcher> switcher(panel, UseDefaultIID());
		if (switcher == nil || switcher->GetDialogServiceID() != ServiceID(kTextStyleParaDialogBoss))
		{
			fListed = false; // the next time the dialog opens, look again
			return kInterval;
		}
		PMString name(kPtsPanelTitleKey);
		name.Translate();
		bool added = false;
		if (switcher->GetDialogPanel(kPtsStyleDialogPanelWidgetID) == nil)
		{
			InterfacePtr<IControlView> view(static_cast<IControlView*>(::CreateObject(::GetDataBase(panel),
				RsrcSpec(LocaleSetting::GetLocale(), kPtsPluginID, kViewRsrcType, kPtsStyleDialogPanelRsrcID), IID_ICONTROLVIEW)));
			if (view == nil)
			{
				PtsLog("Paragraph Style Options: the PTS panel can't be made\n");
				return kInterval;
			}
			switcher->AddDialogPanel(view, name, -1, kTrue);
			InterfacePtr<IDialogController> controller(view, IID_IDIALOGCONTROLLER);
			if (controller != nil)
			{
				controller->InitializeDialog(GetExecutionContextSession()->GetActiveContext());
			}
			PtsLog("Paragraph Style Options: added the PTS panel, %d panels\n", static_cast<int>(switcher->GetNumDialogPanels()));
			added = true;
		}
		if (!fListed)
		{
			this->List(switcher, panel, name, added);
		}
		InterfacePtr<IObserver> observer(switcher->GetDialogPanel(kPtsStyleDialogPanelWidgetID), IID_IPTSSTYLEDIALOGOBSERVER);
		if (observer != nil)
		{
			static_cast<PtsStyleDialogObserver*>(observer.get())->RecheckComposer();
		}
		return kInterval;
	}

	virtual const char* TaskName() { return "PTS style dialog watcher"; }

private:
	/** Puts the panel in the dialog's list of panels if it isn't there,
		once while the dialog is open. A list of names (as the SDK's
		CSelectableDialogSwitcher has) gets it through ShowDialogPanel; a
		tree view, which this dialog's is, is made again from its panels,
		when it is added. */
	void List(ISelectableDialogSwitcher* switcher, IControlView* panel, const PMString& name, bool added)
	{
		InterfacePtr<IPanelControlData> panelData(panel, UseDefaultIID());
		IControlView* list = panelData != nil ? panelData->FindWidget(switcher->GetSelectionListWidgetID()) : nil;
		InterfacePtr<IStringListControlData> names(list, IID_ISTRINGLISTCONTROLDATA);
		InterfacePtr<ITreeViewMgr> tree(list, UseDefaultIID());
		const bool missing = names != nil ? names->GetIndex(name) < 0 : added;
		if (missing && names != nil)
		{
			switcher->ShowDialogPanel(kPtsStyleDialogPanelWidgetID, kTrue);
		}
		else if (missing && tree != nil)
		{
			tree->ChangeRoot();
		}
		if (missing || added)
		{
			PtsLog("Paragraph Style Options: the panel list (class 0x%X) %s; %s\n", list != nil ? ::GetClass(list).Get() : 0,
				   list == nil ? "isn't found" : names != nil ? (missing ? "lacked PTS" : "has PTS")
											   : tree != nil ? "is a tree view" : "is neither a list of names nor a tree view",
				   !missing ? "left as it is" : names != nil ? "shown in it" : tree != nil ? "made again" : "left as it is");
		}
		fListed = true;
	}

	/** How often it looks, in milliseconds. */
	static const uint32 kInterval = 250;
	/** The panel is in the list of the dialog open now. */
	bool fListed = false;
};

CREATE_PMINTERFACE(PtsStyleDialogWatcher, kPtsStyleDialogWatcherImpl)

/** Starts the watcher with InDesign. */
class PtsStartup : public CPMUnknown<IStartupShutdownService>
{
public:
	PtsStartup(IPMUnknown* boss) : CPMUnknown<IStartupShutdownService>(boss) {}

	virtual void Startup()
	{
		InterfacePtr<IIdleTask> watcher(GetExecutionContextSession(), IID_IPTSSTYLEDIALOGWATCHER);
		if (watcher != nil)
		{
			watcher->InstallTask(1000);
		}
	}

	virtual void Shutdown()
	{
		InterfacePtr<IIdleTask> watcher(GetExecutionContextSession(), IID_IPTSSTYLEDIALOGWATCHER);
		if (watcher != nil)
		{
			watcher->UninstallTask();
		}
	}
};

CREATE_PMINTERFACE(PtsStartup, kPtsStartupImpl)

// End, PtsStyleDialog.cpp.
