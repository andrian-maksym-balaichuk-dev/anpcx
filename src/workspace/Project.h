#pragma once

#include <config/Manifest.h>
#include <core/Error.h>
#include <package/providers/conan/Conan.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace anpcx
{
	struct Project
	{
		std::filesystem::path root;
		std::filesystem::path state; // files Anpcx owns; normally root/.anpcx
		std::optional<Manifest> manifest;
		bool hasCMakeLists{ false };
		bool hasMesonBuild{ false };

		// Anpcx writes the CMakeLists.txt itself.
		[[nodiscard]] bool IsGenerated() const
		{
			return !hasCMakeLists && !hasMesonBuild && manifest.has_value();
		}
	};

	struct BuildOptions
	{
		std::string config; // "", "Debug" or "Release"
		std::string preset;
		std::string target;
		std::string provider;                 // "", "conan" or "vcpkg"
		std::string system;                   // "", "cmake" or "meson"
		std::string generator;                // CMake's -G
		std::filesystem::path buildDirectory; // a directory the user owns; Anpcx never wipes it
		std::vector<std::string> definitions;
		int jobs{ 0 };
		bool isCacheAllowed{ true };
		bool isLocked{ false };
		bool isOffline{ false };
		bool isRefreshing{ false };      // run Conan even if nothing changed
		bool isLoggingToStderr{ false }; // keeps stdout for JSON or the program being run
	};

	// Creates the state directory, which hides itself from Git. Call before writing into it.
	[[nodiscard]] Result<> PrepareState(const Project& project);

	// The nearest anpcx.toml, else the outermost CMakeLists.txt inside the enclosing Git repository.
	[[nodiscard]] Result<Project> FindProject(const std::filesystem::path& from);

	// Read-only: never runs CMake or any code from the repository.
	[[nodiscard]] std::string InspectJson(const std::filesystem::path& from);

	[[nodiscard]] std::string ConfigName(const Project& project, const BuildOptions& options);

	// Whether Meson builds the project: `system`, or a meson.build and no CMakeLists.txt.
	[[nodiscard]] Result<bool> IsMesonBuild(const Project& project, const BuildOptions& options);

	// Whether vcpkg provides the dependencies: `provider`, or a vcpkg.json and no conanfile.
	[[nodiscard]] Result<bool> IsVcpkgProject(const Project& project, const BuildOptions& options);

	// `conanfile` is left empty when the project has no dependencies Anpcx manages.
	[[nodiscard]] Result<DependencyRequest> CreateDependencyRequest(const Project& project, const BuildOptions& options);

	// Returns the source directory to give CMake.
	[[nodiscard]] Result<std::filesystem::path>
	GenerateCMakeLists(const Project& project, const std::vector<DependencyTarget>& dependencies);
}
