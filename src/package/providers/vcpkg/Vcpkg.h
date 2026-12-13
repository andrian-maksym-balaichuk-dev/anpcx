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
	 * @brief vcpkg installs while CMake configures, so it has nothing to synchronize or lock by itself.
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
			descriptor.manifestName = "vcpkg.json";
			descriptor.note = "vcpkg.json is used with CMake when VCPKG_ROOT is set or vcpkg is on PATH";
			descriptor.buildVariables = BuildVariables;
			descriptor.produces = { IntegrationKind::Toolchain };
			return descriptor;
		}
		/**
		 * @copydoc ProviderEntry::prepare
		 */
		[[nodiscard]] static Result<PackageEnvironment> Prepare(const PrepareRequest& request);
		/**
		 * @copydoc ProviderEntry::isAvailable
		 */
		[[nodiscard]] static bool IsAvailable();
	};
}
