#pragma once

#include <anpcx/core/Error.h>

#include <filesystem>
#include <string>
#include <vector>

// One package provider today. An interface is extracted when a second one is implemented.
namespace Anpcx
{
	struct DependencyRequest
	{
		std::filesystem::path conanfile; // the project's own, or one generated from anpcx.toml
		std::filesystem::path output;    // generators go here
		std::filesystem::path lockfile;  // anpcx.lock
		std::string buildType;
		int standard{ 0 }; // 0 = leave to the Conan profile
		bool isWritingLock{ false };
		bool isLocked{ false };
		bool isOffline{ false };
		bool isForced{ false }; // run Conan even when no tracked input changed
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
		bool isFreshInstall{ false };
	};

	[[nodiscard]] Result<Dependencies> InstallDependencies(const DependencyRequest& request);

	// Writes anpcx.lock. Without `isKeepingPins` every version is resolved again.
	[[nodiscard]] Result<> LockDependencies(const DependencyRequest& request, bool isKeepingPins);
}
