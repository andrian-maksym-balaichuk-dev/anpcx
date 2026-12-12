#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	using MakeVariables = std::map<std::string, std::vector<std::string>>;

	// `NAME = words` assignments, expanded as Make would. `predefined` supplies the variables
	// Conan's MakeDeps leaves to the consumer, such as CONAN_LIB_FLAG.
	[[nodiscard]] MakeVariables ParseMakeVariables(std::string_view text, const MakeVariables& predefined);

	// The prerequisites listed in a compiler's -MD dependency file.
	[[nodiscard]] std::vector<std::string> ParseDependencyFile(std::string_view text);
}
