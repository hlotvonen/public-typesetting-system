//========================================================================================
//
//  A modifier stack's rows and params, in a panel's widgets.
//
//========================================================================================

#ifndef __UtxStackView_h__
#define __UtxStackView_h__

#include <string>
#include <utility>
#include <vector>

#include "UtxStackEditor.h"

class IControlView;
class IDataBase;
class IObserver;
class ISubject;

/** An Up or Down arrow key in a param's field (UtxEditBox.cpp), sent to its
	observers as kUtxNudgeMessage: steps, from the field's number, and
	whether the view took it, which it does for a number param. */
struct UtxNudge
{
	int steps = 0;
	bool handled = false;
};

/** Shows a stack in a panel and turns its controls' changes into edits:
	a row per modifier (a checkbox, its name, Edit, ↑, ↓, ×), the
	edited row's params, and an Add menu and button. The panel has the
	widgets kUtxRowsWidgetID and kUtxParamsWidgetID, which the rows and
	params are made in at runtime, and kUtxAddListWidgetID,
	kUtxAddButtonWidgetID, kUtxSettingsTitleWidgetID and kUtxMessageWidgetID.
	Both the Untext panel and the Untext panel of Paragraph Style Options
	use one.
*/
class UtxStackView
{
public:
	/** @param panel IN the panel's boss, with its IPanelControlData.
		@param observer IN what observes its controls, as observerIID: an
			interface on the panel's boss, which outlives the view.
	*/
	UtxStackView(IPMUnknown* panel, IObserver* observer, const PMIID& observerIID);
	~UtxStackView();

	/** Lists the modifiers there are, makes the rows' and params' controls the first time, and observes them. */
	void Attach();

	/** Stops observing every control. The rows' and params' controls stay, for the panel's next Attach. */
	void Detach();

	/** Shows a stack, unedited, its first row's params. */
	void Show(const std::vector<UtxModifierUse>& stack);

	const std::vector<UtxModifierUse>& GetStack() const { return fEditor.GetStack(); }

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
		@param data IN the Update's data: a UtxNudge for kUtxNudgeMessage. */
	Result Update(const ClassID& change, ISubject* subject, const PMIID& protocol, void* data = nil);

private:
	IControlView* Find(const WidgetID& id) const;
	void Attach(IControlView* view, const PMIID& protocol);
	void Detach(IControlView* view, const PMIID& protocol);
	IControlView* Make(const WidgetID& containerID, RsrcID rsrcID, const WidgetID& id, const PMRect& frame,
					   const PMIID& protocol, int& made);
	std::string Describe(const WidgetID& id) const;
	void MakeRowsAndParams();
	void FillAddList();
	void Rebuild();
	void RebuildParams();
	int RowOf(const WidgetID& id, int* control) const;
	int ParamOf(const WidgetID& id) const;
	const UtxParamInfo* ParamInfoOf(int param) const;
	Result Clicked(const WidgetID& id);
	Result Toggled(const WidgetID& id, bool on);
	Result ParamChanged(const WidgetID& id, const std::string& text);
	Result Nudged(IControlView* view, UtxNudge& nudge);
	Result Chose(const WidgetID& id, IControlView* view);

	IPMUnknown* fPanel;
	IObserver* fObserver;
	PMIID fObserverIID;
	UtxStackEditor fEditor;
	/** The rows' and params' controls, and what they are observed for. */
	std::vector<std::pair<WidgetID, PMIID>> fAttached;
};

/** The stack a paragraph style gives its text: its own Untext modifiers
	attribute, else its Based On style's, and so on.
	@param from OUT if not null, the name of the style it is set in; empty if none sets it.
	@return the stack's JSON; empty if none sets it.
*/
std::string UtxStackOfStyle(IDataBase* db, UID styleUID, std::string* from = nullptr);

/** @return the stack's JSON as UtxStackText writes it, to compare stacks; as given if it can't be read. */
std::string UtxNormalStack(const std::string& json);

#endif // __UtxStackView_h__
// End, UtxStackView.h.
