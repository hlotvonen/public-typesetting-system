//========================================================================================
//
//  The Untext modifiers paragraph attribute: a paragraph's modifier stack.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <string>

// Interface includes:
#include "IAttrReport.h"
#include "ITextAttrWideString.h"

// General includes:
#include "CPMUnknown.h"
#include "StringUtils.h"

// Project includes:
#include "UtxID.h"
#include "UtxModifierUse.h"

/** The Untext modifiers attribute (kUtxModifiersAttrBoss): a paragraph
	attribute that holds the paragraph's modifier stack, a JSON list of
	modifiers (UtxModifierUse.h), in its ITextAttrWideString (the API's
	kTextAttrWideStringImpl). Empty means not set: the paragraph then has
	the modifiers for InDesign's alignment.
	It can be in a paragraph style, so it is inherited through Based On, and
	set on paragraphs as an override. The composer reads it
	(UtxGetParagraphSettings).
*/
class UtxModifiersAttrReport : public CPMUnknown<IAttrReport>
{
public:
	UtxModifiersAttrReport(IPMUnknown* boss) : CPMUnknown<IAttrReport>(boss)
	{
	}

	/** @return kTrue: a paragraph's attribute. */
	virtual bool16 IsParagraphAttribute() const { return kTrue; }

	/** @return kFalse: applying a style replaces it, as other paragraph attributes. */
	virtual bool16 LastsThroughStyleChange() const { return kFalse; }

	virtual IAttrReport::ContinuationType AutomaticContinuation() const { return IAttrReport::kAlwaysContinue; }

	/** @return kTrue: styles hold it. */
	virtual bool16 CanBeInStyle() const { return kTrue; }

	/** @return kRequiresRecomposition: the modifiers change how lines are set. */
	virtual IAttrReport::RecompositionLevel RequiresRecomposition() const { return IAttrReport::kRequiresRecomposition; }

	/** Nothing: the composer reads the attribute itself. */
	virtual void TellComposition(ICompositionStyle* style, IDrawingStyle* draw) const {}

	/** "Untext: justify + center", for style descriptions. */
	virtual void AppendDescription(PMString* into, IDataBase* theDB, const AttributeBossList* attrBossList) const;
};

CREATE_PMINTERFACE(UtxModifiersAttrReport, kUtxModifiersAttrReportImpl)

/*
*/
void UtxModifiersAttrReport::AppendDescription(PMString* into, IDataBase* theDB, const AttributeBossList* attrBossList) const
{
	InterfacePtr<const ITextAttrWideString> value(this, UseDefaultIID());
	if (into == nil || value == nil || value->GetString().empty())
	{
		return;
	}
	std::string json;
	StringUtils::ConvertWideStringToUTF8(value->GetString(), json);
	std::vector<UtxModifierUse> stack;
	std::string error;
	std::string ids;
	if (UtxParseModifierStack(json, stack, error))
	{
		for (const UtxModifierUse& use : stack)
		{
			if (use.enabled)
			{
				ids += (ids.empty() ? "" : " + ") + use.id;
			}
		}
	}
	PMString description(" + Untext: ", PMString::kDontTranslateDuringCall);
	description.Append(PMString(ids.empty() ? "none" : ids.c_str(), PMString::kDontTranslateDuringCall));
	into->Append(description);
}

// End, UtxModifiersAttr.cpp.
