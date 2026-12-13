#pragma once

#include <iosfwd>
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

	/**
	 * @brief Hashes what a stream still holds, without loading it whole.
	 *
	 * @param data The bytes.
	 * @return The lowercase hex digest.
	 */
	[[nodiscard]] std::string Sha256(std::istream& data);
}
