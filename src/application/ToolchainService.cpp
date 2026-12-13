#include <application/ToolchainService.h>

#include <application/ManagedTools.h>
#include <application/Planner.h>
#include <artifact/Cache.h>
#include <core/Hash.h>
#include <core/Text.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>
#include <toolchain/Compiler.h>

#include <algorithm>
#include <array>
#include <ranges>
#include <set>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

#ifdef _WIN32
		constexpr char PathSeparator{ ';' };
#else
		constexpr char PathSeparator{ ':' };
#endif

		// "g++", "clang++-21", "cl.exe", but not "clang-format".
		bool IsCompilerName(std::string_view name)
		{
			if (name.ends_with(".exe"))
			{
				name.remove_suffix(4);
			}
			const auto dash = name.rfind('-');
			if ((dash != std::string_view::npos) && (dash + 1 < name.size()) &&
			    (name.find_first_not_of("0123456789.", dash + 1) == std::string_view::npos))
			{
				name = name.substr(0, dash);
			}
			return std::ranges::contains(std::array{ "c++", "g++", "clang++", "cl", "clang-cl" }, name);
		}

		// The value of `#define name value`; empty when absent.
		std::string Macro(const std::string& macros, const std::string_view name)
		{
			for (const auto line : SplitLines(macros))
			{
				const auto prefix = "#define " + std::string{ name } + " ";
				if (line.starts_with(prefix))
				{
					return std::string{ Trim(line.substr(prefix.size())) };
				}
			}
			return {};
		}

		std::string Version(const std::string& macros)
		{
			for (const auto& [major, minor] :
			     { std::pair{ "__clang_major__", "__clang_minor__" }, std::pair{ "__GNUC__", "__GNUC_MINOR__" } })
			{
				if (const auto value = Macro(macros, major); !value.empty())
				{
					return value + "." + Macro(macros, minor);
				}
			}
			const auto msvc = Macro(macros, "_MSC_VER"); // 1944 is 19.44
			return (msvc.size() < 3) ? msvc : msvc.substr(0, msvc.size() - 2) + "." + msvc.substr(msvc.size() - 2);
		}

		// Compared as numbers, so that 21 is newer than 9.
		std::vector<int> Numbers(const std::string& version)
		{
			std::vector<int> numbers;
			for (const auto part : std::views::split(version, '.'))
			{
				auto number = 0;
				for (const auto digit : part) { number = (number * 10) + (digit - '0'); }
				numbers.push_back(number);
			}
			return numbers;
		}

		// What a program is: "<compiler> <version>", empty when it is no compiler anpcx knows. Asking runs it, so the
		// answer is kept until the program changes.
		std::string Probe(const Components& components, const fs::path& program)
		{
			const auto record =
			    CacheRoot() / "compilers" / Sha256("anpcx toolchain 1" + program.string() + CompilerStamp(program));
			if (auto known = ReadFile(record))
			{
				return *known;
			}
			const auto answer = CompilerMacros(program, Language::Cxx);
			if (!answer)
			{
				return {};
			}
			const auto entry = std::ranges::find_if(components.compilers, [&](const CompilerEntry& compiler) {
				// As CompilerNames does: clang-cl is installed with LLVM everywhere, but links only on Windows.
				return (SupportOn(CurrentHost(), compiler.descriptor.support) != SupportLevel::Unsupported) &&
				    (compiler.driver == answer->driver) && compiler.identifies(answer->macros);
			});
			std::string found;
			if (entry != components.compilers.end())
			{
				found = std::string{ entry->descriptor.id.value } + " " + Version(answer->macros);
			}
			// A record that cannot be written only costs the question again.
			std::error_code error;
			fs::create_directories(record.parent_path(), error);
			[[maybe_unused]] const auto recorded = WriteFile(record, found);
			return found;
		}

		// Where compilers are looked for.
		std::vector<fs::path> Directories()
		{
			std::vector<fs::path> directories;
			const auto path = GetEnvironment("PATH");
			for (const auto part : std::views::split(path, PathSeparator))
			{
				directories.emplace_back(std::string{ part.begin(), part.end() });
			}
			if (CurrentHost() == HostOS::MacOS)
			{
				directories.insert(directories.end(), { "/opt/homebrew/opt/llvm/bin", "/usr/local/opt/llvm/bin" });
			}
			for (const auto& tool : ManagedInstallations()) { directories.push_back(ProgramDirectory(tool)); }
			return directories;
		}

		// The programs of a directory that are named like a compiler; names that say what they are come first, as
		// "g++" may be a Clang, and "c++" anything.
		std::vector<fs::path> Candidates(const fs::path& directory)
		{
			std::vector<fs::path> candidates;
			std::error_code error;
			for (fs::directory_iterator it{ directory, error }, end; !error && (it != end); it.increment(error))
			{
				if (IsCompilerName(it->path().filename().string()))
				{
					candidates.push_back(it->path());
				}
			}
			const auto rank = [](const fs::path& candidate) {
				const auto name = candidate.filename().string();
				if (name.starts_with("clang++"))
				{
					return 0;
				}
				return name.starts_with("c++") ? 2 : 1;
			};
			std::ranges::sort(candidates);
			std::ranges::stable_sort(candidates, {}, rank);
			return candidates;
		}

		std::string ReadSelection(const fs::path& file)
		{
			const auto text = file.empty() ? std::string{} : ReadFile(file).value_or("");
			return std::string{ Trim(text) };
		}
	}

	std::vector<Toolchain> DiscoverToolchains(const Components& components)
	{
		std::vector<Toolchain> found;
		std::set<std::pair<std::string, fs::path>> seen; // one installation, however many names it has
		for (const auto& directory : Directories())
		{
			for (const auto& candidate : Candidates(directory))
			{
				const auto program = Which(candidate.string());
				if (!program)
				{
					continue;
				}
				const auto identity = Probe(components, *program);
				const auto space = identity.find(' ');
				// The same version elsewhere is another installation: other target, SDK or patches.
				std::error_code error;
				if ((space != std::string::npos) && seen.emplace(identity, fs::canonical(*program, error).parent_path()).second)
				{
					found.push_back({ .compiler = identity.substr(0, space), .version = identity.substr(space + 1), .cxx = *program });
				}
			}
		}
		return found;
	}

	Result<Toolchain> SelectToolchain(const std::vector<Toolchain>& toolchains, const std::string_view spec)
	{
		const auto at = spec.find('@');
		const auto name = spec.substr(0, at);
		const auto version = (at == std::string_view::npos) ? std::string{} : std::string{ spec.substr(at + 1) };
		const Toolchain* best{ nullptr };
		for (const auto& toolchain : toolchains)
		{
			const auto isVersion =
			    version.empty() || (toolchain.version == version) || toolchain.version.starts_with(version + ".");
			if (((toolchain.compiler == name) && isVersion) || (toolchain.cxx == fs::path{ spec }))
			{
				if ((best == nullptr) || (Numbers(best->version) < Numbers(toolchain.version)))
				{
					best = &toolchain;
				}
			}
		}
		if (best == nullptr)
		{
			return Fail("no installed toolchain matches " + std::string{ spec } + " (see `anpcx toolchain list`)");
		}
		return *best;
	}

	fs::path CCompilerOf(const fs::path& cxx)
	{
		auto name = cxx.filename().string();
		for (const auto& [from, to] : { std::pair{ "clang++", "clang" }, std::pair{ "g++", "gcc" }, std::pair{ "c++", "cc" } })
		{
			if (const auto found = name.find(from); found != std::string::npos)
			{
				name.replace(found, std::string_view{ from }.size(), to);
				break;
			}
		}
		const auto sibling = cxx.parent_path() / name;
		std::error_code error;
		return fs::exists(sibling, error) ? sibling : cxx;
	}

	fs::path ProjectToolchainFile(const fs::path& root)
	{
		return root / ".anpcx-toolchain";
	}

	fs::path GlobalToolchainFile()
	{
		for (const auto& [variable, below] :
		     { std::pair{ "XDG_CONFIG_HOME", "" }, std::pair{ "APPDATA", "" }, std::pair{ "HOME", ".config" } })
		{
			if (const auto directory = GetEnvironment(variable); !directory.empty())
			{
				return fs::path{ directory } / below / "anpcx/toolchain";
			}
		}
		return {};
	}

	Result<std::string>
	ApplySelectedToolchain(const Components& components, const fs::path& root, const std::string_view asked, const std::string_view declared)
	{
		std::string spec{ asked.empty() ? declared : asked };
		std::string from{ asked.empty() ? "anpcx.toml" : "this command" };
		if (spec.empty())
		{
			auto file = ProjectToolchainFile(root);
			spec = ReadSelection(file);
			if (spec.empty())
			{
				file = GlobalToolchainFile();
				spec = ReadSelection(file);
			}
			from = file.string();
		}
		if (spec.empty())
		{
			return std::string{};
		}
		if (asked.empty() && (!GetEnvironment("CC").empty() || !GetEnvironment("CXX").empty()))
		{
			return "CC or CXX is set and wins over " + from + "; unset both to use " + spec;
		}
		// A path needs no search.
		Toolchain toolchain{ .cxx = spec };
		if (!fs::path{ spec }.has_parent_path())
		{
			ANPCX_TRY(found, SelectToolchain(DiscoverToolchains(components), spec));
			toolchain = std::move(found);
		}
		SetEnvironment("CXX", toolchain.cxx.string());
		SetEnvironment("CC", CCompilerOf(toolchain.cxx).string());
		return "toolchain " + spec + " from " + from + ": " + toolchain.cxx.string();
	}
}
