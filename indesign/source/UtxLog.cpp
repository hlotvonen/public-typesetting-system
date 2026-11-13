//========================================================================================
//
//  Diagnostic log for the Untext plug-in.
//
//========================================================================================

#include "VCPlugInHeaders.h"

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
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

	/** How long a flag's answer is kept: it is asked for every line composed,
		and a file system call each time slows composing down. */
	const std::chrono::seconds kFlagLife(1);

	/** Whether each flag's file exists, and when that was looked up. */
	class Flags
	{
	public:
		bool16 Get(const char* name)
		{
			const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
			std::lock_guard<std::mutex> lock(fMutex);
			Flag& flag = fFlags[name];
			if (!flag.checked || now - flag.when >= kFlagLife)
			{
				const std::string path = LogsPath(name);
				flag.on = !path.empty() && ::access(path.c_str(), F_OK) == 0;
				flag.when = now;
				flag.checked = true;
			}
			return flag.on;
		}

	private:
		struct Flag
		{
			bool checked = false;
			bool16 on = kFalse;
			std::chrono::steady_clock::time_point when;
		};
		std::map<std::string, Flag> fFlags;
		std::mutex fMutex;
	};

	Flags& GetFlags()
	{
		static Flags flags;
		return flags;
	}

	const char* const kTimedNames[kUtxTimeCount] = {
		"Recompose", "RebuildLineToFit", "can compose", "settings", "state before", "line start", "read text",
		"tiles", "line breaking", "evaluate line", "paragraph totals", "add runs", "paragraph composed", "damage",
	};

	/** The calls and time of each part since the last report. */
	class Timings
	{
	public:
		void Add(UtxTimed part, std::chrono::steady_clock::time_point start, std::chrono::steady_clock::time_point end)
		{
			fCalls[part]++;
			fNanoseconds[part] += std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
			if (part != kUtxTimeRecompose && part != kUtxTimeRebuild)
			{
				return;
			}
			std::lock_guard<std::mutex> lock(fMutex);
			if (fSince == std::chrono::steady_clock::time_point())
			{
				fSince = start;
			}
			if (end - fSince < std::chrono::seconds(1))
			{
				return;
			}
			std::string report;
			char buffer[128];
			for (int i = 0; i < kUtxTimeCount; i++)
			{
				const long long calls = fCalls[i].exchange(0);
				const long long nanoseconds = fNanoseconds[i].exchange(0);
				if (calls > 0)
				{
					std::snprintf(buffer, sizeof(buffer), "%s%s %lld in %.1f ms", report.empty() ? "" : ", ", kTimedNames[i],
								  calls, nanoseconds / 1e6);
					report += buffer;
				}
			}
			UtxLog("Timing, %.2f s: %s\n", std::chrono::duration<double>(end - fSince).count(), report.c_str());
			fSince = std::chrono::steady_clock::time_point();
		}

	private:
		std::atomic<long long> fCalls[kUtxTimeCount] = {};
		std::atomic<long long> fNanoseconds[kUtxTimeCount] = {};
		std::mutex fMutex;
		std::chrono::steady_clock::time_point fSince;
	};

	Timings& GetTimings()
	{
		static Timings timings;
		return timings;
	}
}

/*
*/
bool16 UtxLogFlag(const char* name)
{
	return GetFlags().Get(name);
}

/*
*/
bool16 UtxLogVerbose()
{
	return UtxLogFlag("Untext.log") && UtxLogFlag("Untext-verbose");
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

/*
*/
UtxTimer::UtxTimer(UtxTimed part) : fPart(part), fOn(UtxLogFlag("Untext-timing") && UtxLogFlag("Untext.log"))
{
	if (fOn)
	{
		fStart = std::chrono::steady_clock::now();
	}
}

/*
*/
UtxTimer::~UtxTimer()
{
	if (fOn)
	{
		GetTimings().Add(fPart, fStart, std::chrono::steady_clock::now());
	}
}

// End, UtxLog.cpp.
