//========================================================================================
//
//  A modifier stack's rows and params, in a panel's widgets.
//
//========================================================================================

#ifndef __PtsStackView_h__
#define __PtsStackView_h__

#include <string>
#include <utility>
#include <vector>

#include "PtsStackEditor.h"

class IControlView;
class IDataBase;
class IObserver;
class ISubject;
struct PtsRowAction;

/** An Up or Down arrow key in a param's field (PtsEditBox.cpp), sent to its
	observers as kPtsNudgeMessage: steps, from the field's number, and
	whether the view took it, which it does for a number param. */
struct PtsNudge
{
	int steps = 0;
	bool handled = false;
};

/** Shows a stack in a panel and turns its controls' changes into edits:
	a row per modifier (a checkbox, its name, ↑, ↓, ×) in a tree view,
	which scrolls, the selected row's params, kPtsMaxParams at a time with a
	scroll bar beside them when there are more, and an Add menu and button.
	The panel has the widgets kPtsRowsWidgetID, the rows' tree view
	(PtsRowsTree.h), kPtsParamsWidgetID, which the params are made in at
	runtime, and kPtsAddListWidgetID, kPtsAddButtonWidgetID,
	kPtsSettingsTitleWidgetID and kPtsMessageWidgetID. Both the PTS panel
	and the PTS panel of Paragraph Style Options use one.

	The rows are shown once InDesign is idle (RefreshPending), never while
	a control's click is handled: the tree view deletes a removed row's
	widget, and deleting the widget whose click is being handled crashes
	InDesign.
*/
class PtsStackView
{
public:
	/** @param panel IN the panel's boss, with its IPanelControlData.
		@param observer IN what observes its controls, as observerIID: an
			interface on the panel's boss, which outlives the view.
	*/
	PtsStackView(IPMUnknown* panel, IObserver* observer, const PMIID& observerIID);
	~PtsStackView();

	/** Lists the modifiers there are, makes the params' controls the first time, and observes them and the rows. */
	void Attach();

	/** Stops observing every control. The params' controls stay, for the panel's next Attach. */
	void Detach();

	/** Shows a stack, unedited, its first row's params. */
	void Show(const std::vector<PtsModifierUse>& stack);

	const std::vector<PtsModifierUse>& GetStack() const { return fEditor.GetStack(); }

	/** Enables or disables adding. */
	void EnableEditing(bool16 enable);

	/** Sets a static text in the panel. */
	void SetText(const WidgetID& id, const std::string& utf8);

	enum Result
	{
		/** Not one of the view's controls. */
		kNotHandled,
		/** One of them, but the stack is the same: another row's params shown, an invalid value. */
		kHandled,
		/** The stack changed. */
		kChanged
	};

	/** Passes on an observer's Update for one of the view's controls.
		@param data IN the Update's data: a PtsNudge for kPtsNudgeMessage,
			a PtsRowAction for kPtsRowActionMessage. */
	Result Update(const ClassID& change, ISubject* subject, const PMIID& protocol, void* data = nil);

	/** Shows the rows of every view that has changed them since: for the
		idle task that runs once InDesign is idle (PtsRowsRefresher). */
	static void RefreshPending();

private:
	IControlView* Find(const WidgetID& id) const;
	void Attach(IControlView* view, const PMIID& protocol);
	void Detach(IControlView* view, const PMIID& protocol);
	IControlView* Make(const WidgetID& containerID, RsrcID rsrcID, const WidgetID& id, const PMRect& frame,
					   const PMIID& protocol, int& made);
	std::string Describe(const WidgetID& id) const;
	void MakeParams();
	void FillAddList();
	void Rebuild();
	void RebuildParams();
	void RefreshRows();
	int ParamOf(const WidgetID& id) const;
	int PartOf(const WidgetID& id) const;
	const PtsParamInfo* ParamInfoOf(int param) const;
	Result Clicked(const WidgetID& id);
	Result Toggled(const WidgetID& id, bool on);
	Result ParamChanged(const WidgetID& id, const std::string& text);
	Result Nudged(IControlView* view, PtsNudge& nudge);
	Result MeasureChanged(IControlView* view);
	Result Chose(const WidgetID& id, IControlView* view);
	Result RowAction(const PtsRowAction& action);
	Result SelectionChanged(IControlView* tree);

	IPMUnknown* fPanel;
	IObserver* fObserver;
	PMIID fObserverIID;
	PtsStackEditor fEditor;
	/** A row to scroll to, the next time the rows are shown; -1 for none. */
	int fReveal = -1;
	/** The rows are being shown: the tree's selection messages then aren't the user's. */
	bool fRefreshing = false;
	/** The first param shown, scrolled to with the params' scroll bar, and
		the row it is for: another row's params start at the first. */
	int fParamTop = 0;
	int fParamTopRow = -1;
	/** The rows' tree view and params' controls, and what they are observed for. */
	std::vector<std::pair<WidgetID, PMIID>> fAttached;
};

/** The stack a paragraph style gives its text: its own PTS modifiers
	attribute, else its Based On style's, and so on.
	@param from OUT if not null, the name of the style it is set in; empty if none sets it.
	@return the stack's JSON; empty if none sets it.
*/
std::string PtsStackOfStyle(IDataBase* db, UID styleUID, std::string* from = nullptr);

/** The composer a paragraph style gives its text: its own, else its Based
	On style's, and so on; kInvalidClass if none sets it. */
ClassID PtsComposerOfStyle(IDataBase* db, UID styleUID);

/** @return kTrue for the Public Paragraph and Single-line Composers, which modifiers need. */
bool16 PtsIsPublicComposer(const ClassID& composer);

/** The panels' warning about the composer: empty unless the text has
	modifiers and not every composer it has is a Public one.
	@param composers IN the text's composers, one each for paragraphs with
		different ones; kInvalidClass for one not known.
	@param style IN kTrue for a paragraph style's composer, kFalse for the selected paragraphs'. */
std::string PtsComposerWarning(bool16 hasModifiers, const std::vector<ClassID>& composers, bool16 style = kFalse);

/** @return the stack's JSON as PtsStackText writes it, to compare stacks; as given if it can't be read. */
std::string PtsNormalStack(const std::string& json);

#endif // __PtsStackView_h__
// End, PtsStackView.h.
