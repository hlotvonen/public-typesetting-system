//========================================================================================
//
//  The panels' modifier rows: an InDesign tree view, scrolled by it, with a
//  node for each row of the stack.
//
//========================================================================================

#include "VCPlugInHeaders.h"

// Interface includes:
#include "IControlView.h"
#include "IIdleTask.h"
#include "IPanelControlData.h"
#include "ISubject.h"
#include "ITextControlData.h"
#include "ITreeNodeIDData.h"
#include "ITriStateControlData.h"
#include "IWidgetParent.h"

// General includes:
#include "CIdleTask.h"
#include "CObserver.h"
#include "CPMUnknown.h"
#include "CTreeViewWidgetMgr.h"
#include "ListTreeViewAdapter.h"
#include "TreeViewDefs.h"

// Project includes:
#include "PtsID.h"
#include "PtsLog.h"
#include "PtsRowsTree.h"
#include "PtsStackView.h"

int32 PtsRowNodeID::Compare(const NodeIDClass* other) const
{
	const int32 row = static_cast<const PtsRowNodeID*>(other)->fRow;
	return fRow < row ? -1 : fRow > row ? 1 : 0;
}

/** The rows the tree shows. Not saved: the panel sets them as it shows a stack. */
class PtsRowsData : public CPMUnknown<IPtsRowsData>
{
public:
	PtsRowsData(IPMUnknown* boss) : CPMUnknown<IPtsRowsData>(boss) {}

	virtual void Set(const std::vector<PtsRowShown>& rows) { fRows = rows; }
	virtual const std::vector<PtsRowShown>& Get() const { return fRows; }

private:
	std::vector<PtsRowShown> fRows;
};

CREATE_PMINTERFACE(PtsRowsData, kPtsRowsDataImpl)

/** A list of the rows, under a hidden root. */
class PtsRowsTreeAdapter : public ListTreeViewAdapter
{
public:
	PtsRowsTreeAdapter(IPMUnknown* boss) : ListTreeViewAdapter(boss) {}

	virtual NodeID_rv GetRootNode() const { return PtsRowNodeID::Create(-1); }

protected:
	virtual int32 GetNumListItems() const
	{
		InterfacePtr<const IPtsRowsData> rows(this, UseDefaultIID());
		return rows != nil ? static_cast<int32>(rows->Get().size()) : 0;
	}

	virtual NodeID_rv GetNthListItem(const int32& nth) const { return PtsRowNodeID::Create(nth); }
};

CREATE_PMINTERFACE(PtsRowsTreeAdapter, kPtsRowsTreeAdapterImpl)

/** Makes a row's widget from kPtsRowNodeRsrcID, whatever row size the
	panel has, and shows a row in it: its name, its checkbox, and ↑ and ↓
	only where it can move. */
class PtsRowsTreeWidgetMgr : public CTreeViewWidgetMgr
{
public:
	PtsRowsTreeWidgetMgr(IPMUnknown* boss) : CTreeViewWidgetMgr(boss, kList) {}

	virtual void RegisterStyles()
	{
		for (int32 style : {kSmallPaletteRowsTreeStyle, kLargePaletteRowsTreeStyle, kTouchPaletteRowsTreeStyle})
		{
			this->RegisterStyleWidget(style, kPtsRowNodeRsrcID, kPtsPluginID);
		}
	}

	virtual bool16 ApplyDataToWidget(const NodeID& node, IPanelControlData* widgets, int32 message) const
	{
		TreeNodePtr<PtsRowNodeID> row(node);
		InterfacePtr<const IPtsRowsData> rows(this, UseDefaultIID());
		if (row == nil || rows == nil || widgets == nil || row->Row() < 0 || row->Row() >= static_cast<int>(rows->Get().size()))
		{
			return kTrue;
		}
		const int n = row->Row();
		const PtsRowShown& shown = rows->Get()[n];
		InterfacePtr<ITextControlData> name(widgets->FindWidget(kPtsRowNameWidgetID), UseDefaultIID());
		if (name != nil)
		{
			PMString text;
			text.SetUTF8String(shown.name);
			text.SetTranslatable(kFalse);
			name->SetString(text, kTrue, kFalse);
		}
		InterfacePtr<ITriStateControlData> check(widgets->FindWidget(kPtsRowCheckWidgetID), UseDefaultIID());
		if (check != nil && (check->IsSelected() != kFalse) != shown.enabled)
		{
			if (shown.enabled)
			{
				check->Select(kTrue, kFalse);
			}
			else
			{
				check->Deselect(kTrue, kFalse);
			}
		}
		// Labelled here: the resource compiler is given ASCII.
		const struct { WidgetID id; const char* label; bool enabled; } buttons[] = {
			{kPtsRowUpWidgetID, "\xE2\x86\x91", n > 0},
			{kPtsRowDownWidgetID, "\xE2\x86\x93", n + 1 < static_cast<int>(rows->Get().size())},
			{kPtsRowRemoveWidgetID, "\xC3\x97", true}};
		for (const auto& button : buttons)
		{
			IControlView* view = widgets->FindWidget(button.id);
			InterfacePtr<ITextControlData> label(view, UseDefaultIID());
			if (label != nil && label->GetString().GetUTF8String() != button.label)
			{
				PMString text;
				text.SetUTF8String(button.label);
				text.SetTranslatable(kFalse);
				label->SetString(text, kTrue, kFalse);
			}
			if (view != nil && (view->IsEnabled() != kFalse) != button.enabled)
			{
				view->Enable(button.enabled);
			}
		}
		return kTrue;
	}
};

CREATE_PMINTERFACE(PtsRowsTreeWidgetMgr, kPtsRowsTreeWidgetMgrImpl)

/** A row's checkbox and buttons: a click is told to the tree view's
	observers (PtsStackView) as a PtsRowAction, with the row of the node
	the control is in. The tree's node widgets are made and deleted as it
	scrolls, so each control observes itself, not the panel. */
class PtsRowControlObserver : public CObserver
{
public:
	PtsRowControlObserver(IPMUnknown* boss) : CObserver(boss) {}

	virtual void AutoAttach()
	{
		InterfacePtr<ISubject> subject(this, UseDefaultIID());
		if (subject == nil)
		{
			return;
		}
		for (const PMIID& protocol : {PMIID(IID_ITRISTATECONTROLDATA), PMIID(IID_IBOOLEANCONTROLDATA)})
		{
			if (!subject->IsAttached(this, protocol))
			{
				subject->AttachObserver(this, protocol);
			}
		}
	}

	virtual void AutoDetach()
	{
		InterfacePtr<ISubject> subject(this, UseDefaultIID());
		if (subject == nil)
		{
			return;
		}
		for (const PMIID& protocol : {PMIID(IID_ITRISTATECONTROLDATA), PMIID(IID_IBOOLEANCONTROLDATA)})
		{
			if (subject->IsAttached(this, protocol))
			{
				subject->DetachObserver(this, protocol);
			}
		}
	}

	virtual void Update(const ClassID& change, ISubject* subject, const PMIID& protocol, void* data)
	{
		PtsRowAction action;
		if (protocol == IID_ITRISTATECONTROLDATA && (change == kTrueStateMessage || change == kFalseStateMessage))
		{
			action.on = change == kTrueStateMessage;
		}
		else if (protocol == IID_IBOOLEANCONTROLDATA && change == kTrueStateMessage)
		{
			action.on = true;
		}
		else
		{
			return;
		}
		InterfacePtr<IControlView> view(this, UseDefaultIID());
		InterfacePtr<IWidgetParent> parent(this, UseDefaultIID());
		InterfacePtr<ITreeNodeIDData> node(parent != nil ? static_cast<ITreeNodeIDData*>(parent->QueryParentFor(IID_ITREENODEIDDATA)) : nil);
		InterfacePtr<IPtsRowsData> rows(parent != nil ? static_cast<IPtsRowsData*>(parent->QueryParentFor(IID_IPTSROWSDATA)) : nil);
		InterfacePtr<ISubject> tree(rows, UseDefaultIID());
		const NodeID none;
		TreeNodePtr<PtsRowNodeID> row(node != nil ? node->Get() : none);
		if (view == nil || tree == nil || row == nil)
		{
			PtsLog("Rows: a click on widget 0x%X not in a row (%s)\n", view != nil ? static_cast<unsigned>(view->GetWidgetID().Get()) : 0,
				   node == nil ? "no node" : tree == nil ? "no tree" : "not a row's node");
			return;
		}
		action.row = row->Row();
		action.control = view->GetWidgetID();
		tree->Change(kPtsRowActionMessage, IID_IPTSROWACTION, &action);
	}
};

CREATE_PMINTERFACE(PtsRowControlObserver, kPtsRowControlObserverImpl)

/** Shows the stack views' rows once InDesign is idle: a row's widget can
	be deleted then, and not while its own click is handled, which crashes
	InDesign. On the session. */
class PtsRowsRefresher : public CIdleTask
{
public:
	PtsRowsRefresher(IPMUnknown* boss) : CIdleTask(boss) {}

	virtual uint32 RunTask(uint32 appFlags, IdleTimer* timeCheck)
	{
		this->UninstallTask();
		PtsStackView::RefreshPending();
		return kEndOfTime;
	}

	virtual const char* TaskName() { return "PTS rows refresher"; }
};

CREATE_PMINTERFACE(PtsRowsRefresher, kPtsRowsRefresherImpl)

// End, PtsRowsTree.cpp.
