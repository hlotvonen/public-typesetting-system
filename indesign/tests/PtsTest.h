//========================================================================================
//
//  A few asserts for the plug-in's tests that run without InDesign.
//
//========================================================================================

#ifndef __PtsTest_h__
#define __PtsTest_h__

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace PtsTest
{
	inline int failures = 0;
	inline std::string current;

	inline void Fail(const std::string& message)
	{
		failures++;
		std::printf("  FAIL %s: %s\n", current.c_str(), message.c_str());
	}

	inline void Ok(bool condition, const std::string& message)
	{
		if (!condition)
		{
			Fail(message);
		}
	}

	inline void Near(double actual, double expected, const std::string& message = "")
	{
		if (!(std::abs(actual - expected) < 1e-6))
		{
			char text[256];
			std::snprintf(text, sizeof(text), "%s %g ≠ %g", message.c_str(), actual, expected);
			Fail(text);
		}
	}

	inline void NearAll(const std::vector<double>& actual, const std::vector<double>& expected)
	{
		if (actual.size() < expected.size())
		{
			Fail("too few values");
			return;
		}
		for (size_t k = 0; k < expected.size(); k++)
		{
			Near(actual[k], expected[k], "[" + std::to_string(k) + "]");
		}
	}

	inline void Test(const std::string& name, const std::function<void()>& body)
	{
		current = name;
		const int before = failures;
		body();
		std::printf("%s %s\n", failures == before ? "ok  " : "FAIL", name.c_str());
	}

	/** Prints the summary. @return the exit code. */
	inline int Finish()
	{
		std::printf(failures == 0 ? "All passed\n" : "%d failed\n", failures);
		return failures == 0 ? 0 : 1;
	}
}

#endif // __PtsTest_h__
// End, PtsTest.h.
