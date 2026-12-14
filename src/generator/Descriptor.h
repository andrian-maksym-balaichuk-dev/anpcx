#pragma once

#include <registry/Descriptor.h>

#include <cstdint>

namespace anpcx
{
	/**
	 * @brief What a generator is like.
	 */
	enum class GeneratorTrait : std::uint8_t
	{
		MultiConfiguration, /**< the build type is chosen at build time, not at configure */
		ParallelByDefault
	};

	/**
	 * @brief The constant facts about a generator.
	 */
	struct GeneratorDescriptor : Descriptor<GeneratorId>
	{
		EnumSet<GeneratorTrait> traits;
		std::string_view dependencyLog; /**< removable in strict mode for anpcx-managed builds */
	};
}
