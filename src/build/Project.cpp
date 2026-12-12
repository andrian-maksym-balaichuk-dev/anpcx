#include <anpcx/build/Project.h>

#include <anpcx/core/Sha256.h>
#include <anpcx/system/FileSystem.h>

#include <nlohmann/json.hpp>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;

		constexpr std::size_t IdentityLength{ 16 };

		fs::path StateDirectory(const fs::path& root)
		{
			auto state = root / ".anpcx";
			if (!IsWritable(root) && !IsWritable(state))
			{
				state = CacheRoot() / "projects" / Sha256(root.string()).substr(0, IdentityLength);
			}
			return state;
		}

		fs::path FindRoot(const fs::path& from)
		{
			fs::path outermost;
			fs::path meson; // used only when there is no CMakeLists.txt
			for (auto directory = from;; directory = directory.parent_path())
			{
				if (fs::exists(directory / "anpcx.toml"))
				{
					return directory;
				}
				if (fs::exists(directory / "CMakeLists.txt"))
				{
					outermost = directory;
				}
				if (fs::exists(directory / "meson.build"))
				{
					meson = directory;
				}
				if (fs::exists(directory / ".git"))
				{
					return outermost.empty() ? meson : outermost;
				}
				if (directory == directory.root_path())
				{
					break;
				}
			}
			// Without a repository boundary, never climb into a directory that may be unrelated.
			return (fs::exists(from / "CMakeLists.txt") || fs::exists(from / "meson.build")) ? from : fs::path{};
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
			std::string text{ "file(GLOB_RECURSE sources CONFIGURE_DEPENDS" };
			for (const auto* const extension : { "c", "cc", "cpp", "cxx" })
			{
				text += " " + Quote((project.root / "src/*.").string() + extension);
			}
			return text + ")\n";
		}

		Json ReadPresets(const fs::path& root, Json& notes)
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

		Json ExistingFiles(const fs::path& root, const std::initializer_list<const char*> names)
		{
			Json found = Json::array();
			for (const auto* const name : names)
			{
				if (fs::exists(root / name))
				{
					found.push_back(name);
				}
			}
			return found;
		}

		Json BuildDirectories(const fs::path& root)
		{
			Json found = Json::array();
			std::error_code error;
			for (fs::directory_iterator it{ root, error }, end; !error && (it != end); it.increment(error))
			{
				if (fs::exists(it->path() / "CMakeCache.txt", error))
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
			const auto* const other = project->hasMesonBuild ? "meson" : "anpcx";
			out["kind"] = project->hasCMakeLists ? "cmake" : other;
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

	Result<Project> FindProject(const fs::path& from)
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
		project.hasCMakeLists = fs::exists(project.root / "CMakeLists.txt");
		project.hasMesonBuild = fs::exists(project.root / "meson.build");
		project.state = StateDirectory(project.root);
		return project;
	}

	std::string InspectJson(const fs::path& from)
	{
		const auto project = FindProject(from);
		const auto root = project ? project->root : from;
		Json out{ { "directory", from.string() }, { "root", root.string() } };
		Json notes = Json::array();
		DescribeKind(project, out, notes);
		if (fs::exists(root / "vcpkg.json"))
		{
			notes.push_back("vcpkg.json is used with CMake when VCPKG_ROOT is set or vcpkg is on PATH");
		}
		out["packageManifests"] = ExistingFiles(root, { "conanfile.txt", "conanfile.py", "vcpkg.json" });
		out["unsupportedBuildSystems"] =
		    ExistingFiles(root, { "Makefile", "MODULE.bazel", "xmake.lua", "configure.ac", "BUILD.gn" });
		out["presets"] = ReadPresets(root, notes);
		out["buildDirectories"] = BuildDirectories(root);
		out["gitSubmodules"] = fs::exists(root / ".gitmodules");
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
		const auto hasConanfile = fs::exists(project.root / "conanfile.txt") || fs::exists(project.root / "conanfile.py");
		return hasConanfile ? "Release" : "";
	}

	Result<bool> IsMesonBuild(const Project& project, const BuildOptions& options)
	{
		if (options.system.empty())
		{
			return project.hasMesonBuild && !project.hasCMakeLists;
		}
		if ((options.system != "cmake") && (options.system != "meson"))
		{
			return Fail("--system is cmake or meson", ErrorKind::Usage);
		}
		const auto isMeson = options.system == "meson";
		if (isMeson ? !project.hasMesonBuild : (!project.hasCMakeLists && !project.IsGenerated()))
		{
			return Fail(std::string{ "there is no " } + (isMeson ? "meson.build" : "CMakeLists.txt") + " here");
		}
		return isMeson;
	}

	Result<bool> IsVcpkgProject(const Project& project, const BuildOptions& options)
	{
		const auto has = [&](const char* const name) { return fs::exists(project.root / name); };
		if (options.provider.empty())
		{
			return has("vcpkg.json") && !has("conanfile.py") && !has("conanfile.txt") && !project.IsGenerated();
		}
		if ((options.provider != "conan") && (options.provider != "vcpkg"))
		{
			return Fail("--provider is conan or vcpkg", ErrorKind::Usage);
		}
		const auto isVcpkg = options.provider == "vcpkg";
		if (isVcpkg ? !has("vcpkg.json") : (!has("conanfile.py") && !has("conanfile.txt") && !project.manifest))
		{
			return Fail(std::string{ "there is no " } + (isVcpkg ? "vcpkg.json" : "conanfile or anpcx.toml") + " here");
		}
		return isVcpkg;
	}

	Result<DependencyRequest> CreateDependencyRequest(const Project& project, const BuildOptions& options)
	{
		const auto config = ConfigName(project, options);
		DependencyRequest request{ .lockfile = project.root / "anpcx.lock",
			                       .buildType = config.empty() ? "Release" : config,
			                       .isLocked = options.isLocked,
			                       .isOffline = options.isOffline,
			                       .isForced = options.isRefreshing };
		ANPCX_TRY(isMeson, IsMesonBuild(project, options));
		ANPCX_TRY(isVcpkg, IsVcpkgProject(project, options));
		request.isMeson = isMeson;
		if (isVcpkg)
		{
			return request; // vcpkg installs while CMake configures
		}
		request.output = project.state / "deps" / request.buildType;
		if (!project.IsGenerated() || !project.manifest)
		{
			// The project's own manifest is authoritative.
			for (const auto* const name : { "conanfile.py", "conanfile.txt" })
			{
				if (fs::exists(project.root / name))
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
		for (const auto& [name, version] : project.manifest->dependencies) { text += RequirementLine(name, version); }
		ANPCX_CHECK(PrepareState(project));
		request.conanfile = project.state / "conanfile.txt";
		ANPCX_CHECK(WriteFile(request.conanfile, text));
		request.standard = project.manifest->standard;
		request.isWritingLock = true;
		return request;
	}

	Result<fs::path> GenerateCMakeLists(const Project& project, const std::vector<DependencyTarget>& dependencies)
	{
		if (!project.manifest)
		{
			return Fail("there is no anpcx.toml to generate from");
		}
		const auto& manifest = *project.manifest;
		const auto name = Quote(manifest.name);
		auto text =
		    "# Generated by anpcx from anpcx.toml. Do not edit.\ncmake_minimum_required(VERSION 3.21)\nproject(" +
		    name + " LANGUAGES C CXX)\nset(CMAKE_CXX_STANDARD " + std::to_string(manifest.standard) +
		    ")\nset(CMAKE_CXX_STANDARD_REQUIRED ON)\nset(CMAKE_CXX_EXTENSIONS OFF)\n";
		text += SourceList(project);
		text += "add_executable(" + name + " ${sources})\n";
		if (fs::is_directory(project.root / "include"))
		{
			text += "target_include_directories(" + name + " PRIVATE " + Quote((project.root / "include").string()) + ")\n";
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
