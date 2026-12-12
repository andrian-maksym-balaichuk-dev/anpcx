#pragma once

#include <string>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief Hashes data.
	 *
	 * @param data The bytes.
	 * @return The lowercase hex digest.
	 */
	[[nodiscard]] std::string Sha256(std::string_view data);
}
