#pragma once

#include <package/Provider.h>
#include <platform/Process.h>

#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief A directory with include/ and lib/ that a package manager filled, and the pkg-config modules to link from
	 *        it.
	 */
	struct InstalledPrefix
	{
		std::filesystem::path directory;
		std::vector<std::string> modules;
		std::string package{}; /**< the requirement the modules belong to; empty when anpcx.toml declares none */
	};

	/**
	 * @brief What a build needs to use installed prefixes: a CMake toolchain file that searches them, or the flags
	 *        pkg-config gives for their modules.
	 *
	 * @param request What the build asked for.
	 * @param prefixes What was installed.
	 * @return The environment, or an error when flags are wanted and there is nothing that names them.
	 */
	[[nodiscard]] Result<PackageEnvironment> UsePrefixes(const PrepareRequest& request, std::span<const InstalledPrefix> prefixes);

	/**
	 * @brief Every pkg-config module a prefix has.
	 *
	 * @param prefix The directory.
	 * @return Their names, sorted.
	 */
	[[nodiscard]] std::vector<std::string> PrefixModules(const std::filesystem::path& prefix);

	/**
	 * @brief The pkg-config modules that the named conda packages installed, as the environment records it.
	 *
	 * @param prefix A conda environment.
	 * @param packages Package names.
	 * @return Module names, sorted.
	 */
	[[nodiscard]] std::vector<std::string> CondaModules(const std::filesystem::path& prefix, std::span<const std::string> packages);

	/**
	 * @brief Runs a package manager's command. Its output goes to stderr, which leaves stdout to anpcx.
	 *
	 * @param command Program and arguments.
	 * @param environment Variables to add.
	 * @param capture Receives stdout instead, when given.
	 * @return An error when it cannot start or fails.
	 */
	[[nodiscard]] Result<>
	RunManager(const std::vector<std::string>& command, const Environment& environment = {}, std::string* capture = nullptr);
}
