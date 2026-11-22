//========================================================================================
//
//  Each C++ implementation class in the plug-in and its corresponding ImplementationID
//  should be registered in this file.
//
//========================================================================================

REGISTER_PMINTERFACE(PtsSingleLineServiceProvider,	kPtsSingleLineServiceProviderImpl)
REGISTER_PMINTERFACE(PtsSingleLineComposer,		kPtsSingleLineComposerImpl)
REGISTER_PMINTERFACE(PtsParagraphServiceProvider,	kPtsParagraphServiceProviderImpl)
REGISTER_PMINTERFACE(PtsParagraphComposer,			kPtsParagraphComposerImpl)
REGISTER_PMINTERFACE(PtsModifiersAttrReport,		kPtsModifiersAttrReportImpl)
REGISTER_PMINTERFACE(PtsDocResponder,				kPtsDocResponderImpl)
REGISTER_PMINTERFACE(PtsPanelObserver,				kPtsPanelObserverImpl)
REGISTER_PMINTERFACE(PtsStyleDialogPanelData,		kPtsStyleDialogPanelDataImpl)
REGISTER_PMINTERFACE(PtsStyleDialogController,		kPtsStyleDialogControllerImpl)
REGISTER_PMINTERFACE(PtsStyleDialogObserver,		kPtsStyleDialogObserverImpl)
REGISTER_PMINTERFACE(PtsStyleWriter,				kPtsStyleWriterImpl)
REGISTER_PMINTERFACE(PtsStyleDialogWatcher,			kPtsStyleDialogWatcherImpl)
REGISTER_PMINTERFACE(PtsStartup,					kPtsStartupImpl)
REGISTER_PMINTERFACE(PtsActionComponent,			kPtsActionComponentImpl)
REGISTER_PMINTERFACE(PtsEditBoxEventHandler,		kPtsEditBoxEventHandlerImpl)
REGISTER_PMINTERFACE(PtsRowsData,					kPtsRowsDataImpl)
REGISTER_PMINTERFACE(PtsRowsTreeAdapter,			kPtsRowsTreeAdapterImpl)
REGISTER_PMINTERFACE(PtsRowsTreeWidgetMgr,			kPtsRowsTreeWidgetMgrImpl)
REGISTER_PMINTERFACE(PtsRowControlObserver,		kPtsRowControlObserverImpl)
REGISTER_PMINTERFACE(PtsRowsRefresher,				kPtsRowsRefresherImpl)
REGISTER_PMINTERFACE(PtsHeadlineAdornment,			kPtsHeadlineAdornmentImpl)

// End, PtsFactoryList.h.
