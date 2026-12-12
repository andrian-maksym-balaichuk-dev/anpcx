#include <anpcx/build/Project.h>

#include <anpcx/core/Sha256.h>
#include <anpcx/system/FileSystem.h>

#include <nlohmann/json.hpp>

namespace Anpcx
{
	namespace
	{
		namespace Fs = std::filesystem;
		using Json = nlohmann::json;

		constexpr std::size_t IdentityLength{ 16 };

		Fs::path StateDirectory(const Fs::path& root)
		{
			auto state = root / ".anpcx";
			if (!IsWritable(root) && !IsWritable(state))
			{
				state = CacheRoot() / "projects" / Sha256(root.string()).substr(0, IdentityLength);
			}
			return state;
		}

		Fs::path FindRoot(const Fs::path& from)
		{
			Fs::path outermost;
			for (auto directory = from;; directory = directory.parent_path())
			{
				if (Fs::exists(directory / "anpcx.toml"))
				{
					return directory;
				}
				if (Fs::exists(directory / "CMakeLists.txt"))
				{
					outermost = directory;
				}
				if (Fs::exists(directory / ".git"))
				{
					return outermost;
				}
				if (directory == directory.root_path())
				{
					break;
				}
			}
			// Without a repository boundary, never climb into a directory that may be unrelated.
			return Fs::exists(from / "CMakeLists.txt") ? from : Fs::path{};
		}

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

		std::string SourceList(const Project& project)
		{
			std::string text;
			if (project.sources.empty())
			{
				text = "file(GLOB_RECURSE sources CONFIGURE_DEPENDS";
				for (const auto* const extension : { "c", "cc", "cpp", "cxx" })
				{
					text += " " + Quote((project.root / "src/*.").string() + extension);
				}
			}
			else
			{
				text = "set(sources";
				for (const auto& source : project.sources)
				{
					text += " " + Quote(source.string());
				}
			}
			return text + ")\n";
		}

		Json ReadPresets(const Fs::path& root, Json& notes)
		{
			Json presets = Json::array();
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
					notes.push_back(std::string{ file } + " is not valid JSON");
					continue;
				}
				for (const auto& preset : parsed.value("configurePresets", Json::array()))
				{
					if (preset.is_object() && !preset.value("hidden", false))
					{
						presets.push_back(preset.value("name", ""));
					}
				}
			}
			return presets;
		}

		Json ExistingFiles(const Fs::path& root, const std::initializer_list<const char*> names)
		{
			Json found = Json::array();
			for (const auto* const name : names)
			{
				if (Fs::exists(root / name))
				{
					found.push_back(name);
				}
			}
			return found;
		}

		Json BuildDirectories(const Fs::path& root)
		{
			Json found = Json::array();
			std::error_code error;
			for (Fs::directory_iterator it{ root, error }, end; !error && (it != end); it.increment(error))
			{
				if (Fs::exists(it->path() / "CMakeCache.txt", error))
				{
					found.push_back(it->path().filename().string());
				}
			}
			return found;
		}

		void DescribeKind(const Result<Project>& project, Json& out, Json& notes)
		{
			if (!project)
			{
				out["kind"] = "unknown";
				out["confidence"] = "none";
				notes.push_back(project.error().message);
				return;
			}
			out["kind"] = project->hasCMakeLists ? "cmake" : "anpcx";
			out["confidence"] = "high";
			const auto lists = ReadFile(project->root / "CMakeLists.txt").value_or("");
			if (project->hasCMakeLists && !lists.contains("project("))
			{
				out["confidence"] = "low";
				notes.push_back("CMakeLists.txt has no project() call; it may be a fragment");
			}
		}
	}

	Result<> PrepareState(const Project& project)
	{
		std::error_code error;
		std::filesystem::create_directories(project.state, error);
		if (error)
		{
			return Fail("cannot create " + project.state.string() + ": " + error.message());
		}
		return WriteFile(project.state / ".gitignore", "*\n");
	}

	Result<Project> FindProject(const Fs::path& from)
	{
		Project project{ .root = FindRoot(from) };
		if (project.root.empty())
		{
			return Fail("no project here: expected anpcx.toml or CMakeLists.txt. See `anpcx inspect`, or `anpcx init`");
		}
		if (const auto text = ReadFile(project.root / "anpcx.toml"))
		{
			ANPCX_TRY(manifest, ParseManifest(*text));
			project.manifest = manifest;
		}
		project.hasCMakeLists = Fs::exists(project.root / "CMakeLists.txt");
		project.state = StateDirectory(project.root);
		return project;
	}

	Result<Project> CreateScriptProject(const Fs::path& file, const std::vector<std::string>& packages)
	{
		std::error_code error;
		const auto source = Fs::canonical(file, error);
		if (error)
		{
			return Fail("no such file: " + file.string());
		}
		Manifest manifest{ .name = "script" };
		for (const auto& spec : packages)
		{
			ANPCX_TRY(package, ParsePackageSpec(spec));
			manifest.dependencies[package.name] = package.version;
		}
		auto identity = source.string();
		for (const auto& [name, version] : manifest.dependencies)
		{
			identity += '\0';
			identity += name;
			identity += '@';
			identity += version;
		}
		const auto root = CacheRoot() / "run" / Sha256(identity).substr(0, IdentityLength);
		return Project{ .root = root, .state = root, .manifest = manifest, .sources = { source } };
	}

	std::string InspectJson(const Fs::path& from)
	{
		const auto project = FindProject(from);
		const auto root = project ? project->root : from;
		Json out{ { "directory", from.string() }, { "root", root.string() } };
		Json notes = Json::array();
		DescribeKind(project, out, notes);
		if (Fs::exists(root / "vcpkg.json"))
		{
			notes.push_back("vcpkg is not integrated yet: pass its toolchain with -DCMAKE_TOOLCHAIN_FILE=...");
		}
		out["packageManifests"] = ExistingFiles(root, { "conanfile.txt", "conanfile.py", "vcpkg.json" });
		out["unsupportedBuildSystems"] =
			ExistingFiles(root, { "meson.build", "Makefile", "MODULE.bazel", "xmake.lua", "configure.ac", "BUILD.gn" });
		out["presets"] = ReadPresets(root, notes);
		out["buildDirectories"] = BuildDirectories(root);
		out["gitSubmodules"] = Fs::exists(root / ".gitmodules");
		out["notes"] = notes;
		return out.dump(2);
	}

	std::string ConfigName(const Project& project, const BuildOptions& options)
	{
		if (!options.config.empty())
		{
			return options.config;
		}
		if (project.IsGenerated())
		{
			return "Debug";
		}
		// Conan's CMake packages need a build type to link against.
		const auto hasConanfile =
			Fs::exists(project.root / "conanfile.txt") || Fs::exists(project.root / "conanfile.py");
		return hasConanfile ? "Release" : "";
	}

	Result<DependencyRequest> CreateDependencyRequest(const Project& project, const BuildOptions& options)
	{
		const auto config = ConfigName(project, options);
		DependencyRequest request{ .lockfile = project.root / "anpcx.lock",
			.buildType = config.empty() ? "Release" : config,
			.isLocked = options.isLocked,
			.isOffline = options.isOffline };
		request.output = project.state / "deps" / request.buildType;
		if (project.hasCMakeLists || !project.manifest)
		{
			// The project's own manifest is authoritative.
			for (const auto* const name : { "conanfile.py", "conanfile.txt" })
			{
				if (Fs::exists(project.root / name))
				{
					ANPCX_CHECK(PrepareState(project));
					request.conanfile = project.root / name;
					break;
				}
			}
			return request;
		}
		if (project.manifest->dependencies.empty())
		{
			return request;
		}
		std::string text{ "[requires]\n" };
		for (const auto& [name, version] : project.manifest->dependencies)
		{
			const auto isRange = version.find_first_of("*<>=~^ ,|") != std::string::npos;
			text += name + "/" + (isRange ? "[" + version + "]" : version) + "\n";
		}
		ANPCX_CHECK(PrepareState(project));
		request.conanfile = project.state / "conanfile.txt";
		ANPCX_CHECK(WriteFile(request.conanfile, text));
		request.standard = project.manifest->standard;
		request.isWritingLock = true;
		return request;
	}

	Result<Fs::path>
	GenerateCMakeLists(const Project& project, const std::vector<DependencyTarget>& dependencies)
	{
		if (!project.manifest)
		{
			return Fail("there is no anpcx.toml to generate from");
		}
		const auto& manifest = *project.manifest;
		const auto name = Quote(manifest.name);
		auto text = "# Generated by anpcx from anpcx.toml. Do not edit.\ncmake_minimum_required(VERSION 3.21)\nproject(" +
			name + " LANGUAGES C CXX)\nset(CMAKE_CXX_STANDARD " + std::to_string(manifest.standard) +
			")\nset(CMAKE_CXX_STANDARD_REQUIRED ON)\nset(CMAKE_CXX_EXTENSIONS OFF)\n";
		text += SourceList(project);
		text += "add_executable(" + name + " ${sources})\n";
		if (project.sources.empty() && Fs::is_directory(project.root / "include"))
		{
			text += "target_include_directories(" + name + " PRIVATE " +
				Quote((project.root / "include").string()) + ")\n";
		}
		for (const auto& dependency : dependencies)
		{
			text += "find_package(" + Quote(dependency.findName) + " REQUIRED)\ntarget_link_libraries(" + name +
				" PRIVATE " + Quote(dependency.target) + ")\n";
		}
		ANPCX_CHECK(WriteFile(project.state / "gen/CMakeLists.txt", text));
		return project.state / "gen";
	}
}
