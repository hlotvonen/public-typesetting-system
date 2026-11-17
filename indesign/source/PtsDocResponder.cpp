//========================================================================================
//
//  Gives each document the PTS modifiers attribute's default.
//
//========================================================================================

#include "VCPlugInHeaders.h"

// Interface includes:
#include "IDocument.h"
#include "IDocumentSignalData.h"
#include "ISignalMgr.h"
#include "IStyleGroupManager.h"
#include "ITextAttributes.h"
#include "IWorkspace.h"

// General includes:
#include "CreateObject.h"
#include "CResponder.h"
#include "DocumentID.h"

// Project includes:
#include "PtsID.h"

/** After a document is made or opened, adds the PTS modifiers
	attribute, not set, to its root paragraph style and its text defaults, as
	the SDK's BasicTextAdornment does for its attribute, so every paragraph has
	a value to inherit. Doesn't mark the document as changed.
*/
class PtsDocResponder : public CResponder
{
public:
	PtsDocResponder(IPMUnknown* boss) : CResponder(boss)
	{
	}

	virtual void Respond(ISignalMgr* signalMgr);

private:
	void AddIfMissing(ITextAttributes* textAttributes);
};

CREATE_PMINTERFACE(PtsDocResponder, kPtsDocResponderImpl)

/*
*/
void PtsDocResponder::Respond(ISignalMgr* signalMgr)
{
	do
	{
		InterfacePtr<IDocumentSignalData> documentSignalData(signalMgr, UseDefaultIID());
		if (documentSignalData == nil)
		{
			break;
		}
		InterfacePtr<IDocument> document(documentSignalData->GetDocument(), UseDefaultIID());
		if (document == nil)
		{
			break;
		}
		InterfacePtr<IWorkspace> workspace(document->GetDocWorkSpace(), UseDefaultIID());
		if (workspace == nil)
		{
			break;
		}
		IDataBase* db = ::GetDataBase(workspace);
		IDataBase::SaveRestoreModifiedState saveRestoreModifiedState(db);

		InterfacePtr<IStyleGroupManager> paragraphStyles(workspace, IID_IPARASTYLEGROUPMANAGER);
		if (paragraphStyles == nil || paragraphStyles->GetRootStyleUID() == kInvalidUID)
		{
			break;
		}
		InterfacePtr<ITextAttributes> rootAttributes(db, paragraphStyles->GetRootStyleUID(), UseDefaultIID());
		if (rootAttributes != nil)
		{
			this->AddIfMissing(rootAttributes);
		}
		InterfacePtr<ITextAttributes> defaultAttributes(workspace, UseDefaultIID());
		if (defaultAttributes != nil)
		{
			this->AddIfMissing(defaultAttributes);
		}
	} while (false);
}

/*
*/
void PtsDocResponder::AddIfMissing(ITextAttributes* textAttributes)
{
	InterfacePtr<const IPMUnknown> exists(textAttributes->QueryByClassID(kPtsModifiersAttrBoss, IID_IUNKNOWN));
	if (exists != nil)
	{
		return;
	}
	InterfacePtr<IPMUnknown> attribute(::CreateObject(kPtsModifiersAttrBoss));
	if (attribute != nil)
	{
		textAttributes->ApplyAttribute(attribute, kPtsModifiersAttrBoss);
	}
}

// End, PtsDocResponder.cpp.
