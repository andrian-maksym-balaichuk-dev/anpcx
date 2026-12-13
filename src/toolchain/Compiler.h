#pragma once

#include <core/Result.h>
#include <model/Configuration.h>
#include <registry/Descriptor.h>

#include <concepts>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief One compilation or link, independent of any compiler's spelling.
	 */
	struct CompileRequest
	{
		std::filesystem::path compiler;
		std::filesystem::path source; /**< the source file, or for a link the object */
		std::filesystem::path output; /**< empty when only the arguments are wanted */
		std::filesystem::path dependencyFile; /**< receives the headers read, and makes a GNU link print the files it read; empty to skip */
		Language language{ Language::Cxx };
		CppStandard standard{ CppStandard::Cpp23 }; /**< of C++; C is always C17 */
		BuildType buildType{ BuildType::Default };
		std::vector<std::string> compileFlags; /**< from providers and the user */
		std::vector<std::string> linkFlags;
	};

	/**
	 * @brief Whose command line a compiler reads.
	 */
	enum class CompilerDriver : std::uint8_t
	{
		Gnu,
		Cl /**< `cl` and `clang-cl` */
	};

	/**
	 * @brief What a compiler said it is.
	 */
	struct CompilerAnswer
	{
		CompilerDriver driver{ CompilerDriver::Gnu };
		std::string macros; /**< `#define` lines */
	};

	/**
	 * @brief One registered compiler: constant data and plain functions.
	 */
	struct CompilerEntry
	{
		Descriptor<CompilerId> descriptor;              /**< `executables` are the names it is looked for under */
		std::span<const std::string_view> cExecutables; /**< the same for C, which some compile only under another name */
		CompilerDriver driver{ CompilerDriver::Gnu };
		/**
		 * @brief Whether a compiler is this one.
		 *
		 * @param macros What it predefines.
		 * @return True when it is.
		 */
		bool (*identifies)(std::string_view macros){ nullptr };
		/**
		 * @brief The command that makes an object file.
		 *
		 * @param request What to compile.
		 * @return The argument vector, the compiler first.
		 */
		std::vector<std::string> (*compile)(const CompileRequest& request){ nullptr };
		/**
		 * @brief The command that links that object.
		 *
		 * @param request What to link.
		 * @return The argument vector, the compiler first.
		 */
		std::vector<std::string> (*link)(const CompileRequest& request){ nullptr };
		/**
		 * @brief Reads the header list the compile command asked for.
		 *
		 * @param list Contents of CompileRequest::dependencyFile, or the command's stdout when `areHeadersOnStdout`.
		 * @return The files read; empty when unknown.
		 */
		std::vector<std::string> (*headers)(std::string_view list){ nullptr };
		bool areHeadersOnStdout{ false }; /**< the list is printed; dependencyFile stays unwritten */
	};

	/**
	 * @brief What a type needs to be registered as a compiler.
	 */
	template <class T>
	concept Compiler = requires {
		{ T::Entry() } -> std::same_as<CompilerEntry>;
	};

	/**
	 * @brief Makes the registry entry of a compiler.
	 *
	 * @return The entry.
	 */
	template <Compiler T> [[nodiscard]] consteval CompilerEntry RegisterCompiler()
	{
		constexpr auto Entry = T::Entry();
		static_assert((Entry.identifies != nullptr) && (Entry.compile != nullptr) && (Entry.link != nullptr) && (Entry.headers != nullptr), "a compiler needs every operation");
		static_assert(!Entry.descriptor.executables.empty() && !Entry.cExecutables.empty(), "a compiler needs names to be found by");
		return Entry;
	}

	/**
	 * @brief Asks a compiler for its predefined macros. Runs it.
	 *
	 * @param compiler The compiler.
	 * @param language What it is used for.
	 * @return The macros and the command line it reads, or why it gave none.
	 */
	[[nodiscard]] Result<CompilerAnswer> CompilerMacros(const std::filesystem::path& compiler, Language language);

	/**
	 * @brief Identifies the toolchain behind a compiler: the file, what it forwards to, and the SDK.
	 *
	 * @param compiler The compiler.
	 * @return The stamp.
	 */
	[[nodiscard]] std::string CompilerStamp(const std::filesystem::path& compiler);

	/**
	 * @brief What the host adds to a compiler's identity. One source per host, chosen by CMake.
	 *
	 * @return The addition; may be empty.
	 */
	[[nodiscard]] std::string HostToolchainStamp();

	/**
	 * @brief Which system toolchain is active, where the system can switch it.
	 *
	 * @return A value that changes with the switch; empty where there is none.
	 */
	[[nodiscard]] std::string SelectedToolchain();

	/**
	 * @brief Adds an installed toolchain that is not on PATH to this process's environment, so that every tool anpcx
	 *        starts finds it as well. Only Windows has one; does nothing elsewhere or when none is found.
	 */
	void UseInstalledToolchain();
}
