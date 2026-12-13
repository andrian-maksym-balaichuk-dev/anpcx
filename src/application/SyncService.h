#pragma once

#include <application/Components.h>
#include <model/Configuration.h>
#include <model/DependencyGraph.h>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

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
	 * @brief Hears what was decided on the way, before the package manager runs.
	 */
	using NoteSink = std::function<void(const std::vector<std::string>&)>;

	/**
	 * @brief Installs a project's dependencies without building.
	 *
	 * @param components The registry.
	 * @param project The project.
	 * @param options What the user asked for.
	 * @param notes Told what was decided; may be empty.
	 * @return What was installed; empty when the project has no dependencies anpcx manages, and an error when its
	 *         provider cannot install them without a build.
	 */
	[[nodiscard]] Result<std::optional<Synchronized>>
	SynchronizeProject(const Components& components, const Project& project, const BuildOptions& options, const NoteSink& notes = {});

	/**
	 * @brief Whether an edit of anpcx.toml is installed before it is kept.
	 */
	enum class SyncPolicy : std::uint8_t
	{
		AfterEdit,
		None
	};

	/**
	 * @brief Turns the text of anpcx.toml into the new one.
	 */
	using ManifestEdit = std::function<Result<std::string>(const std::string&)>;

	/**
	 * @brief Changes anpcx.toml as one step: the new text is installed first and written only if that worked, so a
	 *        failure or a killed process leaves the manifest as it was.
	 *
	 * @param components The registry.
	 * @param project A project that has an anpcx.toml.
	 * @param options What the user asked for.
	 * @param sync Whether to install.
	 * @param edit The change.
	 * @return An error when the change or the installation fails.
	 */
	[[nodiscard]] Result<>
	EditProject(const Components& components, const Project& project, const BuildOptions& options, SyncPolicy sync, const ManifestEdit& edit);

	/**
	 * @brief Writes anpcx.lock.
	 *
	 * @param components The registry.
	 * @param project The project.
	 * @param options What the user asked for.
	 * @param pins Keep locked versions (`lock`) or resolve again (`update`).
	 * @param notes Told what was decided; may be empty.
	 * @return The lockfile; empty when there is nothing to lock.
	 */
	[[nodiscard]] Result<std::optional<std::filesystem::path>>
	LockProject(const Components& components, const Project& project, const BuildOptions& options, PinPolicy pins, const NoteSink& notes = {});

	/**
	 * @brief What `tree` and `why` show.
	 */
	struct ProjectGraph
	{
		DependencyGraph graph;
		std::string_view provider; /**< its name */
	};

	/**
	 * @brief Asks the provider what depends on what. May install, where the provider can only say afterwards.
	 *
	 * @param components The registry.
	 * @param project The project.
	 * @param options What the user asked for.
	 * @return The graph; empty when the project has no dependencies anpcx manages.
	 */
	[[nodiscard]] Result<std::optional<ProjectGraph>>
	GraphDependencies(const Components& components, const Project& project, const BuildOptions& options);
}
