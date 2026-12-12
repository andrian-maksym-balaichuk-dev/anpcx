#pragma once

#include <cx/build/Build.h>

#include <string>

namespace Cx
{
	// One line for `cx build`, `run` and `test`.
	[[nodiscard]] std::string Summary(const Report& report);

	[[nodiscard]] std::string ToJson(const Report& report);

	// `cx profile build`.
	void PrintProfile(const Report& report);
}
