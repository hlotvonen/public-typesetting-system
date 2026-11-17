//========================================================================================
//
//  The PTS panel: the selected text's modifier stack, edited in place.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <algorithm>
#include <string>
#include <vector>

// Interface includes:
#include "ISelectionManager.h"
#include "ISelectionMessages.h"
#include "IStyleInfo.h"
#include "ITextAttributeSuite.h"
#include "ITextAttrWideString.h"
#include "ITextAttrClassID.h"

// General includes:
#include "CreateObject.h"
#include "SelectionObserver.h"
#include "StringUtils.h"
#include "WideString.h"

// Project includes:
#include "TextAttrID.h"

#include "PtsID.h"
#include "PtsLog.h"
#include "PtsModifierUse.h"
#include "PtsParagraphSettings.h"
#include "PtsStackView.h"

/** The PTS panel's observer: shows the selected paragraphs' modifier
	stack (their PTS modifiers attribute, PtsModifiersAttr.cpp) in a
	PtsStackView, and applies each edit to them at once, as an override of
	their paragraph style, as the Paragraph panel does. InDesign's Clear
	Overrides takes them back to their style's. Through ITextAttributeSuite
	on the active selection, so each edit can be undone.
*/
class PtsPanelObserver : public ActiveSelectionObserver
{
public:
	PtsPanelObserver(IPMUnknown* boss) : ActiveSelectionObserver(boss), fView(boss, this, IID_IOBSERVER)
	{
		PtsLog("PTS panel: observer %p made, boss %p\n", this, boss);
	}

	virtual ~PtsPanelObserver()
	{
		PtsLog("PTS panel: observer %p deleted\n", this);
	}

	virtual void AutoAttach()
	{
		PtsLog("PTS panel: observer %p attached\n", this);
		ActiveSelectionObserver::AutoAttach();
		fView.Attach();
		this->Load();
	}

	virtual void AutoDetach()
	{
		PtsLog("PTS panel: observer %p detached\n", this);
		fView.Detach();
		fShown = kNothingShown;
		ActiveSelectionObserver::AutoDetach();
	}

	virtual void Update(const ClassID& change, ISubject* subject, const PMIID& protocol, void* data)
	{
		const PtsStackView::Result result = fView.Update(change, subject, protocol, data);
		if (result == PtsStackView::kChanged)
		{
			this->Apply();
		}
		else if (result == PtsStackView::kNotHandled)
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
			fView.SetText(kPtsStyleNameWidgetID, "Select text to see its modifiers");
			fView.SetText(kPtsMessageWidgetID, "");
			fView.SetText(kPtsComposerWidgetID, "");
			this->Show(std::string(), {});
			fView.EnableEditing(kFalse);
			return;
		}
		fView.EnableEditing(kTrue);
		std::string json;
		InterfacePtr<const ITextAttrWideString> value(static_cast<const ITextAttrWideString*>(
			suite->QueryAttributeN(0, kPtsModifiersAttrBoss, IID_ITEXTATTRWIDESTRING)));
		if (value != nil)
		{
			StringUtils::ConvertWideStringToUTF8(value->GetString(), json);
		}
		std::vector<PtsModifierUse> stack;
		std::string error;
		std::string message;
		if (suite->CountAttributes(kPtsModifiersAttrBoss) > 1)
		{
			message = "Different modifiers: an edit gives them all these.";
		}
		else if (!json.empty() && !PtsParseModifierStack(json, stack, error))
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
			const std::string styleStack = PtsStackOfStyle(fCurrentSelection->GetDataBase(), styleUID, &from);
			const bool overridden = suite->CountAttributes(kPtsModifiersAttrBoss) > 1 ||
									PtsNormalStack(styleStack) != PtsNormalStack(json);
			status = styleInfo->GetName().GetUTF8String() +
					 (overridden ? ": overridden" : json.empty() ? ": not set, InDesign's alignment" : ": the style's");
		}
		fView.SetText(kPtsStyleNameWidgetID, status);
		fView.SetText(kPtsMessageWidgetID, message);
		// Modifiers do nothing unless the paragraphs are set with a Public composer.
		std::vector<ClassID> composers;
		for (int32 n = 0; n < suite->CountAttributes(kTextAttrComposerBoss); n++)
		{
			InterfacePtr<const ITextAttrClassID> composer(static_cast<const ITextAttrClassID*>(
				suite->QueryAttributeN(n, kTextAttrComposerBoss, IID_ITEXTATTRCLASSID)));
			composers.push_back(composer != nil ? composer->GetClassData() : kInvalidClass);
		}
		const bool16 hasModifiers = suite->CountAttributes(kPtsModifiersAttrBoss) > 1 ||
									std::any_of(stack.begin(), stack.end(), [](const PtsModifierUse& use) { return use.enabled; });
		fView.SetText(kPtsComposerWidgetID, PtsComposerWarning(hasModifiers, composers));
		this->Show(PtsNormalStack(json), stack);
	}

	void Show(const std::string& normal, const std::vector<PtsModifierUse>& stack)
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
			PtsLog("PTS panel: nothing selected to apply to\n");
			fView.SetText(kPtsMessageWidgetID, "Select text to apply modifiers to.");
			return;
		}
		const std::vector<PtsModifierUse>& stack = fView.GetStack();
		std::string error;
		if (!stack.empty() && !PtsCheckModifierStack(stack, error))
		{
			PtsLog("PTS panel: not applied: %s\n", error.c_str());
			fView.SetText(kPtsMessageWidgetID, "Not applied: " + error);
			return;
		}
		const std::string json = stack.empty() ? std::string() : PtsStackText(stack);
		PtsLog("PTS panel: applies %s\n", json.empty() ? "no modifiers" : json.c_str());
		WideString value;
		StringUtils::ConvertUTF8ToWideString(json, value);
		InterfacePtr<ITextAttrWideString> attribute(static_cast<ITextAttrWideString*>(
			::CreateObject(kPtsModifiersAttrBoss, IID_ITEXTATTRWIDESTRING)));
		if (attribute == nil)
		{
			return;
		}
		attribute->SetString(value);
		// What's shown is what was applied, so the change coming back keeps the controls.
		fShown = PtsNormalStack(json);
		if (suite->ApplyAttribute(attribute) != kSuccess)
		{
			PtsLog("PTS panel: couldn't apply\n");
			fView.SetText(kPtsMessageWidgetID, "Couldn't be applied.");
		}
	}

	PtsStackView fView;
	/** The stack shown, as PtsNormalStack has it. */
	std::string fShown = kNothingShown;
};

CREATE_PMINTERFACE(PtsPanelObserver, kPtsPanelObserverImpl)

// End, PtsPanel.cpp.
