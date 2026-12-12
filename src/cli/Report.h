#pragma once

#include <build/backends/cmake/Build.h>

#include <string>

namespace anpcx
{
	// One line for `anpcx build`, `run` and `test`.
	[[nodiscard]] std::string Summary(const Report& report);

	[[nodiscard]] std::string ToJson(const Report& report);

	// `anpcx profile build`.
	void PrintProfile(const Report& report);
}
