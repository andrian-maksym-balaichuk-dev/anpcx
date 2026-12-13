#pragma once

#include <integration/CompilerFlags.h>
#include <integration/DependencyTargets.h>
#include <integration/MachineFile.h>
#include <integration/Toolchain.h>
#include <model/Configuration.h>

#include <cstddef>
#include <cstdint>
#include <variant>
#include <vector>

namespace anpcx
{
	/**
	 * @brief The provider had nothing to add to the build.
	 */
	struct NoIntegration
	{};

	/**
	 * @brief What a build consumes; exactly one format.
	 */
	using IntegrationData = std::variant<NoIntegration, ToolchainFile, MachineFile, CompilerFlags>;

	/**
	 * @brief Whether an environment had to be installed for this request.
	 */
	enum class EnvironmentStatus : std::uint8_t
	{
		Reused,
		Installed
	};

	/**
	 * @brief What a provider prepared.
	 */
	struct PackageEnvironment
	{
		IntegrationData integration;
		std::vector<DependencyTarget> targets; /**< direct dependencies */
		EnvironmentStatus status{ EnvironmentStatus::Reused };
		BuildType buildType{ BuildType::Default }; /**< what it was prepared for; `Default` when any will do */
	};
}
