#pragma once

#include <application/Planner.h>

namespace anpcx
{
	/**
	 * @brief Carries out a plan: takes the locks, prepares dependencies and builds.
	 *
	 * @param components The registry.
	 * @param plan What to do.
	 * @param options What the user asked for.
	 * @return What the build did, or why it failed.
	 */
	[[nodiscard]] Result<BuildResult> Execute(const Components& components, const BuildPlan& plan, const BuildOptions& options);

	/**
	 * @brief Plans and builds a project.
	 *
	 * @param components The registry.
	 * @param project The project to build.
	 * @param options What the user asked for.
	 * @return What the build did, or why it failed.
	 */
	[[nodiscard]] Result<BuildResult> Build(const Components& components, const Project& project, const BuildOptions& options);

	/**
	 * @brief Plans and builds one C or C++ file, into the shared cache.
	 *
	 * @param components The registry.
	 * @param file The source file.
	 * @param packages Extra dependencies from `--with`.
	 * @param options What the user asked for.
	 * @return The result with the executable, or why it failed.
	 */
	[[nodiscard]] Result<BuildResult>
	BuildFile(const Components& components, const std::filesystem::path& file, const std::vector<std::string>& packages, const BuildOptions& options);
}
