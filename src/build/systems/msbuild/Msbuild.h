#pragma once

#include <build/System.h>
#include <integration/Kind.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Visual Studio solutions and projects, built by msbuild into a directory of anpcx.
	 */
	struct MsbuildSystem
	{
		/**
		 * @copydoc SystemEntry::descriptor
		 */
		[[nodiscard]] static consteval SystemDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "msbuild" };
			static constexpr std::array<std::string_view, 3> Markers{ "*.sln", "*.slnx", "*.vcxproj" };
			static constexpr std::array<std::string_view, 1> Settings{ "args" }; // for msbuild
			SystemDescriptor descriptor;
			descriptor.id = { "msbuild" };
			descriptor.name = "MSBuild";
			descriptor.support = { .linuxHost = SupportLevel::Unsupported,
				                   .macOS = SupportLevel::Unsupported,
				                   .windows = SupportLevel::Partial };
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
