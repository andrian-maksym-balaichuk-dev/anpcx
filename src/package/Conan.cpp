#include <anpcx/package/Conan.h>

#include <anpcx/core/Sha256.h>
#include <anpcx/system/FileSystem.h>
#include <anpcx/system/Process.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <optional>
#include <set>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;

		fs::path ConanHome()
		{
			const auto home = GetEnvironment("CONAN_HOME");
			return home.empty() ? fs::path{ GetEnvironment("HOME") } / ".conan2" : fs::path{ home };
		}

		// Conan's cache is not safe for concurrent use, so anpcx processes take turns.
		fs::path ConanLock()
		{
			return ConanHome() / "anpcx.lock";
		}

		Result<fs::path> FindConan()
		{
			const auto conan = Which("conan");
			if (!conan)
			{
				return Fail("dependencies need Conan 2 (not found on PATH): https://docs.conan.io/2/installation.html");
			}
			if (!fs::exists(ConanHome() / "profiles/default"))
			{
				return Fail("Conan has no default profile. Create one with: conan profile detect");
			}
			return *conan;
		}

		void AppendSettings(std::vector<std::string>& arguments, const DependencyRequest& request)
		{
			arguments.insert(arguments.end(), { "-s", "build_type=" + request.buildType });
			if (request.standard != 0)
			{
				arguments.insert(arguments.end(), { "-s", "compiler.cppstd=" + std::to_string(request.standard) });
			}
			if (request.isOffline)
			{
				arguments.emplace_back("--no-remote");
			}
		}

		// Contents of every file under `path`, in a stable order.
		std::string ReadTree(const fs::path& path)
		{
			std::set<fs::path> files;
			std::error_code error;
			for (fs::recursive_directory_iterator it{ path, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->is_regular_file(error) && (it->path().extension() != ".pyc"))
				{
					files.insert(it->path());
				}
			}
			std::string contents;
			for (const auto& file : files)
			{
				contents += file.string();
				contents += '\0';
				contents += ReadFile(file).value_or("");
				contents += '\0';
			}
			return contents;
		}

		// Whether the generated files can be reused: nothing outside InputKey may influence them.
		bool IsShareable(const DependencyRequest& request, const std::string& recipe)
		{
			// A Python recipe can read anything; [layout] makes the output depend on the project path.
			if ((request.conanfile.extension() == ".py") || recipe.contains("[layout]"))
			{
				return false;
			}
			// Templated or including profiles can read files and variables Anpcx does not track.
			const auto profile = ReadFile(ConanHome() / "profiles/default").value_or("");
			return !profile.contains("{{") && !profile.contains("{%") && !profile.contains("include(");
		}

		// Every input that can change what `conan install` produces.
		std::string InputKey(const DependencyRequest& request, const std::string& recipe, const fs::path& conan)
		{
			std::string key;
			const auto add = [&](const std::string_view part) {
				key += part;
				key += '\0';
			};
			add("anpcx env 3"); // bump when what an environment holds changes
			add(recipe);
			add(ReadFile(request.lockfile).value_or(""));
			add(request.buildType);
			add(std::to_string(request.standard));
			add(FileStamp(conan));
			add(ConanHome().string());
			for (const auto* const file : { "global.conf", "settings.yml", "settings_user.yml", "remotes.json", "editable_packages.json" })
			{
				add(ReadFile(ConanHome() / file).value_or(""));
			}
			add(ReadTree(ConanHome() / "profiles"));
			add(ReadTree(ConanHome() / "extensions"));
			// The compiler itself, not only its name: an upgrade in place must reinstall.
			for (const auto& [variable, fallback] : { std::pair{ "CC", "cc" }, std::pair{ "CXX", "c++" } })
			{
				const auto name = GetEnvironment(variable);
				add(name);
				if (const auto compiler = Which(name.empty() ? std::string{ fallback } : name))
				{
					add(CompilerStamp(*compiler));
				}
			}
			add(request.userToolchain.string());
			add(request.isMeson ? "meson" : "cmake");
			for (const auto& [name, value] : EnvironmentWithPrefix("CONAN_"))
			{
				add(name);
				add(value);
			}
			add(request.isLocked ? "locked" : "");
			return Sha256(key);
		}

		struct Installed
		{
			Dependencies dependencies{};
			std::string lock; // the lockfile the install resolved to
		};

		// What an environment is checked against: its generated files and each package's manifest.
		Json Stamps(const Dependencies& dependencies, const Json& folders)
		{
			Json stamps = Json::object();
			const auto add = [&](const fs::path& file) { stamps[file.string()] = FileStamp(file); };
			add(dependencies.toolchain);
			if (!dependencies.makeDependencies.empty())
			{
				add(dependencies.makeDependencies);
			}
			for (const auto& folder : folders) { add(fs::path{ folder.get<std::string>() } / "conanmanifest.txt"); }
			return stamps;
		}

		// A finished environment, if all of it is still as it was installed.
		std::optional<Installed> Load(const fs::path& stampFile)
		try
		{
			const auto stamp = Json::parse(ReadFile(stampFile).value_or(""), nullptr, false);
			if (stamp.is_discarded() || !fs::exists(stamp.value("toolchain", "")) ||
			    (!stamp.value("makeDependencies", "").empty() && !fs::exists(stamp.value("makeDependencies", ""))))
			{
				return std::nullopt;
			}
			const auto isPresent = [](const Json& folder) { return fs::exists(folder.get<std::string>()); };
			const auto isUnchanged = [](const auto& file) { return file.value() == Json(FileStamp(file.key())); };
			if (!std::ranges::all_of(stamp.at("folders"), isPresent) || !std::ranges::all_of(stamp.at("stamps").items(), isUnchanged))
			{
				return std::nullopt;
			}
			Installed installed{ .lock = stamp.value("lock", "") };
			installed.dependencies.toolchain = stamp.at("toolchain").get<std::string>();
			installed.dependencies.makeDependencies = stamp.at("makeDependencies").get<std::string>();
			for (const auto& entry : stamp.at("direct"))
			{
				installed.dependencies.direct.push_back({ .findName = entry.at(0), .target = entry.at(1) });
			}
			return installed;
		}
		catch (const Json::exception&) // a damaged record is a cache miss
		{
			return std::nullopt;
		}

		std::vector<std::string> InstallArguments(const DependencyRequest& request, const std::string& recipe, const fs::path& conan)
		{
			std::vector<std::string> arguments{ conan.string(), "install", request.conanfile.string(),
				                                "--output-folder=" + request.output.string(), "--build=missing", "--format=json",
				                                // never write CMakeUserPresets.json into the source tree
				                                "-c", "tools.cmake.cmaketoolchain:user_presets=" };
			const auto generators = request.isMeson ? std::vector{ "PkgConfigDeps", "MesonToolchain" } :
			                                          std::vector{ "CMakeDeps", "CMakeToolchain", "MakeDeps" };
			for (const auto* const generator : generators)
			{
				if (!recipe.contains(generator))
				{
					arguments.insert(arguments.end(), { "-g", generator });
				}
			}
			AppendSettings(arguments, request);
			if (!request.userToolchain.empty())
			{
				// "&:" limits it to the consumer; dependencies are built as their profile says.
				arguments.insert(
				    arguments.end(),
				    { "-c", "&:tools.cmake.cmaketoolchain:user_toolchain=[" + Json(request.userToolchain.string()).dump() + "]" });
			}
			if (fs::exists(request.lockfile))
			{
				arguments.push_back("--lockfile=" + request.lockfile.string());
				if (!request.isLocked)
				{
					arguments.emplace_back("--lockfile-partial");
				}
			}
			// Always record what was resolved: projects that share the environment need it.
			arguments.push_back("--lockfile-out=" + (request.output / "conan.lock").string());
			return arguments;
		}

		DependencyTarget ToTarget(const Json& node)
		{
			const auto reference = node.value("ref", "");
			const auto name = reference.substr(0, reference.find('/'));
			DependencyTarget target{ .findName = name, .target = name + "::" + name };
			const auto& properties = node.at("cpp_info").at("root").at("properties");
			if (properties.is_object())
			{
				target.findName = properties.value("cmake_file_name", target.findName);
				target.target = properties.value("cmake_target_name", target.target);
			}
			return target;
		}

		fs::path FindGenerated(const fs::path& output, const std::string_view name)
		{
			std::error_code error;
			for (fs::recursive_directory_iterator it{ output, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->path().filename() == name)
				{
					return it->path();
				}
			}
			return {};
		}

		// Returns the dependencies and the package folders they live in.
		Result<std::pair<Dependencies, Json>> ReadGraph(const std::string& output)
		{
			const auto graph = Json::parse(output, nullptr, false);
			if (graph.is_discarded() || !graph.contains("graph"))
			{
				return Fail("unexpected output from conan install");
			}
			const auto& nodes = graph.at("graph").at("nodes");
			Dependencies dependencies{ .isFreshInstall = true };
			Json folders = Json::array();
			for (const auto& [id, node] : nodes.items())
			{
				if ((id != "0") && node.at("package_folder").is_string())
				{
					folders.push_back(node.at("package_folder"));
				}
			}
			for (const auto& [id, edge] : nodes.at("0").at("dependencies").items())
			{
				if (edge.value("direct", false) && !edge.value("build", false))
				{
					dependencies.direct.push_back(ToTarget(nodes.at(id)));
				}
			}
			return std::pair{ dependencies, folders };
		}
	}

	namespace
	{
		// Runs `conan install` into `request.output` and describes the result in `stamp`.
		Result<Installed>
		Install(const DependencyRequest& request, const std::string& recipe, const fs::path& conan, const fs::path& stamp)
		{
			std::string output;
			ANPCX_TRY(conanCache, FileLock::Acquire(ConanLock()));
			static_cast<void>(conanCache); // held to the end of the scope
			ANPCX_TRY(code, Run({ .arguments = InstallArguments(request, recipe, conan), .capture = &output }));
			if (code != 0)
			{
				return Fail("conan install failed (see its output above)", ErrorKind::Failed);
			}
			ANPCX_TRY(graph, ReadGraph(output));
			auto& [dependencies, folders] = graph;
			if (request.isMeson)
			{
				dependencies.toolchain = FindGenerated(request.output, "conan_meson_native.ini");
				if (dependencies.toolchain.empty())
				{
					dependencies.toolchain = FindGenerated(request.output, "conan_meson_cross.ini");
				}
			}
			else
			{
				dependencies.toolchain = FindGenerated(request.output, "conan_toolchain.cmake");
				dependencies.makeDependencies = FindGenerated(request.output, "conandeps.mk");
			}
			if (dependencies.toolchain.empty() || (!request.isMeson && dependencies.makeDependencies.empty()))
			{
				return Fail("conan did not generate the expected files");
			}
			Json direct = Json::array();
			for (const auto& target : dependencies.direct) { direct.push_back({ target.findName, target.target }); }
			Installed installed{ .dependencies = dependencies, .lock = ReadFile(request.output / "conan.lock").value_or("") };
			const Json description{ { "toolchain", dependencies.toolchain.string() },
				                    { "makeDependencies", dependencies.makeDependencies.string() },
				                    { "folders", folders },
				                    { "stamps", Stamps(dependencies, folders) },
				                    { "direct", direct },
				                    { "lock", installed.lock } };
			// Written last and atomically: its presence marks a finished environment.
			ANPCX_CHECK(WriteFile(stamp, description.dump()));
			return installed;
		}

		Result<Dependencies> Publish(const DependencyRequest& request, const Installed& installed)
		{
			if (request.isWritingLock && !request.isLocked && !installed.lock.empty())
			{
				ANPCX_CHECK(WriteFile(request.lockfile, installed.lock));
			}
			return installed.dependencies;
		}

		Result<Dependencies> InstallShared(const DependencyRequest& request, const std::string& recipe, const fs::path& conan)
		{
			const auto root = CacheRoot() / "envs";
			std::error_code error;
			fs::create_directories(root, error);
			if (error)
			{
				return Fail("cannot create " + root.string() + ": " + error.message());
			}
			const auto key = InputKey(request, recipe, conan);
			const auto stamp = root / (key + ".json");
			ANPCX_TRY(lock, FileLock::Acquire(root / (key + ".lock")));
			static_cast<void>(lock); // held to the end of the scope
			if (!request.isForced)
			{
				if (const auto existing = Load(stamp))
				{
					return Publish(request, *existing);
				}
			}
			auto shared = request;
			// Never rewrite an environment in place: another project's build may be reading it.
			// shortcut: replaced directories stay until `anpcx cache clean`; collect by reachability if they add up.
			shared.output = root / "generators" / key;
			for (auto generation = 2; fs::exists(shared.output); ++generation)
			{
				shared.output = root / "generators" / (key + "-" + std::to_string(generation));
			}
			fs::remove(stamp, error);
			ANPCX_TRY(installed, Install(shared, recipe, conan, stamp));
			ANPCX_TRY(dependencies, Publish(request, installed));
			// The next run of this project sees the new lockfile, so file the environment under that key too.
			ANPCX_CHECK(WriteFile(root / (InputKey(request, recipe, conan) + ".json"), ReadFile(stamp).value_or("")));
			return dependencies;
		}
	}

	Result<Dependencies> InstallDependencies(const DependencyRequest& request)
	{
		ANPCX_TRY(conan, FindConan());
		if (request.isLocked && !fs::exists(request.lockfile))
		{
			return Fail("--locked needs " + request.lockfile.string() + "; create it with `anpcx lock`");
		}
		const auto recipe = ReadFile(request.conanfile);
		if (!recipe)
		{
			return Fail("cannot read " + request.conanfile.string());
		}
		if (IsShareable(request, *recipe))
		{
			return InstallShared(request, *recipe, conan);
		}
		std::error_code error;
		fs::create_directories(request.output, error);
		ANPCX_TRY(installed, Install(request, *recipe, conan, request.output / "anpcx-deps.json"));
		return Publish(request, installed);
	}

	Result<> LockDependencies(const DependencyRequest& request, const bool isKeepingPins)
	{
		ANPCX_TRY(conan, FindConan());
		std::vector<std::string> arguments{ conan.string(), "lock", "create", request.conanfile.string(),
			                                "--lockfile-out=" + request.lockfile.string() };
		AppendSettings(arguments, request);
		if (!isKeepingPins && !request.isOffline)
		{
			arguments.emplace_back("--update");
		}
		if (isKeepingPins && fs::exists(request.lockfile))
		{
			arguments.insert(arguments.end(), { "--lockfile=" + request.lockfile.string(), "--lockfile-partial" });
		}
		ANPCX_TRY(conanCache, FileLock::Acquire(ConanLock()));
		static_cast<void>(conanCache); // held to the end of the scope
		ANPCX_TRY(code, Run({ .arguments = arguments, .isStdoutToStderr = true }));
		if (code != 0)
		{
			return Fail("conan lock create failed (see its output above)", ErrorKind::Failed);
		}
		return {};
	}
}
