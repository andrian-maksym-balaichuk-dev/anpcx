#pragma once

#include <build/System.h>
#include <integration/Kind.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Meson projects, built with Ninja.
	 */
	struct MesonSystem
	{
		/**
		 * @copydoc SystemEntry::descriptor
		 */
		[[nodiscard]] static consteval SystemDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "meson" };
			static constexpr std::array<std::string_view, 1> Markers{ "meson.build" };
			static constexpr std::array<GeneratorBinding, 1> Generators{ GeneratorBinding{
				.id = { "ninja" }, .name = "Ninja", .preference = GeneratorPreference::Automatic } };
			SystemDescriptor descriptor;
			descriptor.id = { "meson" };
			descriptor.name = "Meson";
			descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial, .windows = SupportLevel::Partial };
			descriptor.executables = Executables;
			static constexpr std::array<std::string_view, 1> Settings{ "args" }; // for configure
			descriptor.settings = Settings;
			descriptor.markers = Markers;
			descriptor.generators = Generators;
			descriptor.consumes = IntegrationKind::MachineFile;
			descriptor.traits = { SystemTrait::GeneratedProject };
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
		/**
		 * @copydoc SystemEntry::inspect
		 */
		static void Inspect(const std::filesystem::path& root, ProjectFacts& facts);
		/**
		 * @copydoc SystemEntry::install
		 */
		[[nodiscard]] static Result<> Install(const BuildResult& report, const std::filesystem::path& prefix);
	};
}
