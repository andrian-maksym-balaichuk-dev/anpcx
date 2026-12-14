#pragma once

#include <integration/Kind.h>
#include <package/Provider.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Finds vcpkg's CMake toolchain, from VCPKG_ROOT or the `vcpkg` on PATH. CMake runs vcpkg itself from it.
	 *
	 * @return The toolchain, or empty.
	 */
	[[nodiscard]] std::optional<std::filesystem::path> FindVcpkgToolchain();

	/**
	 * @brief What a dependency asks of vcpkg.
	 */
	struct VcpkgVersion
	{
		std::string value; /**< empty for any version */
		bool isMinimum{ false };
	};

	/**
	 * @brief Reads a version the way vcpkg understands it.
	 *
	 * @param requirement The dependency.
	 * @return The version; an error for a range, which vcpkg cannot express.
	 */
	[[nodiscard]] Result<VcpkgVersion> ParseVcpkgVersion(const Requirement& requirement);

	/**
	 * @brief Finds in a port's usage text how CMake links it.
	 *
	 * @param usage The port's `usage` file, or what vcpkg printed for it.
	 * @return The targets of its first suggestion; empty when there are none.
	 */
	[[nodiscard]] std::vector<DependencyTarget> ParseVcpkgUsage(std::string_view usage);

	/**
	 * @brief Reads vcpkg's record of what is installed, `vcpkg/status` of an install root.
	 *
	 * @param status The file's text.
	 * @param triplet The target triplet; packages of another one are build tools.
	 * @param direct The names the manifest asks for.
	 * @return The graph, its first node the project.
	 */
	[[nodiscard]] DependencyGraph
	ParseVcpkgStatus(std::string_view status, std::string_view triplet, std::span<const std::string> direct);

	/**
	 * @brief vcpkg in manifest mode. anpcx installs the dependencies of anpcx.toml itself; a project's own vcpkg.json
	 *        is installed while CMake configures, because the project may choose features and triplets there.
	 */
	struct VcpkgProvider
	{
		/**
		 * @copydoc ProviderEntry::descriptor
		 */
		[[nodiscard]] static consteval ProviderDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "vcpkg" };
			static constexpr std::array<std::string_view, 1> Markers{ "vcpkg.json" };
			static constexpr std::array<std::string_view, 3> BuildVariables{ "VCPKG_ROOT", "VCPKG_DEFAULT_TRIPLET",
				                                                             "VCPKG_DEFAULT_HOST_TRIPLET" };
			ProviderDescriptor descriptor;
			descriptor.id = { "vcpkg" };
			descriptor.name = "vcpkg";
			descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial, .windows = SupportLevel::Partial };
			descriptor.executables = Executables;
			descriptor.markers = Markers;
			descriptor.manifestName = "vcpkg.json or anpcx.toml";
			descriptor.note = "vcpkg.json is used with CMake when VCPKG_ROOT is set or vcpkg is on PATH";
			descriptor.buildVariables = BuildVariables;
			static constexpr std::array<std::string_view, 10> Settings{
				"triplet",    "host-triplet",     "overlay-ports", "overlay-triplets", "ports", "overrides",
				"registries", "default-registry", "args",          "overlay-inputs"
			};
			descriptor.settings = Settings;
			descriptor.produces = { IntegrationKind::Toolchain, IntegrationKind::MachineFile, IntegrationKind::CompilerFlags };
			descriptor.traits = { ProviderTrait::Requirements, ProviderTrait::Offline, ProviderTrait::Refresh,
				                  ProviderTrait::NativeNeedsToolchain };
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
