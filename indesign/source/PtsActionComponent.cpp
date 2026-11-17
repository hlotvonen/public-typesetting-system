//========================================================================================
//
//  The PTS panel menu's actions.
//
//========================================================================================

#include "VCPlugInHeaders.h"

// Interface includes:
#include "IApplication.h"
#include "IControlView.h"
#include "IDocument.h"
#include "IDocumentList.h"
#include "IGlobalRecompose.h"
#include "IObserver.h"
#include "IPanelMgr.h"

// General includes:
#include "CActionComponent.h"

// Project includes:
#include "PtsID.h"
#include "PtsLog.h"
#include "PtsParagraphSettings.h"

/** Reload Modifiers: loads the modifier files again, the user's changed and
	new ones too (~/Library/Application Support/PTS/modifiers), has every
	open document's text composed again with them, and shows them in the
	PTS panel's Add menu. Paragraph Style Options reads them each time
	it opens. Open Modifiers Folder: opens the folder of the user's
	modifier files in the Finder.
*/
class PtsActionComponent : public CActionComponent
{
public:
	PtsActionComponent(IPMUnknown* boss) : CActionComponent(boss) {}

	void DoAction(IActiveContext* ac, ActionID actionID, GSysPoint mousePoint = kInvalidMousePoint, IPMUnknown* widget = nil)
	{
		if (actionID == kPtsReloadModifiersActionID)
		{
			this->Reload();
		}
		else if (actionID == kPtsOpenModifierFolderActionID && !PtsOpenUserModifierFolder())
		{
			PtsLog("Open Modifiers Folder: couldn't open it\n");
		}
	}

private:
	void Reload()
	{
		PtsLog("Reload Modifiers\n");
		PtsReloadModifiers();
		InterfacePtr<IApplication> application(GetExecutionContextSession()->QueryApplication());
		if (application == nil)
		{
			return;
		}
		InterfacePtr<IDocumentList> documents(application->QueryDocumentList());
		for (int32 i = 0; documents != nil && i < documents->GetDocCount(); i++)
		{
			InterfacePtr<IGlobalRecompose> recompose(documents->GetNthDoc(i), UseDefaultIID());
			if (recompose != nil)
			{
				recompose->RecomposeAllStories();
			}
		}
		// The panel's observer reads the modifiers as it attaches.
		InterfacePtr<IPanelMgr> panels(application->QueryPanelManager());
		IControlView* panel = panels != nil ? panels->GetVisiblePanel(kPtsPanelWidgetID) : nil;
		InterfacePtr<IObserver> observer(panel, IID_IOBSERVER);
		if (observer != nil)
		{
			observer->AutoDetach();
			observer->AutoAttach();
		}
	}
};

CREATE_PMINTERFACE(PtsActionComponent, kPtsActionComponentImpl)

// End, PtsActionComponent.cpp.
