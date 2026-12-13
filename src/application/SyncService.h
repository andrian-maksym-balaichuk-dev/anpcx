#pragma once

#include <application/Components.h>
#include <model/Configuration.h>

#include <filesystem>
#include <optional>

namespace anpcx
{
	/**
	 * @brief What `sync` did for a project.
	 */
	struct Synchronized
	{
		std::size_t dependencies{ 0 };
		BuildType buildType{ BuildType::Default }; /**< `Default` when the packages serve every type */
	};

	/**
	 * @brief Installs a project's dependencies without building.
	 *
	 * @param components The registry.
	 * @param project The project.
	 * @param options What the user asked for.
	 * @return What was installed; empty when the project has no dependencies anpcx manages, and an error when its
	 *         provider cannot install them without a build.
	 */
	[[nodiscard]] Result<std::optional<Synchronized>>
	SynchronizeProject(const Components& components, const Project& project, const BuildOptions& options);

	/**
	 * @brief Writes anpcx.lock.
	 *
	 * @param components The registry.
	 * @param project The project.
	 * @param options What the user asked for.
	 * @param pins Keep locked versions (`lock`) or resolve again (`update`).
	 * @return The lockfile; empty when there is nothing to lock.
	 */
	[[nodiscard]] Result<std::optional<std::filesystem::path>>
	LockProject(const Components& components, const Project& project, const BuildOptions& options, PinPolicy pins);
}
