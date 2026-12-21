#pragma once

#include <build/System.h>
#include <integration/Kind.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Bazel projects, built by bazel in its own output directory.
	 */
	struct BazelSystem
	{
		/**
		 * @copydoc SystemEntry::descriptor
		 */
		[[nodiscard]] static consteval SystemDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 2> Executables{ "bazel", "bazelisk" };
			static constexpr std::array<std::string_view, 3> Markers{ "MODULE.bazel", "WORKSPACE", "WORKSPACE.bazel" };
			static constexpr std::array<std::string_view, 1> Settings{ "args" }; // for `bazel build` and `test`
			SystemDescriptor descriptor;
			descriptor.id = { "bazel" };
			descriptor.name = "Bazel";
			descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial, .windows = SupportLevel::Unsupported };
			descriptor.executables = Executables;
			descriptor.settings = Settings;
			descriptor.markers = Markers;
			descriptor.consumes = IntegrationKind::CompilerFlags;
			descriptor.traits = { SystemTrait::AnyExecutable };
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
