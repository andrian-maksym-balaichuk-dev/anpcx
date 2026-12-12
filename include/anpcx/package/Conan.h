#pragma once

#include <anpcx/core/Error.h>

#include <filesystem>
#include <string>
#include <vector>

// One package provider today. An interface is extracted when a second one is implemented.
namespace anpcx
{
	struct DependencyRequest
	{
		std::filesystem::path conanfile;     // the project's own, or one generated from anpcx.toml
		std::filesystem::path output;        // generators, when the environment cannot be shared
		std::filesystem::path lockfile;      // anpcx.lock
		std::filesystem::path userToolchain; // the project's own, included by Conan's
		std::string buildType;
		int standard{ 0 }; // 0 = leave to the Conan profile
		bool isWritingLock{ false };
		bool isLocked{ false };
		bool isOffline{ false };
		bool isForced{ false }; // run Conan even when an environment for these inputs exists
	};

	struct DependencyTarget
	{
		std::string findName;
		std::string target;
	};

	struct Dependencies
	{
		std::filesystem::path toolchain;
		std::vector<DependencyTarget> direct;
		std::filesystem::path makeDependencies; // conandeps.mk: flags for direct compilation
		bool isFreshInstall{ false };
	};

	[[nodiscard]] Result<Dependencies> InstallDependencies(const DependencyRequest& request);

	// Writes anpcx.lock. Without `isKeepingPins` every version is resolved again.
	[[nodiscard]] Result<> LockDependencies(const DependencyRequest& request, bool isKeepingPins);
}
