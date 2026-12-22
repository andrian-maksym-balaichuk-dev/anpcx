#pragma once

#include <build/System.h>
#include <integration/Kind.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Buck2 projects: buck2 builds one target into a directory of anpcx.
	 */
	struct Buck2System
	{
		/**
		 * @copydoc SystemEntry::descriptor
		 */
		[[nodiscard]] static consteval SystemDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "buck2" };
			static constexpr std::array<std::string_view, 2> Markers{ ".buckconfig", "BUCK" };
			static constexpr std::array<std::string_view, 1> Settings{ "args" }; // for buck2
			SystemDescriptor descriptor;
			descriptor.id = { "buck2" };
			descriptor.name = "Buck2";
			descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial, .windows = SupportLevel::Unsupported };
			descriptor.executables = Executables;
			descriptor.settings = Settings;
			descriptor.markers = Markers;
			descriptor.consumes = IntegrationKind::CompilerFlags;
			return descriptor;
		}
		/**
		 * @copydoc SystemEntry::build
		 */
		[[nodiscard]] static Result<BuildResult> Build(const BuildRequest& request);
		/**
		 * @copydoc SystemEntry::describePackages
		 */
		[[nodiscard]] static PackageNeeds DescribePackages(const Project& project, const BuildOptions& options);
		/**
		 * @copydoc SystemEntry::test
		 */
		[[nodiscard]] static Result<int>
		Test(const BuildResult& report, const BuildOptions& options, std::span<const std::string> passthrough);
		/**
		 * @copydoc SystemEntry::findExecutable
		 */
		[[nodiscard]] static Result<std::filesystem::path> FindExecutable(const BuildResult& report, const std::string& target);
	};
}
