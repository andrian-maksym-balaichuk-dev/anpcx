#pragma once

#include <build/System.h>
#include <integration/Kind.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Projects with a hand-written build.ninja, built in their own directory by Ninja.
	 */
	struct NinjaSystem
	{
		/**
		 * @copydoc SystemEntry::descriptor
		 */
		[[nodiscard]] static consteval SystemDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "ninja" };
			static constexpr std::array<std::string_view, 1> Markers{ "build.ninja" };
			static constexpr std::array<std::string_view, 1> Settings{ "args" }; // for ninja
			static constexpr std::array<GeneratorBinding, 1> Generators{ GeneratorBinding{
				.id = { "ninja" }, .name = "Ninja", .preference = GeneratorPreference::Automatic } };
			SystemDescriptor descriptor;
			descriptor.id = { "ninja-build" };
			descriptor.name = "Ninja build file";
			descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial, .windows = SupportLevel::Partial };
			descriptor.executables = Executables;
			descriptor.settings = Settings;
			descriptor.markers = Markers;
			descriptor.generators = Generators;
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
