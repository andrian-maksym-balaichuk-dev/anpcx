#pragma once

#include <cstdint>

namespace anpcx
{
	/**
	 * @brief Which files describe the build.
	 */
	enum class BuildOwner : std::uint8_t
	{
		Unspecified,
		Legacy, /**< the project's own, such as CMakeLists.txt */
		Native  /**< anpcx.toml, from which anpcx generates the build */
	};

	/**
	 * @brief Which files declare the dependencies; independent of who describes the build.
	 */
	enum class DependencyOwner : std::uint8_t
	{
		Unspecified,
		Provider, /**< the provider's own manifest, such as a conanfile */
		Anpcx     /**< [dependencies] of anpcx.toml */
	};
}
