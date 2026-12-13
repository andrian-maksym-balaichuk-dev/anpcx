#pragma once

#include <toolchain/drivers/msvc/MsvcDriver.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Clang with `cl`'s command line.
	 */
	struct ClangCl
	{
		/**
		 * @copydoc CompilerEntry::identifies
		 */
		[[nodiscard]] static bool Identifies(const std::string_view macros)
		{
			return macros.contains("#define _MSC_VER ") && macros.contains("#define __clang__ ");
		}

		/**
		 * @copydoc CompilerEntry::compile
		 */
		[[nodiscard]] static std::vector<std::string> Compile(const CompileRequest& request)
		{
			auto command = ClCommand(request);
			if (!request.dependencyFile.empty())
			{
				command.emplace_back("-showIncludes"); // ccache refuses -clang:-MF
			}
			return command;
		}

		/**
		 * @copydoc CompilerEntry::descriptor
		 */
		[[nodiscard]] static consteval CompilerEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "clang-cl" };
			CompilerEntry entry{ .cExecutables = Executables,
				                 .driver = CompilerDriver::Cl,
				                 .identifies = &Identifies,
				                 .compile = &Compile,
				                 .link = &ClLink,
				                 .headers = &ParseShowIncludes,
				                 .areHeadersOnStdout = true };
			entry.descriptor.id = { "clang-cl" };
			entry.descriptor.name = "clang-cl";
			entry.descriptor.support = { .windows = SupportLevel::Partial };
			entry.descriptor.executables = Executables;
			return entry;
		}
	};
}
