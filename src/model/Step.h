#pragma once

#include <chrono>
#include <string>

namespace anpcx
{
	/**
	 * @brief One compile or link step of the build.
	 */
	struct Step
	{
		std::string output;
		std::chrono::milliseconds duration{ 0 };
	};
}
