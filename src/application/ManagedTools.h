#pragma once

#include <core/Result.h>
#include <platform/FileLock.h>
#include <platform/Host.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief A published file anpcx can install.
	 */
	struct ReleaseAsset
	{
		std::string version;
		std::string name;
		std::string url;
		std::string digest; /**< SHA-256, lowercase hex */
	};

	/**
	 * @brief The archive of a tool for this kind of machine, as its project names it.
	 *
	 * @param tool "llvm", "ninja" or "cmake".
	 * @param version The release.
	 * @param host The system.
	 * @param architecture The processor.
	 * @return The name; empty when there is none for this machine.
	 */
	[[nodiscard]] std::string AssetName(std::string_view tool, std::string_view version, HostOS host, Architecture architecture);

	/**
	 * @brief Picks from a project's releases, as GitHub lists them, the newest one with an archive for this machine.
	 *
	 * @param catalog The JSON of `/repos/<project>/releases`.
	 * @param tool "llvm", "ninja" or "cmake".
	 * @param version A version or its first numbers, such as "21"; empty for the newest.
	 * @return The archive, or why there is none.
	 */
	[[nodiscard]] Result<ReleaseAsset> SelectAsset(const std::string& catalog, std::string_view tool, std::string_view version);

	/**
	 * @brief An installed tool.
	 */
	struct ManagedTool
	{
		std::string name; /**< "<tool>-<version>" */
		std::filesystem::path directory;
	};

	/**
	 * @brief Lists what `InstallTool` installed.
	 *
	 * @return The installations, by tool, the newest version of each first.
	 */
	[[nodiscard]] std::vector<ManagedTool> ManagedInstallations();

	/**
	 * @brief The directory of an installation that holds its programs.
	 *
	 * @param tool The installation.
	 * @return The directory; empty when it has none.
	 */
	[[nodiscard]] std::filesystem::path ProgramDirectory(const ManagedTool& tool);

	/**
	 * @brief What PATH needs for the installed tools: the newest of each, compilers aside.
	 *
	 * @return The directories.
	 */
	[[nodiscard]] std::vector<std::filesystem::path> ManagedProgramDirectories();

	/**
	 * @brief Downloads a release, checks its published checksum and unpacks it into anpcx's data directory.
	 *
	 * @param spec "llvm", "clang", "ninja" or "cmake", optionally with "@version".
	 * @return The installation; the existing one when it is there already.
	 */
	[[nodiscard]] Result<ManagedTool> InstallTool(std::string_view spec);

	/**
	 * @brief Keeps the installed tools from being removed while this process may run them.
	 *
	 * @return The lock to hold meanwhile; empty when nothing is installed, or the directory cannot be locked.
	 */
	[[nodiscard]] std::optional<FileLock> HoldTools();

	/**
	 * @brief Deletes an installation anpcx made, once no command holds the tools. Never anything else.
	 *
	 * @param spec "<tool>@<version>".
	 * @return An error when anpcx installed no such thing.
	 */
	[[nodiscard]] Result<std::filesystem::path> RemoveTool(std::string_view spec);
}
