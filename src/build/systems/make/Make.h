#pragma once

#include <build/System.h>
#include <integration/Kind.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Projects with a Makefile, built in their own directory by make.
	 */
	struct MakeSystem
	{
		/**
		 * @copydoc SystemEntry::descriptor
		 */
		[[nodiscard]] static consteval SystemDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "make" };
			// In the order make looks for them.
			static constexpr std::array<std::string_view, 3> Markers{ "GNUmakefile", "makefile", "Makefile" };
			static constexpr std::array<std::string_view, 1> Settings{ "args" }; // for make
			SystemDescriptor descriptor;
			descriptor.id = { "make" };
			descriptor.name = "Make";
			descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial, .windows = SupportLevel::Partial };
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
