#pragma once

#include <cx/core/Error.h>
#include <cx/core/Manifest.h>
#include <cx/package/Conan.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Cx
{
	struct Project
	{
		std::filesystem::path root;
		std::filesystem::path state; // files CX owns; normally root/.cx
		std::optional<Manifest> manifest;
		bool hasCMakeLists{ false };
		std::vector<std::filesystem::path> sources; // explicit sources, for a single file

		// CX writes the CMakeLists.txt itself.
		[[nodiscard]] bool IsGenerated() const
		{
			return !hasCMakeLists && manifest.has_value();
		}
	};

	struct BuildOptions
	{
		std::string config; // "", "Debug" or "Release"
		std::string preset;
		std::string target;
		std::filesystem::path buildDirectory; // a directory the user owns; CX never wipes it
		std::vector<std::string> definitions;
		int jobs{ 0 };
		bool isCacheAllowed{ true };
		bool isLocked{ false };
		bool isOffline{ false };
		bool isLoggingToStderr{ false }; // keeps stdout for JSON or the program being run
	};

	// Creates the state directory, which hides itself from Git. Call before writing into it.
	[[nodiscard]] Result<> PrepareState(const Project& project);

	// The nearest cx.toml, else the outermost CMakeLists.txt inside the enclosing Git repository.
	[[nodiscard]] Result<Project> FindProject(const std::filesystem::path& from);

	[[nodiscard]] Result<Project>
	CreateScriptProject(const std::filesystem::path& file, const std::vector<std::string>& packages);

	// Read-only: never runs CMake or any code from the repository.
	[[nodiscard]] std::string InspectJson(const std::filesystem::path& from);

	[[nodiscard]] std::string ConfigName(const Project& project, const BuildOptions& options);

	// `conanfile` is left empty when the project has no dependencies CX manages.
	[[nodiscard]] Result<DependencyRequest> CreateDependencyRequest(const Project& project, const BuildOptions& options);

	// Returns the source directory to give CMake.
	[[nodiscard]] Result<std::filesystem::path>
	GenerateCMakeLists(const Project& project, const std::vector<DependencyTarget>& dependencies);
}
