//========================================================================================
//
//  Defines IDs used by the PTS plug-in.
//
//========================================================================================

#ifndef __PtsID_h__
#define __PtsID_h__

#include "SDKDef.h"

// Company:
#define kPtsCompanyKey	"HEIKKI_LOTVONEN"		// Company name used internally for menu paths and the like. Must be globally unique, only A-Z, 0-9, space and "_".
#define kPtsCompanyValue	"Heikki Lotvonen"	// Company name displayed externally.

// Plug-in:
#define kPtsPluginName	"Public Typesetting System"				// Name of this plug-in.
#define kPtsPrefixNumber	0x1EBC00					// Assigned by Adobe, Nov 2026: 0x1EBC00 to 0x1EBCFF. Documents store IDs made from it, so it never changes.
#define kPtsVersion		kSDKDefPluginVersionString	// Version of this plug-in.

// Plug-in Prefix: (please change kPtsPrefixNumber above to modify the prefix.)
#define kPtsPrefix		RezLong(kPtsPrefixNumber)			// The unique numeric prefix for all object model IDs for this plug-in.
#define kPtsStringPrefix	SDK_DEF_STRINGIZE(kPtsPrefixNumber)	// The string equivalent of the unique prefix number for this plug-in.

// Missing plug-in: (see ExtraPluginInfo resource)
#define kPtsMissingPluginURLValue	"https://heikkilotvonen.com"	// URL displayed in Missing Plug-in dialog
#define kPtsMissingPluginAlertValue	"This document uses the Public Typesetting System, a paragraph composer plug-in by Heikki Lotvonen. Install it to set its text as it was set."	// Message displayed in Missing Plug-in dialog

// PluginID:
DECLARE_PMID(kPlugInIDSpace, kPtsPluginID, kPtsPrefix + 0)

// ClassIDs: documents store the composer's, so they keep their values.
DECLARE_PMID(kClassIDSpace, kPtsSingleLineComposerBoss, kPtsPrefix + 0)
DECLARE_PMID(kClassIDSpace, kPtsParagraphComposerBoss, kPtsPrefix + 1)
DECLARE_PMID(kClassIDSpace, kPtsModifiersAttrBoss, kPtsPrefix + 2)
DECLARE_PMID(kClassIDSpace, kPtsNewDocResponderBoss, kPtsPrefix + 3)
DECLARE_PMID(kClassIDSpace, kPtsOpenDocResponderBoss, kPtsPrefix + 4)
DECLARE_PMID(kClassIDSpace, kPtsPanelWidgetBoss, kPtsPrefix + 5)
DECLARE_PMID(kClassIDSpace, kPtsStyleDialogPanelBoss, kPtsPrefix + 6)
DECLARE_PMID(kClassIDSpace, kPtsStartupBoss, kPtsPrefix + 7)
DECLARE_PMID(kClassIDSpace, kPtsActionComponentBoss, kPtsPrefix + 8)
DECLARE_PMID(kClassIDSpace, kPtsEditBoxWidgetBoss, kPtsPrefix + 9)
DECLARE_PMID(kClassIDSpace, kPtsNameWidgetBoss, kPtsPrefix + 10)
DECLARE_PMID(kClassIDSpace, kPtsLengthEditBoxWidgetBoss, kPtsPrefix + 11)
DECLARE_PMID(kClassIDSpace, kPtsSizeEditBoxWidgetBoss, kPtsPrefix + 12)

// InterfaceIDs:
DECLARE_PMID(kInterfaceIDSpace, IID_IPTSSTYLEDIALOGOBSERVER, kPtsPrefix + 0)
DECLARE_PMID(kInterfaceIDSpace, IID_IPTSSTYLEWRITER, kPtsPrefix + 1)
DECLARE_PMID(kInterfaceIDSpace, IID_IPTSSTYLEDIALOGWATCHER, kPtsPrefix + 2)

// ImplementationIDs:
DECLARE_PMID(kImplementationIDSpace, kPtsSingleLineServiceProviderImpl,	kPtsPrefix + 0)
DECLARE_PMID(kImplementationIDSpace, kPtsSingleLineComposerImpl,			kPtsPrefix + 1)
DECLARE_PMID(kImplementationIDSpace, kPtsParagraphServiceProviderImpl,		kPtsPrefix + 2)
DECLARE_PMID(kImplementationIDSpace, kPtsParagraphComposerImpl,				kPtsPrefix + 3)
DECLARE_PMID(kImplementationIDSpace, kPtsModifiersAttrReportImpl,			kPtsPrefix + 4)
DECLARE_PMID(kImplementationIDSpace, kPtsDocResponderImpl,					kPtsPrefix + 5)
DECLARE_PMID(kImplementationIDSpace, kPtsPanelObserverImpl,					kPtsPrefix + 6)
DECLARE_PMID(kImplementationIDSpace, kPtsStyleDialogPanelDataImpl,			kPtsPrefix + 7)
DECLARE_PMID(kImplementationIDSpace, kPtsStyleDialogControllerImpl,		kPtsPrefix + 8)
DECLARE_PMID(kImplementationIDSpace, kPtsStyleDialogObserverImpl,			kPtsPrefix + 9)
DECLARE_PMID(kImplementationIDSpace, kPtsStyleWriterImpl,					kPtsPrefix + 10)
DECLARE_PMID(kImplementationIDSpace, kPtsStyleDialogWatcherImpl,			kPtsPrefix + 11)
DECLARE_PMID(kImplementationIDSpace, kPtsStartupImpl,						kPtsPrefix + 12)
DECLARE_PMID(kImplementationIDSpace, kPtsActionComponentImpl,				kPtsPrefix + 13)
DECLARE_PMID(kImplementationIDSpace, kPtsEditBoxEventHandlerImpl,			kPtsPrefix + 14)
DECLARE_PMID(kImplementationIDSpace, kPtsNameEventHandlerImpl,				kPtsPrefix + 15)

// Messages: an arrow key in a param's field, sent to its observers with a
// PtsNudge (PtsStackView.h).
DECLARE_PMID(kMessageIDSpace, kPtsNudgeMessage, kPtsPrefix + 0)

// ActionIDs:
DECLARE_PMID(kActionIDSpace, kPtsPanelWidgetActionID,		kPtsPrefix + 0)
DECLARE_PMID(kActionIDSpace, kPtsReloadModifiersActionID,	kPtsPrefix + 1)
DECLARE_PMID(kActionIDSpace, kPtsOpenModifierFolderActionID,	kPtsPrefix + 2)

// WidgetIDs:
DECLARE_PMID(kWidgetIDSpace, kPtsPanelWidgetID,				kPtsPrefix + 0)
DECLARE_PMID(kWidgetIDSpace, kPtsStyleNameWidgetID,			kPtsPrefix + 1)
DECLARE_PMID(kWidgetIDSpace, kPtsStackWidgetID,				kPtsPrefix + 2)
DECLARE_PMID(kWidgetIDSpace, kPtsMessageWidgetID,			kPtsPrefix + 3)
DECLARE_PMID(kWidgetIDSpace, kPtsButtonsWidgetID,			kPtsPrefix + 4)
DECLARE_PMID(kWidgetIDSpace, kPtsApplyStyleWidgetID,		kPtsPrefix + 5)
DECLARE_PMID(kWidgetIDSpace, kPtsApplyParagraphsWidgetID,	kPtsPrefix + 6)
DECLARE_PMID(kWidgetIDSpace, kPtsModifierListWidgetID,		kPtsPrefix + 7)
DECLARE_PMID(kWidgetIDSpace, kPtsRowsWidgetID,				kPtsPrefix + 8)
DECLARE_PMID(kWidgetIDSpace, kPtsAddListWidgetID,			kPtsPrefix + 9)
DECLARE_PMID(kWidgetIDSpace, kPtsAddButtonWidgetID,			kPtsPrefix + 10)
DECLARE_PMID(kWidgetIDSpace, kPtsSettingsTitleWidgetID,		kPtsPrefix + 11)
DECLARE_PMID(kWidgetIDSpace, kPtsParamsWidgetID,			kPtsPrefix + 12)
DECLARE_PMID(kWidgetIDSpace, kPtsRevertWidgetID,			kPtsPrefix + 13)
DECLARE_PMID(kWidgetIDSpace, kPtsStyleDialogPanelWidgetID,	kPtsPrefix + 14)
DECLARE_PMID(kWidgetIDSpace, kPtsRowsScrollWidgetID,		kPtsPrefix + 15)
DECLARE_PMID(kWidgetIDSpace, kPtsComposerWidgetID,			kPtsPrefix + 16)

// The panel's rows and params get widget IDs from these, at runtime: row r's
// k-th control is kPtsRowWidgetBase + r * kPtsRowControls + k, param p's
// label kPtsParamWidgetBase + 6 * p, and its controls, one shown at a time,
// + 1 (a text field), + 2 (a checkbox), + 3 (a menu), + 4 (a length's
// measure field) and + 5 (a type size's).
#define kPtsRowWidgetBase		(kPtsPrefix + 64)
#define kPtsRowControls			6
// kPtsVisibleRows rows show a stack of any length, kPtsRowsScrollWidgetID
// scrolling them when it is longer.
#define kPtsVisibleRows			8
#define kPtsParamWidgetBase		(kPtsPrefix + 160)
#define kPtsMaxParams			5

// Views the panel makes at runtime, each with its LocaleIndex.
#define kPtsRowCheckRsrcID		(kSDKDefPanelResourceID + 101)
#define kPtsSmallButtonRsrcID	(kSDKDefPanelResourceID + 102)
#define kPtsLabelRsrcID			(kSDKDefPanelResourceID + 103)
#define kPtsEditRsrcID			(kSDKDefPanelResourceID + 104)
#define kPtsDropDownRsrcID		(kSDKDefPanelResourceID + 105)
#define kPtsNameRsrcID			(kSDKDefPanelResourceID + 106)
#define kPtsScrollBarRsrcID		(kSDKDefPanelResourceID + 107)
#define kPtsLengthRsrcID		(kSDKDefPanelResourceID + 108)
#define kPtsSizeRsrcID			(kSDKDefPanelResourceID + 109)

// The PTS panel of Paragraph Style Options: its view, and the IDList and
// IDListPair that put it in that dialog.
#define kPtsStyleDialogPanelRsrcID	(kSDKDefPanelResourceID + 110)
#define kPtsStyleDialogIDListRsrcID	kSDKDefIDListPairResourceID

// Other StringKeys:
#define kPtsSingleLineComposerNameStringKey	kPtsStringPrefix "kPtsSingleLineComposerNameStringKey"
#define kPtsParagraphComposerNameStringKey	kPtsStringPrefix "kPtsParagraphComposerNameStringKey"
#define kPtsModifiersAttrNameKey			kPtsStringPrefix "kPtsModifiersAttrNameKey"
#define kPtsPanelTitleKey					kPtsStringPrefix "kPtsPanelTitleKey"
#define kPtsPanelPopupMenuNameKey			kPtsStringPrefix "kPtsPanelPopupMenuNameKey"
#define kPtsAddKey							kPtsStringPrefix "kPtsAddKey"
#define kPtsReloadModifiersKey				kPtsStringPrefix "kPtsReloadModifiersKey"
#define kPtsOpenModifierFolderKey			kPtsStringPrefix "kPtsOpenModifierFolderKey"

// Data format version numbers for the PluginVersion resource
#define kPtsCurrentMajorFormatNumber	RezLong(1)
#define kPtsCurrentMinorFormatNumber	RezLong(0)

#endif // __PtsID_h__
// End, PtsID.h.
