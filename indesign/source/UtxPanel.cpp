//========================================================================================
//
//  The Untext panel: the selected text's modifier stack, edited in place.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <string>
#include <vector>

// Interface includes:
#include "ISelectionManager.h"
#include "ISelectionMessages.h"
#include "IStyleInfo.h"
#include "ITextAttributeSuite.h"
#include "ITextAttrWideString.h"

// General includes:
#include "CreateObject.h"
#include "SelectionObserver.h"
#include "StringUtils.h"
#include "WideString.h"

// Project includes:
#include "UtxID.h"
#include "UtxLog.h"
#include "UtxModifierUse.h"
#include "UtxParagraphSettings.h"
#include "UtxStackView.h"

/** The Untext panel's observer: shows the selected paragraphs' modifier
	stack (their Untext modifiers attribute, UtxModifiersAttr.cpp) in a
	UtxStackView, and applies each edit to them at once, as an override of
	their paragraph style, as the Paragraph panel does. InDesign's Clear
	Overrides takes them back to their style's. Through ITextAttributeSuite
	on the active selection, so each edit can be undone.
*/
class UtxPanelObserver : public ActiveSelectionObserver
{
public:
	UtxPanelObserver(IPMUnknown* boss) : ActiveSelectionObserver(boss), fView(boss, this, IID_IOBSERVER)
	{
		UtxLog("Untext panel: observer %p made, boss %p\n", this, boss);
	}

	virtual ~UtxPanelObserver()
	{
		UtxLog("Untext panel: observer %p deleted\n", this);
	}

	virtual void AutoAttach()
	{
		UtxLog("Untext panel: observer %p attached\n", this);
		ActiveSelectionObserver::AutoAttach();
		fView.Attach();
		this->Load();
	}

	virtual void AutoDetach()
	{
		UtxLog("Untext panel: observer %p detached\n", this);
		fView.Detach();
		fShown = kNothingShown;
		ActiveSelectionObserver::AutoDetach();
	}

	virtual void Update(const ClassID& change, ISubject* subject, const PMIID& protocol, void* data)
	{
		const UtxStackView::Result result = fView.Update(change, subject, protocol, data);
		if (result == UtxStackView::kChanged)
		{
			this->Apply();
		}
		else if (result == UtxStackView::kNotHandled)
		{
			ActiveSelectionObserver::Update(change, subject, protocol, data);
		}
	}

protected:
	virtual void HandleSelectionChanged(const ISelectionMessage* message)
	{
		this->Load();
	}

	virtual void HandleSelectionAttributeChanged(const ISelectionMessage* message)
	{
		if (message != nil && message->WasSuiteAffected(ITextAttributeSuite::kDefaultIID))
		{
			this->Load();
		}
	}

private:
	/** fShown when no stack is shown yet. */
	static constexpr const char* kNothingShown = "\x01";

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

	/** Shows the selection's stack. The rows are made again only if it isn't
		the one shown: an edit applied comes back here, and the control being
		edited stays as it is. */
	void Load()
	{
		InterfacePtr<ITextAttributeSuite> suite(this->QuerySuite());
		if (suite == nil)
		{
			fView.SetText(kUtxStyleNameWidgetID, "Select text to see its modifiers");
			fView.SetText(kUtxMessageWidgetID, "");
			this->Show(std::string(), {});
			fView.EnableEditing(kFalse);
			return;
		}
		fView.EnableEditing(kTrue);
		std::string json;
		InterfacePtr<const ITextAttrWideString> value(static_cast<const ITextAttrWideString*>(
			suite->QueryAttributeN(0, kUtxModifiersAttrBoss, IID_ITEXTATTRWIDESTRING)));
		if (value != nil)
		{
			StringUtils::ConvertWideStringToUTF8(value->GetString(), json);
		}
		std::vector<UtxModifierUse> stack;
		std::string error;
		std::string message;
		if (suite->CountAttributes(kUtxModifiersAttrBoss) > 1)
		{
			message = "Different modifiers: an edit gives them all these.";
		}
		else if (!json.empty() && !UtxParseModifierStack(json, stack, error))
		{
			message = "Can't be read: " + error;
		}

		// Whether the paragraphs have their style's stack, or override it.
		std::string status = "Several paragraph styles";
		const UID styleUID = this->StyleOf(suite);
		InterfacePtr<IStyleInfo> styleInfo(fCurrentSelection->GetDataBase(), styleUID, UseDefaultIID());
		if (styleUID != kInvalidUID && styleInfo != nil)
		{
			std::string from;
			const std::string styleStack = UtxStackOfStyle(fCurrentSelection->GetDataBase(), styleUID, &from);
			const bool overridden = suite->CountAttributes(kUtxModifiersAttrBoss) > 1 ||
									UtxNormalStack(styleStack) != UtxNormalStack(json);
			status = styleInfo->GetName().GetUTF8String() +
					 (overridden ? ": overridden" : json.empty() ? ": not set, InDesign's alignment" : ": the style's");
		}
		fView.SetText(kUtxStyleNameWidgetID, status);
		fView.SetText(kUtxMessageWidgetID, message);
		this->Show(UtxNormalStack(json), stack);
	}

	void Show(const std::string& normal, const std::vector<UtxModifierUse>& stack)
	{
		if (normal != fShown)
		{
			fShown = normal;
			fView.Show(stack);
		}
	}

	/** Applies the edited stack to the selected paragraphs. With no modifiers,
		they have none: the override is empty, not the style's. */
	void Apply()
	{
		InterfacePtr<ITextAttributeSuite> suite(this->QuerySuite());
		if (suite == nil || !suite->CanApplyAttributes())
		{
			UtxLog("Untext panel: nothing selected to apply to\n");
			fView.SetText(kUtxMessageWidgetID, "Select text to apply modifiers to.");
			return;
		}
		const std::vector<UtxModifierUse>& stack = fView.GetStack();
		std::string error;
		if (!stack.empty() && !UtxCheckModifierStack(stack, error))
		{
			UtxLog("Untext panel: not applied: %s\n", error.c_str());
			fView.SetText(kUtxMessageWidgetID, "Not applied: " + error);
			return;
		}
		const std::string json = stack.empty() ? std::string() : UtxStackText(stack);
		UtxLog("Untext panel: applies %s\n", json.empty() ? "no modifiers" : json.c_str());
		WideString value;
		StringUtils::ConvertUTF8ToWideString(json, value);
		InterfacePtr<ITextAttrWideString> attribute(static_cast<ITextAttrWideString*>(
			::CreateObject(kUtxModifiersAttrBoss, IID_ITEXTATTRWIDESTRING)));
		if (attribute == nil)
		{
			return;
		}
		attribute->SetString(value);
		// What's shown is what was applied, so the change coming back keeps the controls.
		fShown = UtxNormalStack(json);
		if (suite->ApplyAttribute(attribute) != kSuccess)
		{
			UtxLog("Untext panel: couldn't apply\n");
			fView.SetText(kUtxMessageWidgetID, "Couldn't be applied.");
		}
	}

	UtxStackView fView;
	/** The stack shown, as UtxNormalStack has it. */
	std::string fShown = kNothingShown;
};

CREATE_PMINTERFACE(UtxPanelObserver, kUtxPanelObserverImpl)

// End, UtxPanel.cpp.
