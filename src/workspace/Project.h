#pragma once

#include <config/Manifest.h>
#include <core/Result.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/** @brief Files of build systems anpcx detects but cannot drive. */
	inline constexpr std::array<std::string_view, 5> UnsupportedBuildFiles{ "Makefile", "MODULE.bazel", "xmake.lua",
		                                                                    "configure.ac", "BUILD.gn" };

	/**
	 * @brief What exists around the working directory; it runs nothing.
	 */
	struct Project
	{
		std::filesystem::path root;
		std::filesystem::path state; /**< files Anpcx owns; normally root/.anpcx */
		std::optional<Manifest> manifest;
		std::vector<std::string> markers;                          /**< the build files found in `root` */
		BuildOwner build{ BuildOwner::Legacy };                    /**< resolved by FindProject */
		DependencyOwner dependencies{ DependencyOwner::Provider }; /**< resolved by FindProject */

		/**
		 * @brief Asks whether a build file was found.
		 *
		 * @param marker File name.
		 * @return Whether it was.
		 */
		[[nodiscard]] bool Has(const std::string_view marker) const
		{
			return std::ranges::contains(markers, marker);
		}

		/**
		 * @brief Asks whether anpcx writes the build file itself.
		 *
		 * @return Whether it does.
		 */
		[[nodiscard]] bool IsGenerated() const
		{
			return build == BuildOwner::Native;
		}
	};

	/** @brief Resolve component environment references relative to the declaring file. */
	[[nodiscard]] Result<> ResolveSettings(Manifest& manifest, const std::filesystem::path& root);

	/**
	 * @brief Creates the state directory, which hides itself from Git. Call before writing into it.
	 *
	 * @param project The project.
	 * @return An error when it cannot be created.
	 */
	[[nodiscard]] Result<> PrepareState(const Project& project);

	/**
	 * @brief Finds the nearest anpcx.toml, else the outermost build file inside the enclosing Git repository.
	 *
	 * @param from Directory to search from.
	 * @param buildFiles In precedence order; a later one counts only where no earlier one is found.
	 * @param asked The build description for this command; `Unspecified` takes anpcx.toml's, else the build files.
	 * @return The project, or why there is none.
	 */
	[[nodiscard]] Result<Project>
	FindProject(const std::filesystem::path& from, std::span<const std::string_view> buildFiles, BuildOwner asked = BuildOwner::Unspecified);
}
