#pragma once

#include <build/System.h>
#include <integration/Kind.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Finds an executable target in a CMake build directory from the File API reply.
	 *
	 * @param buildDirectory Configured build tree.
	 * @param target Target name, or empty for the only one.
	 * @param configuration For multi-configuration generators.
	 * @return Its path.
	 */
	[[nodiscard]] Result<std::filesystem::path>
	FindExecutable(const std::filesystem::path& buildDirectory, const std::string& target, const std::string& configuration = {});

	/**
	 * @brief CMake projects, and the ones anpcx generates from anpcx.toml.
	 */
	struct CMakeSystem
	{
		/**
		 * @copydoc SystemEntry::descriptor
		 */
		[[nodiscard]] static consteval SystemDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "cmake" };
			static constexpr std::array<std::string_view, 1> Markers{ "CMakeLists.txt" };
			static constexpr std::array<GeneratorBinding, 7> Generators{
				GeneratorBinding{ .id = { "ninja" }, .name = "Ninja", .preference = GeneratorPreference::Automatic },
				GeneratorBinding{ .id = { "ninja-multi" }, .name = "Ninja Multi-Config" },
				GeneratorBinding{ .id = { "makefiles" }, .name = "Unix Makefiles" },
				GeneratorBinding{ .id = { "xcode" }, .name = "Xcode" },
				GeneratorBinding{ .id = { "visual-studio" }, .name = "Visual Studio 17 2022" },
				GeneratorBinding{ .id = { "nmake" }, .name = "NMake Makefiles" },
				GeneratorBinding{ .id = { "mingw" }, .name = "MinGW Makefiles" }
			};
			static constexpr std::array<std::string_view, 8> TargetDefinitions{
				"CMAKE_C_COMPILER",       "CMAKE_CXX_COMPILER", "CMAKE_TOOLCHAIN_FILE",    "CMAKE_SYSTEM_NAME",
				"CMAKE_SYSTEM_PROCESSOR", "CMAKE_OSX_SYSROOT",  "CMAKE_OSX_ARCHITECTURES", "VCPKG_TARGET_TRIPLET"
			};
			SystemDescriptor descriptor;
			descriptor.id = { "cmake" };
			descriptor.name = "CMake";
			descriptor.support = { .linuxHost = SupportLevel::Full, .macOS = SupportLevel::Full, .windows = SupportLevel::Partial };
			descriptor.executables = Executables;
			static constexpr std::array<std::string_view, 1> Settings{ "args" }; // for configure
			descriptor.settings = Settings;
			descriptor.markers = Markers;
			descriptor.generators = Generators;
			descriptor.generatorVariable = "CMAKE_GENERATOR";
			descriptor.targetDefinitions = TargetDefinitions;
			descriptor.consumes = IntegrationKind::Toolchain;
			descriptor.traits = { SystemTrait::Presets, SystemTrait::AnyGenerator, SystemTrait::GeneratedProject };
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
