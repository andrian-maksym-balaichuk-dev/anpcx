#pragma once

#include <application/Components.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief An installed compiler that one of the registered components recognises.
	 */
	struct Toolchain
	{
		std::string compiler;      /**< the component's identifier */
		std::string version;       /**< "major.minor" */
		std::filesystem::path cxx; /**< the C++ compiler */
	};

	/**
	 * @brief Looks for compilers on PATH and where Homebrew keeps LLVM. Runs each one found.
	 *
	 * @param components The registry.
	 * @return One entry per compiler, version and directory the program really is in.
	 */
	[[nodiscard]] std::vector<Toolchain> DiscoverToolchains(const Components& components);

	/**
	 * @brief Chooses a toolchain by "clang", "clang@21", "gcc@15.1" or the path of a C++ compiler.
	 *
	 * @param toolchains What was discovered.
	 * @param spec What the user wrote.
	 * @return The newest match, or why there is none.
	 */
	[[nodiscard]] Result<Toolchain> SelectToolchain(const std::vector<Toolchain>& toolchains, std::string_view spec);

	/**
	 * @brief The C compiler that goes with a C++ compiler.
	 *
	 * @param cxx The C++ compiler.
	 * @return Its sibling, or `cxx` itself when there is none, as with cl.
	 */
	[[nodiscard]] std::filesystem::path CCompilerOf(const std::filesystem::path& cxx);

	/**
	 * @brief Where the selection for one directory tree is kept.
	 *
	 * @param root The project directory.
	 * @return The file; it is meant to be committed.
	 */
	[[nodiscard]] std::filesystem::path ProjectToolchainFile(const std::filesystem::path& root);

	/**
	 * @brief Where the selection for this user is kept.
	 *
	 * @return The file; empty when the user has no configuration directory.
	 */
	[[nodiscard]] std::filesystem::path GlobalToolchainFile();

	/**
	 * @brief Makes the selected compiler the one every tool sees, through CC and CXX. Leaves them alone when either
	 *        is set already and the compiler was not asked for, and says so.
	 *
	 * @param components The registry.
	 * @param root The project's directory, or the working directory outside one.
	 * @param asked The compiler named for this command; it beats CC, CXX and every selection.
	 * @param declared The compiler anpcx.toml sets for every build; it beats the selection files.
	 * @return What was selected and where, for the user; empty when nothing was.
	 */
	[[nodiscard]] Result<std::string>
	ApplySelectedToolchain(const Components& components, const std::filesystem::path& root, std::string_view asked = {}, std::string_view declared = {});
}
