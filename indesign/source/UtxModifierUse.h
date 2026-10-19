//========================================================================================
//
//  A modifier stack as the Untext modifiers attribute holds it.
//
//========================================================================================

#ifndef __UtxModifierUse_h__
#define __UtxModifierUse_h__

#include <string>
#include <vector>

/*	The attribute (UtxModifiersAttr.cpp) holds a stack as a JSON list, as
	the demo keeps one:

		[{ "id": "justify" }, { "id": "center", "enabled": false, "params": {} }]

	A modifier may have "enabled": false, and "params", an object passed to
	the modifier over its defaults. Plain C++, so it is tested outside InDesign.
*/

/** One modifier in a stack. */
struct UtxModifierUse
{
	std::string id;
	bool enabled = true;
	/** The params object as JSON text, or empty for none. */
	std::string params;
};

/** Reads a stack: a JSON list of modifiers.
	@param error OUT why the text couldn't be read, if it couldn't.
	@return false if the text isn't such a list.
*/
bool UtxParseModifierStack(const std::string& text, std::vector<UtxModifierUse>& stack, std::string& error);

/** @return the stack as JSON text, one modifier on a line, for editing. */
std::string UtxStackText(const std::vector<UtxModifierUse>& stack);

#endif // __UtxModifierUse_h__
// End, UtxModifierUse.h.
