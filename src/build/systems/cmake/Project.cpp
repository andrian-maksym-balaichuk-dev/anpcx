#include <build/systems/cmake/Project.h>

#include <platform/FileSystem.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cassert>
#include <cctype>
#include <utility>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;

		std::string Quote(const std::string_view text)
		{
			std::string quoted{ '"' };
			for (const auto c : text)
			{
				if ((c == '"') || (c == '\\') || (c == '$') || (c == ';'))
				{
					quoted += '\\';
				}
				quoted += c;
			}
			return quoted + '"';
		}

		// A port that only names its headers gets a target of its own, so that it links like any other.
		std::string HeaderTarget(const DependencyTarget& dependency)
		{
			if (dependency.includeVariable.empty())
			{
				return {};
			}
			const auto name = Quote(dependency.target);
			return "add_library(" + name + " INTERFACE)\ntarget_include_directories(" + name + " SYSTEM INTERFACE ${" +
			    dependency.includeVariable + "})\n";
		}

		// Sets `sources` from files and directories; `isListed` says that anpcx.toml named them, so they must exist.
		Result<std::string> SourceList(const fs::path& root, const std::vector<std::string>& entries, const bool isListed)
		{
			// Enumerate here so Ninja need not run CMake to verify globs on every build.
			std::vector<std::string> files;
			std::string listed;
			for (const auto& entry : entries)
			{
				const auto path = (root / entry).lexically_normal();
				if (fs::is_regular_file(path))
				{
					listed += " " + Quote(path.generic_string());
					continue;
				}
				if (!fs::is_directory(path))
				{
					if (isListed)
					{
						return Fail("anpcx.toml: sources: there is no " + entry);
					}
					continue;
				}
				for (fs::recursive_directory_iterator it{ path }, end; it != end; ++it)
				{
					const auto& file = it->path();
					if ((file.filename() == ".anpcx") || (file.filename() == "CMakeFiles"))
					{
						it.disable_recursion_pending();
						continue;
					}
					auto extension = file.extension().string();
#if defined(__APPLE__) || defined(_WIN32)
					// Match CMake's case-insensitive globs on these hosts.
					std::ranges::transform(extension, extension.begin(), [](const unsigned char c) {
						return static_cast<char>(std::tolower(c));
					});
#endif
					if (((extension == ".c") || (extension == ".cc") || (extension == ".cpp") || (extension == ".cxx")) &&
					    it->is_regular_file())
					{
						files.push_back(file.generic_string());
					}
				}
			}
			std::ranges::sort(files);
			std::string text{ "set(sources" };
			for (const auto& file : files) { text += " " + Quote(file); }
			return text + listed + ")\n";
		}

		std::string IncludeList(const fs::path& root, const Manifest& manifest)
		{
			auto entries = manifest.include;
			if (entries.empty() && fs::is_directory(root / "include"))
			{
				entries = { "include" };
			}
			std::string text;
			for (const auto& entry : entries)
			{
				text += " " + Quote((root / entry).lexically_normal().generic_string());
			}
			return text;
		}
	}

	namespace
	{
		std::string Items(const std::vector<std::string>& values)
		{
			std::string text;
			for (const auto& value : values) { text += " " + Quote(value); }
			return text;
		}

		// What `name` means in a link: a target or alias of the manifest, or a dependency by package or target name.
		std::optional<std::vector<std::string>>
		LinkItems(const std::string& name, const Manifest& manifest, const std::vector<DependencyTarget>& dependencies)
		{
			// "system:m" is the linker's own; "dependency:fmt" says which of the two is meant.
			constexpr std::string_view System{ "system:" };
			constexpr std::string_view Dependency{ "dependency:" };
			if (name.starts_with(System))
			{
				return std::vector<std::string>{ name.substr(System.size()) };
			}
			const auto wanted = name.starts_with(Dependency) ? name.substr(Dependency.size()) : name;
			const auto isInternal = [&](const Target& target) {
				return (target.name == name) || std::ranges::contains(target.aliases, name);
			};
			if ((wanted == name) && std::ranges::any_of(manifest.targets, isInternal))
			{
				return std::vector<std::string>{ name };
			}
			std::vector<std::string> found;
			for (const auto& dependency : dependencies)
			{
				if ((dependency.package == wanted) || (dependency.target == wanted))
				{
					found.push_back(dependency.target);
				}
			}
			return found.empty() ? std::nullopt : std::optional{ std::move(found) };
		}

		// One visibility of a target's settings; CMake propagates them.
		Result<std::string> UsageCommands(
		    const fs::path& root,
		    const Target& target,
		    const Usage& usage,
		    const std::string_view visibility,
		    const Manifest& manifest,
		    const std::vector<DependencyTarget>& dependencies)
		{
			std::vector<std::string> include;
			include.reserve(usage.include.size());
			for (const auto& entry : usage.include)
			{
				include.push_back((root / entry).lexically_normal().generic_string());
			}
			std::vector<std::string> link;
			for (const auto& name : usage.link)
			{
				const auto items = LinkItems(name, manifest, dependencies);
				if (!items)
				{
					return Fail("anpcx.toml: target " + target.name + " links " + name + ", which is neither a target nor a dependency");
				}
				link.insert(link.end(), items->begin(), items->end());
			}
			std::string text;
			for (const auto& [command, values] : { std::pair{ "target_include_directories", &std::as_const(include) },
			                                       std::pair{ "target_compile_definitions", &usage.defines },
			                                       std::pair{ "target_compile_options", &usage.compileOptions },
			                                       std::pair{ "target_link_options", &usage.linkOptions },
			                                       std::pair{ "target_link_libraries", &std::as_const(link) } })
			{
				if (!values->empty())
				{
					text += std::string{ command } + "(" + Quote(target.name) + " " + std::string{ visibility } +
					    Items(*values) + ")\n";
				}
			}
			return text;
		}

		std::string_view LibraryKind(const TargetType type)
		{
			switch (type)
			{
			case TargetType::Static: return " STATIC";
			case TargetType::Shared: return " SHARED";
			case TargetType::Object: return " OBJECT";
			case TargetType::Interface: return " INTERFACE";
			case TargetType::Executable: return "";
			default: assert(false); return "";
			}
		}

		std::string TestAndInstallCommands(const Manifest& manifest)
		{
			std::string settings;
			// Only with a test, so that other projects generate what they did before.
			if (std::ranges::any_of(manifest.targets, &Target::isTest))
			{
				settings += "enable_testing()\n";
				for (const auto& target : manifest.targets)
				{
					if (target.isTest)
					{
						settings += "add_test(NAME " + Quote(target.name) + " COMMAND " + Quote(target.name) + ")\n";
					}
				}
			}
			for (const auto& target : manifest.targets)
			{
				if ((target.type != TargetType::Object) && (target.type != TargetType::Interface))
				{
					settings += "install(TARGETS " + Quote(target.name) + ")\n";
				}
			}
			return settings;
		}

		// Every target is declared before any is linked, so that they may be written in any order.
		Result<std::string>
		TargetCommands(const fs::path& root, const Manifest& manifest, const std::vector<DependencyTarget>& dependencies)
		{
			std::string declarations{ "set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)\n" };
			std::string settings;
			for (const auto& dependency : dependencies)
			{
				declarations += "find_package(" + Quote(dependency.findName) + Items(dependency.findArguments) + ")\n" +
				    HeaderTarget(dependency);
			}
			for (const auto& target : manifest.targets)
			{
				const std::string_view add{ (target.type == TargetType::Executable) ? "add_executable(" : "add_library(" };
				std::string sources;
				if (target.type != TargetType::Interface)
				{
					ANPCX_TRY(list, SourceList(root, target.sources, true));
					declarations += list;
					sources = " ${sources}";
				}
				declarations += std::string{ add } + Quote(target.name) + std::string{ LibraryKind(target.type) } + sources + ")\n";
				for (const auto& alias : target.aliases)
				{
					declarations += std::string{ add } + Quote(alias) + " ALIAS " + Quote(target.name) + ")\n";
				}
				for (const auto& [usage, visibility] : { std::pair{ &target.own, "PRIVATE" }, std::pair{ &target.exported, "PUBLIC" },
				                                         std::pair{ &target.consumers, "INTERFACE" } })
				{
					ANPCX_TRY(commands, UsageCommands(root, target, *usage, visibility, manifest, dependencies));
					settings += commands;
				}
			}
			return declarations + settings + TestAndInstallCommands(manifest);
		}
	}

	Result<fs::path>
	GenerateCMakeLists(const Project& project, const std::vector<DependencyTarget>& dependencies, const std::string& directory)
	{
		if (!project.manifest)
		{
			return Fail("there is no anpcx.toml to generate from");
		}
		const auto& manifest = *project.manifest;
		const auto name = Quote(manifest.name);
		auto text =
		    "# Generated by anpcx from anpcx.toml. Do not edit.\ncmake_minimum_required(VERSION "
		    "3.25)\nset(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT \"$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>\")\nproject(" +
		    name + " LANGUAGES C CXX)\nset(CMAKE_CXX_STANDARD " + std::to_string(std::to_underlying(manifest.standard)) +
		    ")\nset(CMAKE_CXX_STANDARD_REQUIRED ON)\nset(CMAKE_CXX_EXTENSIONS OFF)\n";
		if (!manifest.targets.empty())
		{
			ANPCX_TRY(targets, TargetCommands(project.root, manifest, dependencies));
			text += targets;
		}
		else
		{
			ANPCX_TRY(
			    sources,
			    SourceList(
			        project.root, manifest.sources.empty() ? std::vector<std::string>{ "src" } : manifest.sources,
			        !manifest.sources.empty()));
			text += sources;
			text += "add_executable(" + name + " ${sources})\ninstall(TARGETS " + name + ")\n";
			if (const auto include = IncludeList(project.root, manifest); !include.empty())
			{
				text += "target_include_directories(" + name + " PRIVATE" + include + ")\n";
			}
			for (const auto& dependency : dependencies)
			{
				text += "find_package(" + Quote(dependency.findName);
				for (const auto& argument : dependency.findArguments) { text += " " + Quote(argument); }
				text += ")\n" + HeaderTarget(dependency) + "target_link_libraries(" + name + " PRIVATE " +
				    Quote(dependency.target) + ")\n";
			}
		}
		ANPCX_CHECK(WriteFile(project.state / directory / "CMakeLists.txt", text));
		return project.state / directory;
	}

	void InspectCMakeProject(const fs::path& root, ProjectFacts& facts)
	{
		const auto lists = ReadFile(root / "CMakeLists.txt");
		if (lists && !lists->contains("project("))
		{
			facts.isDoubtful = true;
			facts.notes.emplace_back("CMakeLists.txt has no project() call; it may be a fragment");
		}
		for (const auto* const file : { "CMakePresets.json", "CMakeUserPresets.json" })
		{
			const auto text = ReadFile(root / file);
			if (!text)
			{
				continue;
			}
			const auto parsed = Json::parse(*text, nullptr, false);
			if (parsed.is_discarded())
			{
				facts.notes.push_back(std::string{ file } + " is not valid JSON");
				continue;
			}
			for (const auto& preset : parsed.value("configurePresets", Json::array()))
			{
				if (preset.is_object() && !preset.value("hidden", false))
				{
					facts.presets.push_back(preset.value("name", ""));
				}
			}
		}
		std::error_code error;
		for (fs::directory_iterator it{ root, error }, end; !error && (it != end); it.increment(error))
		{
			if (fs::exists(it->path() / "CMakeCache.txt", error))
			{
				facts.buildDirectories.push_back(it->path().filename().string());
			}
		}
	}
}
