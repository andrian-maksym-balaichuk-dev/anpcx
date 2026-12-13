#pragma once

#include <core/Result.h>

#include <filesystem>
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
	};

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
	 * @brief Puts back the executable the last update replaced.
	 *
	 * @param executable The one that runs.
	 * @return It.
	 */
	[[nodiscard]] Result<std::filesystem::path> Rollback(const std::filesystem::path& executable);
}
