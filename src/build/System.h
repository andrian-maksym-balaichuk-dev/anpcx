#pragma once

#include <build/Descriptor.h>
#include <build/Request.h>
#include <build/Result.h>

#include <concepts>
#include <span>
#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief What `inspect` shows that only a build system can read.
	 */
	struct ProjectFacts
	{
		std::vector<std::string> presets;
		std::vector<std::string> buildDirectories;
		std::vector<std::string> notes;
		bool isDoubtful{ false };
	};

	/**
	 * @brief One registered build system: constant data and plain functions.
	 */
	struct SystemEntry
	{
		SystemDescriptor descriptor;
		/**
		 * @brief Configures where needed, then builds.
		 *
		 * @param request Everything for one build.
		 * @return What the build did.
		 */
		Result<BuildResult> (*build)(const BuildRequest& request){ nullptr };
		/**
		 * @brief Runs the tests of a build; null when unsupported.
		 *
		 * @param result The finished build.
		 * @param options What the user asked for.
		 * @param passthrough Arguments after `--`.
		 * @return The exit code of the command.
		 */
		Result<int> (*test)(const BuildResult& result, const BuildOptions& options, std::span<const std::string> passthrough){ nullptr };
		/**
		 * @brief Finds the executable `run` starts; null when unsupported.
		 *
		 * @param result The finished build.
		 * @param target Target name, or empty.
		 * @return Its path.
		 */
		Result<std::filesystem::path> (*findExecutable)(const BuildResult& result, const std::string& target){ nullptr };
		/**
		 * @brief Adds what `inspect` shows about a directory, without running anything.
		 *
		 * @param root Project directory.
		 * @param facts Receives what was found.
		 */
		void (*inspect)(const std::filesystem::path& root, ProjectFacts& facts){ nullptr };
		/**
		 * @brief Copies what a finished build installs below a prefix; null when unsupported.
		 *
		 * @param result The finished build.
		 * @param prefix Where to.
		 * @return An error when it could not be installed.
		 */
		Result<> (*install)(const BuildResult& result, const std::filesystem::path& prefix){ nullptr };
		/**
		 * @brief What a project's dependencies must fit, the same for `build`, `sync` and `lock`. Reads only.
		 *
		 * @param project The project.
		 * @param options What the user asked for.
		 * @return What is known; null when the system has no projects.
		 */
		PackageNeeds (*describePackages)(const Project& project, const BuildOptions& options){ nullptr };
	};

	/**
	 * @brief What a type needs to be registered as a build system.
	 */
	template <class T>
	concept BuildSystem = requires(const BuildRequest& request) {
		{ T::Descriptor() } -> std::same_as<SystemDescriptor>;
		{ T::Build(request) } -> std::same_as<Result<BuildResult>>;
	};

	/**
	 * @brief Makes the registry entry of a build system. The operations it implements are what it supports.
	 *
	 * @return The entry.
	 */
	template <BuildSystem T> [[nodiscard]] consteval SystemEntry RegisterSystem()
	{
		SystemEntry entry{ .descriptor = T::Descriptor(), .build = &T::Build };
		if constexpr (requires { &T::Test; })
		{
			entry.test = &T::Test;
		}
		if constexpr (requires { &T::Install; })
		{
			entry.install = &T::Install;
		}
		if constexpr (requires { &T::FindExecutable; })
		{
			entry.findExecutable = &T::FindExecutable;
		}
		if constexpr (requires { &T::Inspect; })
		{
			entry.inspect = &T::Inspect;
		}
		if constexpr (requires { &T::DescribePackages; })
		{
			entry.describePackages = &T::DescribePackages;
		}
		return entry;
	}
}
