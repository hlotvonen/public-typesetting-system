//========================================================================================
//
//  Defines IDs used by the Untext plug-in.
//
//========================================================================================

#ifndef __UtxID_h__
#define __UtxID_h__

#include "SDKDef.h"

// Company:
#define kUtxCompanyKey	kSDKDefPlugInCompanyKey		// Company name used internally for menu paths and the like. Must be globally unique, only A-Z, 0-9, space and "_".
#define kUtxCompanyValue	kSDKDefPlugInCompanyValue	// Company name displayed externally.

// Plug-in:
#define kUtxPluginName	"Untext"				// Name of this plug-in.
#define kUtxPrefixNumber	0x1E3000 					// Development placeholder. Obtain a unique prefix from Adobe before distributing this plug-in.
#define kUtxVersion		kSDKDefPluginVersionString	// Version of this plug-in.

// Plug-in Prefix: (please change kUtxPrefixNumber above to modify the prefix.)
#define kUtxPrefix		RezLong(kUtxPrefixNumber)			// The unique numeric prefix for all object model IDs for this plug-in.
#define kUtxStringPrefix	SDK_DEF_STRINGIZE(kUtxPrefixNumber)	// The string equivalent of the unique prefix number for this plug-in.

// Missing plug-in: (see ExtraPluginInfo resource)
#define kUtxMissingPluginURLValue	kSDKDefPartnersStandardValue_enUS	// URL displayed in Missing Plug-in dialog
#define kUtxMissingPluginAlertValue	kSDKDefMissingPluginAlertValue		// Message displayed in Missing Plug-in dialog

// PluginID:
DECLARE_PMID(kPlugInIDSpace, kUtxPluginID, kUtxPrefix + 0)

// ClassIDs: documents store the composer's, so they keep their values.
DECLARE_PMID(kClassIDSpace, kUtxSingleLineComposerBoss, kUtxPrefix + 0)
DECLARE_PMID(kClassIDSpace, kUtxParagraphComposerBoss, kUtxPrefix + 1)
DECLARE_PMID(kClassIDSpace, kUtxModifiersAttrBoss, kUtxPrefix + 2)
DECLARE_PMID(kClassIDSpace, kUtxNewDocResponderBoss, kUtxPrefix + 3)
DECLARE_PMID(kClassIDSpace, kUtxOpenDocResponderBoss, kUtxPrefix + 4)
DECLARE_PMID(kClassIDSpace, kUtxPanelWidgetBoss, kUtxPrefix + 5)
DECLARE_PMID(kClassIDSpace, kUtxStyleDialogPanelBoss, kUtxPrefix + 6)
DECLARE_PMID(kClassIDSpace, kUtxStartupBoss, kUtxPrefix + 7)
DECLARE_PMID(kClassIDSpace, kUtxActionComponentBoss, kUtxPrefix + 8)
DECLARE_PMID(kClassIDSpace, kUtxEditBoxWidgetBoss, kUtxPrefix + 9)
DECLARE_PMID(kClassIDSpace, kUtxNameWidgetBoss, kUtxPrefix + 10)

// InterfaceIDs:
DECLARE_PMID(kInterfaceIDSpace, IID_IUTXSTYLEDIALOGOBSERVER, kUtxPrefix + 0)
DECLARE_PMID(kInterfaceIDSpace, IID_IUTXSTYLEWRITER, kUtxPrefix + 1)
DECLARE_PMID(kInterfaceIDSpace, IID_IUTXSTYLEDIALOGWATCHER, kUtxPrefix + 2)

// ImplementationIDs:
DECLARE_PMID(kImplementationIDSpace, kUtxSingleLineServiceProviderImpl,	kUtxPrefix + 0)
DECLARE_PMID(kImplementationIDSpace, kUtxSingleLineComposerImpl,			kUtxPrefix + 1)
DECLARE_PMID(kImplementationIDSpace, kUtxParagraphServiceProviderImpl,		kUtxPrefix + 2)
DECLARE_PMID(kImplementationIDSpace, kUtxParagraphComposerImpl,				kUtxPrefix + 3)
DECLARE_PMID(kImplementationIDSpace, kUtxModifiersAttrReportImpl,			kUtxPrefix + 4)
DECLARE_PMID(kImplementationIDSpace, kUtxDocResponderImpl,					kUtxPrefix + 5)
DECLARE_PMID(kImplementationIDSpace, kUtxPanelObserverImpl,					kUtxPrefix + 6)
DECLARE_PMID(kImplementationIDSpace, kUtxStyleDialogPanelDataImpl,			kUtxPrefix + 7)
DECLARE_PMID(kImplementationIDSpace, kUtxStyleDialogControllerImpl,		kUtxPrefix + 8)
DECLARE_PMID(kImplementationIDSpace, kUtxStyleDialogObserverImpl,			kUtxPrefix + 9)
DECLARE_PMID(kImplementationIDSpace, kUtxStyleWriterImpl,					kUtxPrefix + 10)
DECLARE_PMID(kImplementationIDSpace, kUtxStyleDialogWatcherImpl,			kUtxPrefix + 11)
DECLARE_PMID(kImplementationIDSpace, kUtxStartupImpl,						kUtxPrefix + 12)
DECLARE_PMID(kImplementationIDSpace, kUtxActionComponentImpl,				kUtxPrefix + 13)
DECLARE_PMID(kImplementationIDSpace, kUtxEditBoxEventHandlerImpl,			kUtxPrefix + 14)
DECLARE_PMID(kImplementationIDSpace, kUtxNameEventHandlerImpl,				kUtxPrefix + 15)

// Messages: an arrow key in a param's field, sent to its observers with a
// UtxNudge (UtxStackView.h).
DECLARE_PMID(kMessageIDSpace, kUtxNudgeMessage, kUtxPrefix + 0)

// ActionIDs:
DECLARE_PMID(kActionIDSpace, kUtxPanelWidgetActionID,		kUtxPrefix + 0)
DECLARE_PMID(kActionIDSpace, kUtxReloadModifiersActionID,	kUtxPrefix + 1)
DECLARE_PMID(kActionIDSpace, kUtxOpenModifierFolderActionID,	kUtxPrefix + 2)

// WidgetIDs:
DECLARE_PMID(kWidgetIDSpace, kUtxPanelWidgetID,				kUtxPrefix + 0)
DECLARE_PMID(kWidgetIDSpace, kUtxStyleNameWidgetID,			kUtxPrefix + 1)
DECLARE_PMID(kWidgetIDSpace, kUtxStackWidgetID,				kUtxPrefix + 2)
DECLARE_PMID(kWidgetIDSpace, kUtxMessageWidgetID,			kUtxPrefix + 3)
DECLARE_PMID(kWidgetIDSpace, kUtxButtonsWidgetID,			kUtxPrefix + 4)
DECLARE_PMID(kWidgetIDSpace, kUtxApplyStyleWidgetID,		kUtxPrefix + 5)
DECLARE_PMID(kWidgetIDSpace, kUtxApplyParagraphsWidgetID,	kUtxPrefix + 6)
DECLARE_PMID(kWidgetIDSpace, kUtxModifierListWidgetID,		kUtxPrefix + 7)
DECLARE_PMID(kWidgetIDSpace, kUtxRowsWidgetID,				kUtxPrefix + 8)
DECLARE_PMID(kWidgetIDSpace, kUtxAddListWidgetID,			kUtxPrefix + 9)
DECLARE_PMID(kWidgetIDSpace, kUtxAddButtonWidgetID,			kUtxPrefix + 10)
DECLARE_PMID(kWidgetIDSpace, kUtxSettingsTitleWidgetID,		kUtxPrefix + 11)
DECLARE_PMID(kWidgetIDSpace, kUtxParamsWidgetID,			kUtxPrefix + 12)
DECLARE_PMID(kWidgetIDSpace, kUtxRevertWidgetID,			kUtxPrefix + 13)
DECLARE_PMID(kWidgetIDSpace, kUtxStyleDialogPanelWidgetID,	kUtxPrefix + 14)

// The panel's rows and params get widget IDs from these, at runtime: row r's
// k-th control is kUtxRowWidgetBase + r * kUtxRowControls + k, param p's
// label kUtxParamWidgetBase + 4 * p, and its controls, one shown at a time,
// + 1 (a text field), + 2 (a checkbox) and + 3 (a menu).
#define kUtxRowWidgetBase		(kUtxPrefix + 64)
#define kUtxRowControls			6
#define kUtxMaxRows				8
#define kUtxParamWidgetBase		(kUtxPrefix + 160)
#define kUtxMaxParams			5

// Views the panel makes at runtime, each with its LocaleIndex.
#define kUtxRowCheckRsrcID		(kSDKDefPanelResourceID + 101)
#define kUtxSmallButtonRsrcID	(kSDKDefPanelResourceID + 102)
#define kUtxLabelRsrcID			(kSDKDefPanelResourceID + 103)
#define kUtxEditRsrcID			(kSDKDefPanelResourceID + 104)
#define kUtxDropDownRsrcID		(kSDKDefPanelResourceID + 105)
#define kUtxNameRsrcID			(kSDKDefPanelResourceID + 106)

// The Untext panel of Paragraph Style Options: its view, and the IDList and
// IDListPair that put it in that dialog.
#define kUtxStyleDialogPanelRsrcID	(kSDKDefPanelResourceID + 110)
#define kUtxStyleDialogIDListRsrcID	kSDKDefIDListPairResourceID

// Other StringKeys:
#define kUtxSingleLineComposerNameStringKey	kUtxStringPrefix "kUtxSingleLineComposerNameStringKey"
#define kUtxParagraphComposerNameStringKey	kUtxStringPrefix "kUtxParagraphComposerNameStringKey"
#define kUtxModifiersAttrNameKey			kUtxStringPrefix "kUtxModifiersAttrNameKey"
#define kUtxPanelTitleKey					kUtxStringPrefix "kUtxPanelTitleKey"
#define kUtxPanelPopupMenuNameKey			kUtxStringPrefix "kUtxPanelPopupMenuNameKey"
#define kUtxAddKey							kUtxStringPrefix "kUtxAddKey"
#define kUtxReloadModifiersKey				kUtxStringPrefix "kUtxReloadModifiersKey"
#define kUtxOpenModifierFolderKey			kUtxStringPrefix "kUtxOpenModifierFolderKey"

// Data format version numbers for the PluginVersion resource
#define kUtxCurrentMajorFormatNumber	RezLong(1)
#define kUtxCurrentMinorFormatNumber	RezLong(0)

#endif // __UtxID_h__
// End, UtxID.h.
