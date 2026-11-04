//========================================================================================
//
//  Each C++ implementation class in the plug-in and its corresponding ImplementationID
//  should be registered in this file.
//
//========================================================================================

REGISTER_PMINTERFACE(UtxSingleLineServiceProvider,	kUtxSingleLineServiceProviderImpl)
REGISTER_PMINTERFACE(UtxSingleLineComposer,		kUtxSingleLineComposerImpl)
REGISTER_PMINTERFACE(UtxParagraphServiceProvider,	kUtxParagraphServiceProviderImpl)
REGISTER_PMINTERFACE(UtxParagraphComposer,			kUtxParagraphComposerImpl)
REGISTER_PMINTERFACE(UtxModifiersAttrReport,		kUtxModifiersAttrReportImpl)
REGISTER_PMINTERFACE(UtxDocResponder,				kUtxDocResponderImpl)
REGISTER_PMINTERFACE(UtxPanelObserver,				kUtxPanelObserverImpl)
REGISTER_PMINTERFACE(UtxStyleDialogPanelData,		kUtxStyleDialogPanelDataImpl)
REGISTER_PMINTERFACE(UtxStyleDialogController,		kUtxStyleDialogControllerImpl)
REGISTER_PMINTERFACE(UtxStyleDialogObserver,		kUtxStyleDialogObserverImpl)
REGISTER_PMINTERFACE(UtxStyleWriter,				kUtxStyleWriterImpl)
REGISTER_PMINTERFACE(UtxStyleDialogWatcher,			kUtxStyleDialogWatcherImpl)
REGISTER_PMINTERFACE(UtxStartup,					kUtxStartupImpl)
REGISTER_PMINTERFACE(UtxActionComponent,			kUtxActionComponentImpl)
REGISTER_PMINTERFACE(UtxEditBoxEventHandler,		kUtxEditBoxEventHandlerImpl)
REGISTER_PMINTERFACE(UtxNameEventHandler,			kUtxNameEventHandlerImpl)

// End, UtxFactoryList.h.
