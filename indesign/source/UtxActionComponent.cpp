//========================================================================================
//
//  The Untext panel menu's actions.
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
#include "UtxID.h"
#include "UtxLog.h"
#include "UtxParagraphSettings.h"

/** Reload Modifiers: loads the modifier files again, the user's changed and
	new ones too (~/Library/Application Support/Untext/modifiers), has every
	open document's text composed again with them, and shows them in the
	Untext panel's Add menu. Paragraph Style Options reads them each time
	it opens. Open Modifiers Folder: opens the folder of the user's
	modifier files in the Finder.
*/
class UtxActionComponent : public CActionComponent
{
public:
	UtxActionComponent(IPMUnknown* boss) : CActionComponent(boss) {}

	void DoAction(IActiveContext* ac, ActionID actionID, GSysPoint mousePoint = kInvalidMousePoint, IPMUnknown* widget = nil)
	{
		if (actionID == kUtxReloadModifiersActionID)
		{
			this->Reload();
		}
		else if (actionID == kUtxOpenModifierFolderActionID && !UtxOpenUserModifierFolder())
		{
			UtxLog("Open Modifiers Folder: couldn't open it\n");
		}
	}

private:
	void Reload()
	{
		UtxLog("Reload Modifiers\n");
		UtxReloadModifiers();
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
		IControlView* panel = panels != nil ? panels->GetVisiblePanel(kUtxPanelWidgetID) : nil;
		InterfacePtr<IObserver> observer(panel, IID_IOBSERVER);
		if (observer != nil)
		{
			observer->AutoDetach();
			observer->AutoAttach();
		}
	}
};

CREATE_PMINTERFACE(UtxActionComponent, kUtxActionComponentImpl)

// End, UtxActionComponent.cpp.
