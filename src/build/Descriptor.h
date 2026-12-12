#pragma once

#include <integration/Kind.h>
#include <registry/Descriptor.h>

namespace anpcx
{
	/**
	 * @brief What a build system is like.
	 */
	enum class SystemTrait : std::uint8_t
	{
		Presets,
		AnyGenerator,     /**< passes on a generator anpcx has not registered */
		GeneratedProject, /**< builds an anpcx.toml project without a build file */
		SingleFile
	};

	/**
	 * @brief A generator a build system works with, under the name that system and `--generator` use.
	 */
	struct GeneratorBinding
	{
		GeneratorId id;
		std::string_view name;
	};

	/**
	 * @brief What is known about a build system without running anything.
	 */
	struct SystemDescriptor : Descriptor<SystemId>
	{
		std::span<const GeneratorBinding> generators; /**< the registered ones it works with; the first is preferred */
		IntegrationKind consumes{ IntegrationKind::Toolchain };
		EnumSet<SystemTrait> traits;
	};
}
