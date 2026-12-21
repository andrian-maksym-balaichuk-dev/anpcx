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
		SingleFile,
		AnyExecutable /**< its executables are names of one program */
	};

	/**
	 * @brief Whether a generator is chosen without being named.
	 */
	enum class GeneratorPreference : std::uint8_t
	{
		OnRequest, /**< used when the user names it */
		Automatic  /**< picked when installed */
	};

	/**
	 * @brief A generator a build system works with.
	 */
	struct GeneratorBinding
	{
		GeneratorId id;
		std::string_view name; /**< what that system and `--generator` call it */
		GeneratorPreference preference{ GeneratorPreference::OnRequest };
	};

	/**
	 * @brief What is known about a build system without running anything.
	 */
	struct SystemDescriptor : Descriptor<SystemId>
	{
		std::span<const GeneratorBinding> generators; /**< the registered ones it works with; the first is preferred */
		std::string_view generatorVariable;           /**< environment that names one; may be empty */
		std::span<const std::string_view> targetDefinitions; /**< definitions that choose compiler, platform or ABI */
		IntegrationKind consumes{ IntegrationKind::Toolchain };
		EnumSet<SystemTrait> traits;
	};
}
