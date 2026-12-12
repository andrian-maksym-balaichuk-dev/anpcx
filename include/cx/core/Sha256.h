#pragma once

#include <string>
#include <string_view>

namespace Cx
{
	// Lowercase hex digest.
	[[nodiscard]] std::string Sha256(std::string_view data);
}
