//========================================================================================
//
//  A param's field: Up and Down arrow keys step a number.
//
//========================================================================================

#include "VCPlugInHeaders.h"

// Interface includes:
#include "IEvent.h"
#include "ISubject.h"
#include "ITextControlData.h"

// General includes:
#include "CIDEditBoxEventHandler.h"
#include "keyboarddefs.h"

// Project includes:
#include "UtxID.h"
#include "UtxStackView.h"

/** The Untext panel's and Paragraph Style Options' param fields: Up and
	Down step a number param by its step, 10 steps with Shift, as InDesign's
	own number fields do. The field asks its observers (UtxStackView) with
	kUtxNudgeMessage, since only they know the param; a field they don't take
	it for, a text param's, handles the key as any edit box.
*/
class UtxEditBoxEventHandler : public CIDEditBoxEventHandler
{
	typedef CIDEditBoxEventHandler inherited;

public:
	UtxEditBoxEventHandler(IPMUnknown* boss) : inherited(boss) {}

	virtual bool16 KeyDown(IEvent* event)
	{
		if (event == nil || event->CmdKeyDown() || event->OptionAltKeyDown())
		{
			return inherited::KeyDown(event);
		}
		const VirtualKey key = event->GetVirtualKey();
		const int direction = key == kVirtualUpArrowKey ? 1 : key == kVirtualDownArrowKey ? -1 : 0;
		InterfacePtr<ISubject> subject(this, UseDefaultIID());
		if (direction == 0 || subject == nil)
		{
			return inherited::KeyDown(event);
		}
		UtxNudge nudge;
		nudge.steps = direction * (event->ShiftKeyDown() ? 10 : 1);
		subject->Change(kUtxNudgeMessage, IID_ITEXTCONTROLDATA, &nudge);
		return nudge.handled ? kTrue : inherited::KeyDown(event);
	}
};

CREATE_PMINTERFACE(UtxEditBoxEventHandler, kUtxEditBoxEventHandlerImpl)

// End, UtxEditBox.cpp.
