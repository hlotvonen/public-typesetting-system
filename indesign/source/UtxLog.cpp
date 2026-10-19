//========================================================================================
//
//  Diagnostic log for the Untext plug-in.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>

// Project includes:
#include "UtxLog.h"

namespace
{
	/** @return the path of a file in ~/Library/Logs, or "" if there is no home folder. */
	std::string LogsPath(const char* name)
	{
		const char* home = ::getenv("HOME");
		if (home == nil)
		{
			return std::string();
		}
		return std::string(home) + "/Library/Logs/" + name;
	}
}

/*
*/
bool16 UtxLogFlag(const char* name)
{
	const std::string path = LogsPath(name);
	return !path.empty() && ::access(path.c_str(), F_OK) == 0;
}

/*
*/
void UtxLog(const char* format, ...)
{
	if (!UtxLogFlag("Untext.log"))
	{
		return;
	}
	FILE* file = ::fopen(LogsPath("Untext.log").c_str(), "a");
	if (file == nil)
	{
		return;
	}
	va_list args;
	va_start(args, format);
	::vfprintf(file, format, args);
	va_end(args);
	::fclose(file);
}

// End, UtxLog.cpp.
