#include <package/providers/conan/Compatibility.h>

#include <charconv>
#include <format>
#include <memory>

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

	CompilerComparison CompilerDifference(
	    const std::string_view macros,
	    const std::string_view compiler,
	    const std::string_view version,
	    const std::string_view arch,
	    const std::string_view library,
	    const std::string_view os)
	{
		std::string_view family = "gcc";
		auto major = Macro(macros, "__GNUC__");
		if (Macro(macros, "_MSC_VER") != 0)
		{
			// clang-cl shares msvc's ABI, and Conan may call it either.
			family = (compiler == "clang") ? "clang" : "msvc";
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
		const auto target = [&](const std::string_view macro, const std::string_view actual, const std::string_view expected) {
			return !expected.empty() && (expected != actual) && (Macro(macros, macro) != 0);
		};
		if (target("__aarch64__", "armv8", arch) || target("__x86_64__", "x86_64", arch) ||
		    target("__i386__", "x86", arch) || target("_M_X64", "x86_64", arch) || target("_M_ARM64", "armv8", arch))
		{
			return { .mismatch = std::format("targets a different architecture than Conan's default profile ({})", arch) };
		}
		if (target("__linux__", "Linux", os) || target("__APPLE__", "Macos", os) || target("_WIN32", "Windows", os))
		{
			return { .mismatch = std::format("targets a different OS than Conan's default profile ({})", os) };
		}
		const auto* const gnu = (Macro(macros, "_GLIBCXX_USE_CXX11_ABI") == 0) ? "libstdc++" : "libstdc++11";
		if (target("_LIBCPP_VERSION", "libc++", library) || target("__GLIBCXX__", gnu, library))
		{
			return { .mismatch = std::format("uses a different standard library ABI than Conan's default profile ({})", library) };
		}
		if ((compiler == "clang") && (Macro(macros, "_MSC_VER") != 0))
		{
			return {};
		}
		if (version.substr(0, version.find('.')) != std::to_string(major))
		{
			return { .note = std::format("is {} {}, but Conan's default profile names {}", family, major, version) };
		}
		return {};
	}
}
