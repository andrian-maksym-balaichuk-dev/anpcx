#pragma once

#include <string>
#include <string_view>

namespace Anpcx
{
	// Lowercase hex digest.
	[[nodiscard]] std::string Sha256(std::string_view data);
}
