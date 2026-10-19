//========================================================================================
//
//  Stops the linker dead stripping the plug-in's implementations.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include "InterfaceFactory.h"

extern bool16 gFalse;

/** DontDeadStrip
	references all implementations to stop the compiler dead stripping them from the executable image.
*/
void DontDeadStrip();

void DontDeadStrip()
{
	if (gFalse)
	{
#include "UtxFactoryList.h"
	}
}

// End, UtxNoStrip.cpp.
