#pragma once

#include <build/Request.h>
#include <package/Environment.h>

#include <filesystem>
#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief The native programs directly in a directory, by file name. For build systems that list none.
	 *
	 * @param directory The directory.
	 * @return Names of files that start with the magic bytes of an ELF, Mach-O or PE program, sorted.
	 */
	[[nodiscard]] std::vector<std::string> ProgramsIn(const std::filesystem::path& directory);

	/**
	 * @brief What a provider's compiler flags and a compiler cache set in the environment of a build tool that runs
	 *        plain commands: CPPFLAGS, LDLIBS, and CC and CXX behind the cache.
	 *
	 * @param dependencies What the provider prepared.
	 * @param options What the user asked for.
	 * @return The variables, which add to those already set.
	 */
	[[nodiscard]] Environment FlagEnvironment(const PackageEnvironment& dependencies, const BuildOptions& options);
}
