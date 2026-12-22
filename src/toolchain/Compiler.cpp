#include <toolchain/Compiler.h>

#include <core/Text.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>

namespace anpcx
{
	namespace
	{
		// `cl` cannot list its macros, so it is asked to expand the ones that matter.
		constexpr std::string_view Probe{ "#ifdef _MSC_VER\nanpcx_msvc _MSC_VER\n#endif\n"
			                              "#ifdef __clang__\nanpcx_clang __clang__\n#endif\n"
			                              "#ifdef _M_X64\nanpcx_x64\n#endif\n"
			                              "#ifdef _M_ARM64\nanpcx_arm64\n#endif\n" };

		std::string AskCl(const std::filesystem::path& compiler, const Language language)
		{
			std::error_code error;
			auto file = TemporarySibling(std::filesystem::temp_directory_path(error) / "anpcx-probe");
			file += ".cpp";
			if (!WriteFile(file, std::string{ Probe }))
			{
				return {};
			}
			std::string output;
			const auto code =
			    Run({ .arguments = { compiler.string(), "-nologo", "-EP", (language == Language::C) ? "-TC" : "-TP", file.string() },
			          .capture = &output });
			std::filesystem::remove(file, error);
			std::string macros;
			if (code == 0)
			{
				for (const auto raw : SplitLines(output))
				{
					const auto line = Trim(raw);
					if (line.starts_with("anpcx_msvc "))
					{
						macros += "#define _MSC_VER " + std::string{ line.substr(line.find(' ') + 1) } + '\n';
					}
					else if (line == "anpcx_x64")
					{
						macros += "#define _M_X64 1\n";
					}
					else if (line == "anpcx_arm64")
					{
						macros += "#define _M_ARM64 1\n";
					}
					else if (line.starts_with("anpcx_clang "))
					{
						macros += "#define __clang__ 1\n";
					}
				}
			}
			return macros;
		}
	}

	Result<CompilerAnswer> CompilerMacros(const std::filesystem::path& compiler, const Language language)
	{
		// cl warns about every GNU option, so a name that says what it is saves the question.
		const auto stem = compiler.stem();
		std::string discarded;
		if ((stem == "cl") || (stem == "clang-cl"))
		{
			if (auto macros = AskCl(compiler, language); !macros.empty())
			{
				return CompilerAnswer{ .driver = CompilerDriver::Cl, .macros = std::move(macros) };
			}
		}
		// nvcc does not list macros: its version is what says it works, and it is the one thing anpcx needs to know.
		if (stem == "nvcc")
		{
			ANPCX_TRY(code, Run({ .arguments = { compiler.string(), "--version" }, .capture = &discarded }));
			if (code != 0)
			{
				return Fail(compiler.string() + " does not run");
			}
			return CompilerAnswer{ .macros = "#define __NVCC__ 1\n" };
		}
		CompilerAnswer answer;
		const auto* const name = (language == Language::C) ? "c" : "c++";
		ANPCX_TRY(
		    code,
		    Run({ .arguments = { compiler.string(), "-dM", "-E", "-x", name, std::string{ NullDevice } },
		          .capture = &answer.macros }));
		if ((code == 0) && answer.macros.contains("#define "))
		{
			return answer;
		}
		if (auto macros = AskCl(compiler, language); !macros.empty())
		{
			return CompilerAnswer{ .driver = CompilerDriver::Cl, .macros = std::move(macros) };
		}
		if (code != 0)
		{
			return Fail(compiler.string() + " does not list its macros");
		}
		return answer;
	}

	std::string CompilerStamp(const std::filesystem::path& compiler)
	{
		auto stamp = compiler.string() + '\0' + ChangeStamp(compiler) + HostToolchainStamp();
		for (const auto* const variable : { "SDKROOT", "MACOSX_DEPLOYMENT_TARGET",
		                                    // GCC and Clang read these.
		                                    "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "LIBRARY_PATH", "COMPILER_PATH", "GCC_EXEC_PREFIX",
		                                    // cl and link read these.
		                                    "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_" })
		{
			stamp += '\0';
			stamp += GetEnvironment(variable);
		}
		return stamp;
	}
}
