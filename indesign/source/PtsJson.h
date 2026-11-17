//========================================================================================
//
//  JSON: the modifier file, params and modifiers' state.
//
//========================================================================================

#ifndef __PtsJson_h__
#define __PtsJson_h__

#include <string>
#include <utility>
#include <vector>

/*	Plain C++, so it is tested outside InDesign. */

/** A JSON value. */
struct PtsJson
{
	enum Type { kNull, kBool, kNumber, kString, kArray, kObject };

	Type type = kNull;
	bool flag = false;
	double number = 0.0;
	std::string string;
	std::vector<PtsJson> array;
	std::vector<std::pair<std::string, PtsJson>> object;

	/** @return the member with that name, or null if there is none. */
	const PtsJson* Find(const std::string& name) const
	{
		for (const std::pair<std::string, PtsJson>& member : object)
		{
			if (member.first == name)
			{
				return &member.second;
			}
		}
		return nullptr;
	}
};

/** Reads JSON text: RFC 8259, enough for a settings file.
	@param error OUT what's wrong and on which line, if it can't be read.
	@return false if the text isn't JSON.
*/
bool PtsParseJson(const std::string& text, PtsJson& value, std::string& error);

/** @return the value as JSON text, with no spaces; numbers that aren't
	finite as null, as JSON.stringify writes them. */
std::string PtsJsonText(const PtsJson& value);

/** Merges JSON objects as Object.assign({}, ...objects) does: each one's
	members over the ones before. Empty texts and anything not an object
	are left out.
	@return the merged object's text, or empty if it has no members.
*/
std::string PtsMergeObjects(const std::vector<std::string>& objects);

#endif // __PtsJson_h__
// End, PtsJson.h.
