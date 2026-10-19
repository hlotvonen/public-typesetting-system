//========================================================================================
//
//  Registers Untext's composers as paragraph composers.
//
//========================================================================================

#include "VCPlugInHeaders.h"

// General includes:
#include "CServiceProvider.h"
#include "TextID.h"
#include "K2Vector.h"

// Project includes:
#include "UtxID.h"

/** Registers a UtxComposer as a kTextEngineService, the ServiceID under
	which all IParagraphComposer services are registered. Also provides
	the name used to identify the composer in the user interface.

	@see IK2ServiceProvider
	@see kTextEngineService
	@see UtxComposer
*/
class UtxServiceProvider : public CServiceProvider
{
public:
	/**	Constructor.
		@param boss interface ptr of boss object on which this interface is aggregated.
	*/
	UtxServiceProvider(IPMUnknown* boss, const char* nameKey) : CServiceProvider(boss), fNameKey(nameKey)
	{
	}

	/** Get the name of the paragraph composer service.
		@param pName OUT string key that is translated to give the name
		of the composer shown in the user interface.
	*/
	virtual void GetName(PMString* pName)
	{
		pName->SetKey(fNameKey);
	}

	/** @return kTextEngineService the ServiceID returned by all IParagraphComposer services.
	*/
	virtual ServiceID GetServiceID(void)
	{
		return kTextEngineService;
	}

	/** @return kFalse.
	*/
	virtual bool16 HasMultipleIDs(void) const
	{
		return kFalse;
	}

	/** This service is registered under the ServiceID kTextEngineService only.
		@param serviceIDs vector to add ServiceID to.
	*/
	virtual void GetServiceIDs(K2Vector<ServiceID>& serviceIDs)
	{
		serviceIDs.push_back(kTextEngineService);
	}

	/** @return kFalse, the composer is not the default IParagraphComposer service.
	*/
	virtual bool16 IsDefaultServiceProvider(void)
	{
		return kFalse;
	}

	/** @return kInstancePerSession.
	*/
	virtual IK2ServiceProvider::InstancePerX GetInstantiationPolicy(void)
	{
		return IK2ServiceProvider::kInstancePerSession;
	}

	/** @return IPlugIn::kMultipleThreads, the composer holds no state of its own.
	*/
	virtual IPlugIn::ThreadingPolicy GetThreadingPolicy() const
	{
		return IPlugIn::kMultipleThreads;
	}

private:
	const char* fNameKey;
};

/** Registers the Untext Single-line Composer. */
class UtxSingleLineServiceProvider : public UtxServiceProvider
{
public:
	UtxSingleLineServiceProvider(IPMUnknown* boss) : UtxServiceProvider(boss, kUtxSingleLineComposerNameStringKey)
	{
	}
};

/** Registers the Untext Paragraph Composer. */
class UtxParagraphServiceProvider : public UtxServiceProvider
{
public:
	UtxParagraphServiceProvider(IPMUnknown* boss) : UtxServiceProvider(boss, kUtxParagraphComposerNameStringKey)
	{
	}
};

/* CREATE_PMINTERFACE
 Binds the C++ implementation class onto its
 ImplementationID making the C++ code callable by the
 application.
*/
CREATE_PMINTERFACE(UtxSingleLineServiceProvider, kUtxSingleLineServiceProviderImpl)
CREATE_PMINTERFACE(UtxParagraphServiceProvider, kUtxParagraphServiceProviderImpl)

// End, UtxServiceProvider.cpp.
