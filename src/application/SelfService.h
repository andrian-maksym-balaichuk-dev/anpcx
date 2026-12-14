#pragma once

#include <core/Result.h>
#include <platform/Host.h>

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief What an update needs to know about the running anpcx and where releases are.
	 */
	struct SelfInstallation
	{
		std::filesystem::path executable;
		std::string version;
		std::string platform;  /**< as the release archives are named */
		std::string publicKey; /**< releases are signed with its private half; empty when this build trusts none */
		std::string releases;  /**< URL below which `v<version>/<file>` is */
		std::string latest;    /**< URL of the newest release's description, as GitHub gives it */
		/** Windows cannot replace a running program, so there a version is installed beside it and activated. */
		bool isVersioned{ CurrentHost() == HostOS::Windows };
	};

	/**
	 * @brief The program that was installed, which stays where it is when versions are activated beside it.
	 *
	 * @param executable One that runs: the installed one or one of its versions.
	 * @return The installed one.
	 */
	[[nodiscard]] std::filesystem::path StableProgram(const std::filesystem::path& executable);

	/**
	 * @brief The version of a program that is activated.
	 *
	 * @param stable The installed program.
	 * @return The activated version's executable, or `stable` when none is, or what names it is damaged.
	 */
	[[nodiscard]] std::filesystem::path ActiveProgram(const std::filesystem::path& stable);

	/**
	 * @brief Runs the activated version in place of this program. `self rollback` stays here, so that a broken
	 *        version can be left.
	 *
	 * @param executable The program that runs.
	 * @param arguments Its arguments, without its name.
	 * @return The version's exit code; empty when this program is to run itself.
	 */
	[[nodiscard]] std::optional<int> HandOver(const std::filesystem::path& executable, std::span<const std::string> arguments);

	/**
	 * @brief Whether a version is older than another, compared number by number.
	 *
	 * @param version One.
	 * @param other The other.
	 * @return True when `version` comes before `other`.
	 */
	[[nodiscard]] bool IsOlder(std::string_view version, std::string_view other);

	/**
	 * @brief Asks which version was released last.
	 *
	 * @param installation Where to ask.
	 * @return The version.
	 */
	[[nodiscard]] Result<std::string> LatestVersion(const SelfInstallation& installation);

	/**
	 * @brief Replaces the executable with a release: verifies its signature and checksum, tries it, and keeps the old one.
	 *
	 * @param installation What runs now.
	 * @param version The release to install.
	 * @return The executable that was replaced.
	 */
	[[nodiscard]] Result<std::filesystem::path> Update(const SelfInstallation& installation, const std::string& version);

	/**
	 * @brief Puts back the version the last update replaced.
	 *
	 * @param executable The one that runs.
	 * @param isVersioned As in SelfInstallation.
	 * @return It.
	 */
	[[nodiscard]] Result<std::filesystem::path> Rollback(
	    const std::filesystem::path& executable, bool isVersioned = CurrentHost() == HostOS::Windows);
}
