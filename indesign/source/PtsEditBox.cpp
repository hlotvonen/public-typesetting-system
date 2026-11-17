//========================================================================================
//
//  A param's field: Up and Down arrow keys step a number. A row's name: a click edits it.
//
//========================================================================================

#include "VCPlugInHeaders.h"

// Interface includes:
#include "IEvent.h"
#include "ISubject.h"
#include "ITextControlData.h"

// General includes:
#include "CEventHandler.h"
#include "CIDEditBoxEventHandler.h"
#include "keyboarddefs.h"

// Project includes:
#include "PtsID.h"
#include "PtsStackView.h"

/** The PTS panel's and Paragraph Style Options' param fields: Up and
	Down step a number param by its step, 10 steps with Shift, as InDesign's
	own number fields do. The field asks its observers (PtsStackView) with
	kPtsNudgeMessage, since only they know the param; a field they don't take
	it for, a text param's, handles the key as any edit box.
*/
class PtsEditBoxEventHandler : public CIDEditBoxEventHandler
{
	typedef CIDEditBoxEventHandler inherited;

public:
	PtsEditBoxEventHandler(IPMUnknown* boss) : inherited(boss) {}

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
		PtsNudge nudge;
		nudge.steps = direction * (event->ShiftKeyDown() ? 10 : 1);
		subject->Change(kPtsNudgeMessage, IID_ITEXTCONTROLDATA, &nudge);
		return nudge.handled ? kTrue : inherited::KeyDown(event);
	}
};

CREATE_PMINTERFACE(PtsEditBoxEventHandler, kPtsEditBoxEventHandlerImpl)

/** A row's modifier name in the PTS panel and Paragraph Style Options:
	a click tells its observers (PtsStackView) as a button's would, and they
	show the modifier's params, as for its Edit button.
*/
class PtsNameEventHandler : public CEventHandler
{
public:
	PtsNameEventHandler(IPMUnknown* boss) : CEventHandler(boss) {}

	virtual bool16 LButtonDn(IEvent* event)
	{
		InterfacePtr<ISubject> subject(this, UseDefaultIID());
		if (subject == nil)
		{
			return kFalse;
		}
		subject->Change(kTrueStateMessage, IID_IBOOLEANCONTROLDATA);
		return kTrue;
	}
};

CREATE_PMINTERFACE(PtsNameEventHandler, kPtsNameEventHandlerImpl)

// End, PtsEditBox.cpp.
