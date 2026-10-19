//========================================================================================
//
//  The demo's modifier files, run in QuickJS.
//
//========================================================================================

#ifndef __UtxScript_h__
#define __UtxScript_h__

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UtxEngine.h"

/*	Plain C++ and QuickJS, with no InDesign types, so it is tested outside
	InDesign (indesign/tests). The files are the demo's own, unchanged:
	modifiers/index.js and the modules it imports.

	So far the engine calls a modifier's glue, align and pins, with ctx's
	isLastLine, span and text; lineIndex is -1 and state and lineState are
	empty (plan-develop.md, section 6, step 15). A modifier with any other
	hook is left out until the engine calls it.
*/

/** Where the host's messages go: hooks that throw, modifiers left out. */
typedef std::function<void(const std::string& message)> UtxScriptLog;

/** A QuickJS runtime holding the modifier files. Its modifiers may be used
	from any thread, one call at a time.
*/
class UtxScriptHost
{
public:
	/** Loads index.js from the directory, and the modules it imports from it.
		@param directory IN the folder holding the modifier files.
		@param log IN where messages go later on.
		@param error OUT why the files couldn't be loaded, if they couldn't.
		@return the host, or null.
	*/
	static std::shared_ptr<UtxScriptHost> Load(const std::string& directory, const UtxScriptLog& log, std::string& error);

	/** @return the ids of the modifiers the files define, in their order. */
	std::vector<std::string> GetIDs() const;

	/** A modifier's description, for the panel: { name, params }, its name
		and its own params declaration, as JSON.
		@return false if there is no such modifier. */
	bool Describe(const std::string& id, std::string& json) const;

	/** A modifier from the files.
		@param id IN its id.
		@param params IN a JSON object's text, over the modifier's defaults; empty for none.
		@param error OUT why there is none, if there is none: no such id, a
			hook the engine doesn't call yet, params that aren't an object.
		@return the modifier, or null.
	*/
	std::shared_ptr<const UtxModifier> Find(const std::string& id, const std::string& params, std::string& error) const;

	struct State;

private:
	explicit UtxScriptHost(const std::shared_ptr<State>& state) : fState(state) {}

	std::shared_ptr<State> fState;
};

#endif // __UtxScript_h__
// End, UtxScript.h.
