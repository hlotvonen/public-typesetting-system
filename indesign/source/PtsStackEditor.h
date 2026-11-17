//========================================================================================
//
//  Editing a modifier stack against the modifiers' params declarations.
//
//========================================================================================

#ifndef __PtsStackEditor_h__
#define __PtsStackEditor_h__

#include <string>
#include <utility>
#include <vector>

#include "PtsJson.h"
#include "PtsModifierUse.h"

/*	Plain C++, so it is tested outside InDesign. The PTS panel shows a
	stack through it and passes its controls' changes to it.
*/

/** One param a modifier declares (plan.md): its key, and how a control sets it. */
struct PtsParamInfo
{
	std::string key;
	/** "number", "select", "text" or "boolean". */
	std::string type;
	std::string label;
	PtsJson defaultValue;
	/** A number's range; without one, any. */
	bool hasMin = false;
	double min = 0.0;
	bool hasMax = false;
	double max = 0.0;
	/** How far an arrow key moves a number: its step; 1 without one. */
	double step = 1.0;
	/** What a number measures, in points: "length", a horizontal
		distance, or "size", a type size; empty for a plain number. The
		panels show a length or size in the document's units. */
	std::string unit;
	/** A select's options: value and label. */
	std::vector<std::pair<std::string, std::string>> options;
};

/** A modifier as the panel shows it: its id, name and params. */
struct PtsModifierInfo
{
	std::string id;
	std::string name;
	std::vector<PtsParamInfo> params;
};

/** Reads a modifier's description, as the host gives it: { name, params },
	params being the modifier's own declaration.
	@param error OUT why it couldn't be read, if it couldn't.
*/
bool PtsParseModifierInfo(const std::string& id, const std::string& json, PtsModifierInfo& info, std::string& error);

/** A stack being edited: its modifiers in order, which one is selected for
	its params, and each param as its control shows it. A param set to its
	default is left out of the stack's params, as the demo leaves it.
*/
class PtsStackEditor
{
public:
	explicit PtsStackEditor(const std::vector<PtsModifierInfo>& infos = {}) : fInfos(infos) {}

	void SetInfos(const std::vector<PtsModifierInfo>& infos) { fInfos = infos; }
	const std::vector<PtsModifierInfo>& GetInfos() const { return fInfos; }

	/** Starts editing a stack; the first modifier is selected. */
	void SetStack(const std::vector<PtsModifierUse>& stack);
	const std::vector<PtsModifierUse>& GetStack() const { return fStack; }

	int Count() const { return static_cast<int>(fStack.size()); }

	/** @return the description of the modifier in a row, or null if its id isn't known. */
	const PtsModifierInfo* InfoOf(int row) const;

	/** @return the modifier's name, or its id if it isn't known. */
	std::string NameOf(int row) const;

	/** Adds a modifier at the end, on, with its defaults, and selects it.
		@return false if its id isn't known. */
	bool Add(const std::string& id);

	void Remove(int row);

	/** Moves a row up (-1) or down (+1); the selection moves with it. */
	void Move(int row, int delta);

	void SetEnabled(int row, bool enabled);

	/** @return the row whose params are shown, or -1. */
	int GetSelected() const { return fSelected; }
	void Select(int row);

	/** @return a param's value as its control shows it: a number's shortest
		text, a select's value, a text, "true" or "false"; its default if not set. */
	std::string GetParam(int row, const std::string& key) const;

	/** Sets a param from its control.
		@param text IN as GetParam gives it.
		@param error OUT why the value isn't taken, if it isn't: not a
			number, out of its range, not one of its options.
		@return false if it isn't taken.
	*/
	bool SetParam(int row, const std::string& key, const std::string& text, std::string& error);

	/** @return a number param's text moved by steps of its step, within its
		range, from text, or from its value if text isn't a number; empty if
		the param isn't a number. */
	std::string Nudged(int row, const std::string& key, const std::string& text, int steps) const;

private:
	const PtsParamInfo* ParamOf(int row, const std::string& key) const;

	std::vector<PtsModifierInfo> fInfos;
	std::vector<PtsModifierUse> fStack;
	int fSelected = -1;
};

#endif // __PtsStackEditor_h__
// End, PtsStackEditor.h.
