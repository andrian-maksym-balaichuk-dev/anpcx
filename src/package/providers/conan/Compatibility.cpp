#include <memory>
#include <package/providers/conan/Compatibility.h>

#include <core/Text.h>

#include <charconv>
#include <format>

namespace anpcx
{
	namespace
	{
		// The number `#define <name> ` gives, or zero.
		int Macro(const std::string_view macros, const std::string_view name)
		{
			const auto define = std::format("#define {} ", name);
			auto at = macros.find(define);
			if (at == std::string_view::npos)
			{
				return 0;
			}
			const auto text = macros.substr(at + define.size());
			auto value = 0;
			std::from_chars(text.data(), std::to_address(text.end()), value); // NOLINT(bugprone-suspicious-stringview-data-usage)
			return value;
		}
	}

	CompilerComparison CompilerDifference(const std::string_view macros, const std::string_view compiler, const std::string_view version)
	{
		std::string_view family = "gcc";
		auto major = Macro(macros, "__GNUC__");
		if (Macro(macros, "_MSC_VER") != 0)
		{
			// clang-cl shares msvc's ABI, and Conan may call it either.
			if (compiler == "clang")
			{
				return {};
			}
			family = "msvc";
			major = Macro(macros, "_MSC_VER") / 10; // 1944 is Conan's 194
		}
		else if (Macro(macros, "__apple_build_version__") != 0)
		{
			family = "apple-clang";
			major = Macro(macros, "__clang_major__");
		}
		else if (Macro(macros, "__clang__") != 0)
		{
			family = "clang";
			major = Macro(macros, "__clang_major__");
		}
		if (compiler.empty() || (major == 0))
		{
			return {};
		}
		if (compiler != family)
		{
			return { .mismatch = std::format("is {} {}, but Conan's default profile names {} {}", family, major, compiler, version) };
		}
		if (!version.starts_with(std::to_string(major)))
		{
			return { .note = std::format("is {} {}, but Conan's default profile names {}", family, major, version) };
		}
		return {};
	}
}
