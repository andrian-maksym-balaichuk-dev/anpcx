#pragma once

#include <integration/Kind.h>
#include <package/Provider.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Runs `conan install`, or reuses an environment whose inputs did not change.
	 *
	 * @param prepare What to resolve.
	 * @return The environment.
	 */
	[[nodiscard]] Result<PackageEnvironment> InstallDependencies(const PrepareRequest& prepare);

	/**
	 * @brief Writes anpcx.lock.
	 *
	 * @param lock What to lock.
	 * @return An error when Conan fails or there is no conanfile.
	 */
	[[nodiscard]] Result<> LockDependencies(const LockRequest& lock);

	/**
	 * @brief Formats one `[requires]` line of a conanfile; version ranges need brackets there.
	 *
	 * @param requirement The dependency.
	 * @return The line.
	 */
	[[nodiscard]] std::string RequirementLine(const Requirement& requirement);

	/**
	 * @brief Conan 2: conanfiles and declared requirements, for every integration format.
	 */
	struct ConanProvider
	{
		/**
		 * @copydoc ProviderEntry::descriptor
		 */
		[[nodiscard]] static consteval ProviderDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "conan" };
			// Ascending precedence: conanfile.py wins over conanfile.txt.
			static constexpr std::array<std::string_view, 2> Markers{ "conanfile.txt", "conanfile.py" };
			ProviderDescriptor descriptor;
			descriptor.id = { "conan" };
			descriptor.name = "Conan";
			descriptor.support = { .linuxHost = SupportLevel::Full, .macOS = SupportLevel::Full, .windows = SupportLevel::Partial };
			descriptor.executables = Executables;
			descriptor.markers = Markers;
			descriptor.manifestName = "conanfile or anpcx.toml";
			descriptor.homeVariable = "CONAN_HOME";
			static constexpr std::array<std::string_view, 13> Settings{
				"profile-host", "profile-build", "profile-inputs", "build-policy",   "conflict-attempts", "remotes",
				"settings",     "options",       "conf",           "build-settings", "build-options",     "build-conf",
				"args"
			};
			descriptor.settings = Settings;
			descriptor.produces = { IntegrationKind::Toolchain, IntegrationKind::MachineFile, IntegrationKind::CompilerFlags };
			descriptor.traits = { ProviderTrait::Requirements, ProviderTrait::NeedsBuildType, ProviderTrait::Offline,
				                  ProviderTrait::Refresh };
			return descriptor;
		}
		/**
		 * @copydoc ProviderEntry::prepare
		 */
		[[nodiscard]] static Result<PackageEnvironment> Prepare(const PrepareRequest& request);
		/**
		 * @copydoc ProviderEntry::sync
		 */
		[[nodiscard]] static Result<std::optional<SyncResult>> Sync(const SyncRequest& request);
		/**
		 * @copydoc ProviderEntry::lock
		 */
		[[nodiscard]] static Result<std::optional<LockResult>> Lock(const LockRequest& request);
		/**
		 * @copydoc ProviderEntry::graph
		 */
		[[nodiscard]] static Result<std::optional<DependencyGraph>> Graph(const SyncRequest& request);
		/**
		 * @copydoc ProviderEntry::tool
		 */
		[[nodiscard]] static Result<int> Tool(const ProviderSettings& settings, std::span<const std::string> arguments);
		/**
		 * @copydoc ProviderEntry::isAvailable
		 */
		[[nodiscard]] static bool IsAvailable();
		/**
		 * @brief Recognises its own anpcx.lock.
		 *
		 * @param text The file contents.
		 * @return Whether this provider wrote it.
		 */
		[[nodiscard]] static bool OwnsLockfile(std::string_view text);
	};
}
