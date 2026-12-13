#include <package/providers/conan/Conan.h>

#include <artifact/Cache.h>
#include <core/Hash.h>
#include <package/providers/conan/Conflict.h>
#include <package/providers/conan/Graph.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>
#include <toolchain/Compiler.h>
#include <toolchain/Makefile.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <optional>
#include <print>
#include <set>
#include <utility>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;

		// The request together with the conanfile it resolved to.
		struct Job : PrepareRequest
		{
			fs::path recipe;
		};

		fs::path ConanHome()
		{
			const auto home = GetEnvironment("CONAN_HOME");
			if (!home.empty())
			{
				return home;
			}
			const auto user = GetEnvironment("HOME");
			return fs::path{ user.empty() ? GetEnvironment("USERPROFILE") : user } / ".conan2";
		}

		// Conan's cache is not safe for concurrent use, so anpcx processes take turns.
		fs::path ConanLock()
		{
			return ConanHome() / "anpcx.lock";
		}

		constexpr std::array KnownSettings{ std::string_view{ "profile-host" }, std::string_view{ "profile-build" },
			                                std::string_view{ "build-policy" }, std::string_view{ "remotes" } };
		// The tables whose entries are passed on, and the option that takes them.
		constexpr std::array KnownTables{ std::pair{ std::string_view{ "settings." }, "-s" },
			                              std::pair{ std::string_view{ "options." }, "-o" },
			                              std::pair{ std::string_view{ "conf." }, "-c" } };

		Result<> CheckSettings(const ProviderSettings& settings)
		{
			for (const auto& [key, values] : settings)
			{
				const auto isInTable =
				    std::ranges::any_of(KnownTables, [&](const auto& table) { return key.starts_with(table.first); });
				if (!isInTable && !std::ranges::contains(KnownSettings, key))
				{
					return Fail(
					    "anpcx.toml: unknown setting '" + key +
					    "' in [providers.conan]; it takes profile-host, profile-build, build-policy, remotes and the "
					    "tables "
					    "settings, options and conf");
				}
				if (key == "settings.build_type")
				{
					return Fail("anpcx.toml: the build type is set by configuration in [build], for the project and its packages");
				}
				if ((key != "remotes") && (values.size() != 1))
				{
					return Fail("anpcx.toml: '" + key + "' in [providers.conan] takes one value");
				}
			}
			return {};
		}

		// The profile for `key`: a file of the project, or a name Conan knows.
		std::string Profile(const PrepareRequest& request, const std::string& key)
		{
			const auto found = request.settings.find(key);
			const auto name = (found == request.settings.end()) ? std::string{ "default" } : found->second.front();
			std::error_code error;
			const auto file = request.root / name;
			return fs::is_regular_file(file, error) ? file.string() : name;
		}

		std::string ReadProfile(const std::string& profile)
		{
			return ReadFile(ConanHome() / "profiles" / profile).value_or(""); // an absolute path replaces the directory
		}

		Result<fs::path> FindConan(const PrepareRequest& request)
		{
			const auto conan = Which("conan");
			if (!conan)
			{
				return Fail("dependencies need Conan 2 (not found on PATH): https://docs.conan.io/2/installation.html");
			}
			const auto file = ConanHome() / "profiles/default";
			const auto isUsed = (Profile(request, "profile-host") == "default") || (Profile(request, "profile-build") == "default");
			if (!isUsed || fs::exists(file))
			{
				return *conan;
			}
			// What a user would be told to do; an existing profile is never touched.
			std::error_code error;
			fs::create_directories(ConanHome(), error); // for the lock; a failure shows there
			ANPCX_TRY(lock, FileLock::Acquire(ConanLock()));
			static_cast<void>(lock); // held to the end of the scope
			if (!fs::exists(file))
			{
				ANPCX_TRY(code, Run({ .arguments = { conan->string(), "profile", "detect" }, .output = OutputRouting::Stderr }));
				if ((code != 0) || !fs::exists(file))
				{
					return Fail("Conan has no default profile, and `conan profile detect` could not create one");
				}
			}
			return *conan;
		}

		fs::path UserToolchain(const PrepareRequest& request)
		{
			const auto* const toolchain = std::get_if<ToolchainRequest>(&request.integration);
			return (toolchain != nullptr) ? toolchain->user : fs::path{};
		}

		// Conan compares options and reads configuration as Python does, where TOML's booleans mean nothing.
		std::string PythonValue(const std::string& value)
		{
			if (value == "true")
			{
				return "True";
			}
			return (value == "false") ? "False" : value;
		}

		void AppendSettings(std::vector<std::string>& arguments, const Job& request)
		{
			for (const auto& [key, option] : { std::pair{ "profile-host", "-pr:h=" }, std::pair{ "profile-build", "-pr:b=" } })
			{
				if (request.settings.contains(key))
				{
					arguments.push_back(option + Profile(request, key));
				}
			}
			arguments.insert(arguments.end(), { "-s", "build_type=" + std::string{ ToString(request.buildType) } });
			if (request.standard != CppStandard::Unspecified)
			{
				arguments.insert(arguments.end(), { "-s", "compiler.cppstd=" + std::to_string(std::to_underlying(request.standard)) });
			}
			// After the standard of [project], so that a setting of the same name wins.
			for (const auto& [key, values] : request.settings)
			{
				for (const auto& [table, option] : KnownTables)
				{
					if (key.starts_with(table))
					{
						arguments.insert(arguments.end(), { option, key.substr(table.size()) + "=" + PythonValue(values.front()) });
					}
				}
			}
			const auto remotes = request.settings.find("remotes");
			if (request.network == NetworkPolicy::Offline)
			{
				arguments.emplace_back("--no-remote");
			}
			else if (remotes != request.settings.end())
			{
				for (const auto& remote : remotes->second) { arguments.push_back("-r=" + remote); }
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
		bool IsShareable(const Job& request, const std::string& recipe)
		{
			// A Python recipe can read anything; [layout] makes the output depend on the project path.
			if ((request.recipe.extension() == ".py") || recipe.contains("[layout]"))
			{
				return false;
			}
			// An included toolchain file is not tracked.
			if (ReadFile(UserToolchain(request)).value_or("").contains("include("))
			{
				return false;
			}
			// Templated or including profiles can read files and variables Anpcx does not track.
			const auto profile = ReadProfile(Profile(request, "profile-host")) + ReadProfile(Profile(request, "profile-build"));
			return !profile.contains("{{") && !profile.contains("{%") && !profile.contains("include(");
		}

		// Every input that can change what `conan install` produces.
		std::string InputKey(const Job& request, const std::string& recipe, const fs::path& conan)
		{
			std::string key;
			const auto add = [&](const std::string_view part) {
				key += part;
				key += '\0';
			};
			add("anpcx env 7"); // bump when what an environment holds changes
			// `newest` must not be handed what `compatible` held back.
			add((request.resolution == ResolutionMode::Newest) ? "newest" : "");
			add(HostName()); // a cache directory can be shared between machines
			add(recipe);
			add(ReadFile(request.lockfile).value_or(""));
			add(ToString(request.buildType));
			add(std::to_string(std::to_underlying(request.standard)));
			add(FileStamp(conan));
			add(FileStamp(Which("cmake").value_or(""))); // builds what has no binary
			add(ConanHome().string());
			for (const auto* const file : { "global.conf", "settings.yml", "settings_user.yml", "remotes.json", "editable_packages.json" })
			{
				add(ReadFile(ConanHome() / file).value_or(""));
			}
			add(ReadTree(ConanHome() / "profiles"));
			for (const auto& [name, values] : request.settings)
			{
				add(name);
				for (const auto& value : values) { add(value); }
			}
			for (const auto* const name : { "profile-host", "profile-build" })
			{
				add(Profile(request, name));
				add(ReadProfile(Profile(request, name)));
			}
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
			add(UserToolchain(request).string());
			add(ReadFile(UserToolchain(request)).value_or(""));
			add((KindOf(request.integration) == IntegrationKind::MachineFile) ? "meson" : "cmake");
			for (const auto& [name, value] : EnvironmentWithPrefix("CONAN_"))
			{
				add(name);
				add(value);
			}
			add((request.lockPolicy == LockPolicy::Locked) ? "locked" : "");
			return Sha256(key);
		}

		// The files an environment consists of, whatever form the build consumes them in.
		struct Files
		{
			std::filesystem::path toolchain; // or Meson's native or cross file
			std::vector<DependencyTarget> direct;
			std::filesystem::path makeDependencies; // conandeps.mk: flags for direct compilation
			bool isFreshInstall{ false };
		};

		struct Installed
		{
			Files dependencies{};
			std::string lock; // the lockfile the install resolved to
		};

		// What an environment is checked against: its generated files and each package's manifest.
		Json Stamps(const Files& dependencies, const Json& folders)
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

		Json ToJson(const DependencyGraph& graph)
		{
			auto nodes = Json::array();
			for (const auto& [name, version, isBuildTool, dependencies, features, source] : graph.nodes)
			{
				nodes.push_back({ name, version, isBuildTool, dependencies, features, source });
			}
			return nodes;
		}

		// The graph an environment was installed from; empty when there is no usable one.
		std::optional<DependencyGraph> LoadGraph(const fs::path& stampFile)
		try
		{
			const auto stamp = Json::parse(ReadFile(stampFile).value_or(""), nullptr, false);
			DependencyGraph graph;
			for (const auto& node : stamp.at("graph"))
			{
				graph.nodes.push_back(
				    { .name = node.at(0),
				      .version = node.at(1),
				      .isBuildTool = node.at(2),
				      .dependencies = node.at(3),
				      .features = node.at(4),
				      .source = node.at(5) });
			}
			return graph.nodes.empty() ? std::nullopt : std::optional{ std::move(graph) };
		}
		catch (const Json::exception&) // a damaged record is a cache miss
		{
			return std::nullopt;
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
				installed.dependencies.direct.push_back(
				    { .findName = entry.at(0), .target = entry.at(1), .package = entry.at(2) });
			}
			return installed;
		}
		catch (const Json::exception&) // a damaged record is a cache miss
		{
			return std::nullopt;
		}

		std::string BuildPolicy(const PrepareRequest& request)
		{
			const auto found = request.settings.find("build-policy");
			return (found == request.settings.end()) ? "missing" : found->second.front();
		}

		// Conan would report another provider's lockfile as a missing version.
		Result<> CheckLockfile(const fs::path& lockfile)
		{
			const auto lock = Json::parse(ReadFile(lockfile).value_or(""), nullptr, false);
			if (lock.is_object() && lock.contains("provider"))
			{
				return Fail(lockfile.string() + " was not written for Conan; `anpcx update` writes a new one");
			}
			return {};
		}

		void AppendLockfile(std::vector<std::string>& arguments, const Job& request, const bool isPartial)
		{
			if (!fs::exists(request.lockfile))
			{
				return;
			}
			arguments.push_back("--lockfile=" + request.lockfile.string());
			if (isPartial)
			{
				arguments.emplace_back("--lockfile-partial");
			}
		}

		std::string RecipeText(const std::vector<Requirement>& packages)
		{
			std::string text{ "[requires]\n" };
			for (const auto& package : packages) { text += RequirementLine(package); }
			return text;
		}

		// Runs `attempt`, which calls Conan and says how it ended, until the requirements have no conflict. anpcx picks
		// no version: it changes how automatic ones are asked for and lets Conan resolve again. A project's own
		// conanfile is never rewritten.
		template <typename Attempt>
		Result<>
		ResolveConflicts(const Job& request, const fs::path& conan, const bool usesLockfile, const std::string_view what, const Attempt& attempt)
		{
			constexpr auto MaxAttempts = 8;
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			Relaxation relaxation{ .packages = (declared != nullptr) ? declared->packages : std::vector<Requirement>{} };
			relaxation.mayHoldBack = request.resolution != ResolutionMode::Newest;
			std::optional<Conflict> first;
			for (auto attempts = 1;; ++attempts)
			{
				ANPCX_TRY(code, attempt(attempts > 1));
				if (code == 0)
				{
					return {};
				}
				if ((relaxation.packages.size() < 2) || (attempts == MaxAttempts))
				{
					break;
				}
				std::vector<std::string> arguments{ conan.string(),          "graph",         "info",
					                                request.recipe.string(), "--format=json", "-vquiet" };
				AppendSettings(arguments, request);
				if (usesLockfile)
				{
					AppendLockfile(arguments, request, request.lockPolicy == LockPolicy::Update);
				}
				std::string graph;
				ANPCX_TRY(diagnosis, Run({ .arguments = arguments, .capture = &graph }));
				static_cast<void>(diagnosis); // the output says more than the exit code
				const auto conflict = ParseConflict(graph);
				if (!conflict)
				{
					break;
				}
				first = first ? first : conflict;
				const auto change = Relax(relaxation, *conflict);
				if (!change)
				{
					break;
				}
				std::println(stderr, "anpcx: {}", *change);
				ANPCX_CHECK(WriteFile(request.recipe, RecipeText(relaxation.packages)));
			}
			if (first && (declared != nullptr))
			{
				return Fail(Explain(*first, declared->packages), ErrorKind::Failed);
			}
			return Fail(std::string{ what } + " failed (see its output above)", ErrorKind::Failed);
		}

		std::vector<std::string> InstallArguments(const Job& request, const std::string& recipe, const fs::path& conan)
		{
			std::vector<std::string> arguments{ conan.string(), "install", request.recipe.string(),
				                                "--output-folder=" + request.output.string(),
				                                "--build=" + BuildPolicy(request), "--format=json",
				                                // never write CMakeUserPresets.json into the source tree
				                                "-c", "tools.cmake.cmaketoolchain:user_presets=" };
			const auto generators = (KindOf(request.integration) == IntegrationKind::MachineFile) ?
			    std::vector{ "PkgConfigDeps", "MesonToolchain" } :
			    std::vector{ "CMakeDeps", "CMakeToolchain", "MakeDeps" };
			for (const auto* const generator : generators)
			{
				if (!recipe.contains(generator))
				{
					arguments.insert(arguments.end(), { "-g", generator });
				}
			}
			AppendSettings(arguments, request);
			if (const auto own = UserToolchain(request); !own.empty())
			{
				// "&:" limits it to the consumer; dependencies are built as their profile says.
				arguments.insert(
				    arguments.end(), { "-c", "&:tools.cmake.cmaketoolchain:user_toolchain=[" + Json(own.string()).dump() + "]" });
			}
			AppendLockfile(arguments, request, request.lockPolicy == LockPolicy::Update);
			// Always record what was resolved: projects that share the environment need it.
			arguments.push_back("--lockfile-out=" + (request.output / "conan.lock").string());
			return arguments;
		}

		DependencyTarget ToTarget(const Json& node)
		{
			const auto reference = node.value("ref", "");
			const auto name = reference.substr(0, reference.find('/'));
			DependencyTarget target{ .findName = name, .target = name + "::" + name, .package = name };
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
		Result<std::pair<Files, Json>> ReadGraph(const std::string& output)
		{
			const auto graph = Json::parse(output, nullptr, false);
			if (graph.is_discarded() || !graph.contains("graph"))
			{
				return Fail("unexpected output from conan install");
			}
			const auto& nodes = graph.at("graph").at("nodes");
			Files dependencies{ .isFreshInstall = true };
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
		Result<Installed> Install(const Job& request, const std::string& recipe, const fs::path& conan, const fs::path& stamp)
		{
			std::string output;
			ANPCX_TRY(conanCache, FileLock::Acquire(ConanLock()));
			static_cast<void>(conanCache); // held to the end of the scope
			ANPCX_CHECK(ResolveConflicts(request, conan, true, "conan install", [&](const bool isRetry) {
				auto arguments = InstallArguments(request, recipe, conan);
				// What clashed may still be in the lockfile; keeping it would break a later --locked.
				if (isRetry && (request.lockPolicy == LockPolicy::Update) && fs::exists(request.lockfile))
				{
					arguments.emplace_back("--lockfile-clean");
				}
				output.clear();
				return Run({ .arguments = arguments, .capture = &output });
			}));
			ANPCX_TRY(graph, ReadGraph(output));
			auto& [dependencies, folders] = graph;
			const auto isMeson = KindOf(request.integration) == IntegrationKind::MachineFile;
			if (isMeson)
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
			// MakeDeps writes nothing when there is nothing to depend on, as with test requirements switched off.
			const auto lacksFlags = !isMeson && !dependencies.direct.empty() && dependencies.makeDependencies.empty();
			if (dependencies.toolchain.empty() || lacksFlags)
			{
				return Fail("conan did not generate the expected files");
			}
			Json direct = Json::array();
			for (const auto& target : dependencies.direct)
			{
				direct.push_back({ target.findName, target.target, target.package });
			}
			Installed installed{ .dependencies = dependencies, .lock = ReadFile(request.output / "conan.lock").value_or("") };
			// A graph that cannot be read only means `tree` asks Conan again.
			const auto resolved = ParseConanGraph(output);
			const Json description{ { "toolchain", dependencies.toolchain.string() },
				                    { "graph", resolved ? ToJson(*resolved) : Json::array() },
				                    { "makeDependencies", dependencies.makeDependencies.string() },
				                    { "folders", folders },
				                    { "stamps", Stamps(dependencies, folders) },
				                    { "direct", direct },
				                    { "lock", installed.lock } };
			// Written last and atomically: its presence marks a finished environment.
			ANPCX_CHECK(WriteFile(stamp, description.dump()));
			return installed;
		}

		Result<Files> Publish(const Job& request, const Installed& installed)
		{
			if ((request.lockWrite == LockWrite::Record) && (request.lockPolicy == LockPolicy::Update) &&
			    !installed.lock.empty())
			{
				ANPCX_CHECK(WriteFile(request.lockfile, installed.lock));
			}
			return installed.dependencies;
		}

		// Stands beside an environment while Conan writes it, so that nothing can be reading the directory.
		fs::path Unfinished(const fs::path& environment)
		{
			auto marker = environment;
			marker += ".unfinished";
			return marker;
		}

		Result<Files> InstallShared(const Job& request, const std::string& recipe, const fs::path& conan)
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
			if (request.reuse == ReusePolicy::Reuse)
			{
				if (const auto existing = Load(stamp))
				{
					return Publish(request, *existing);
				}
			}
			auto shared = request;
			// Never rewrite an environment in place: another project's build may be reading it.
			// shortcut: replaced directories stay until `anpcx cache clean`; collect by reachability if they add up.
			const auto directory = root / "generators" / key;
			shared.output = directory;
			// With a record the last install finished, even if it was killed before it removed its marker.
			const auto isFinished = fs::exists(stamp);
			for (auto generation = 2; fs::exists(shared.output) && (isFinished || !fs::exists(Unfinished(shared.output))); ++generation)
			{
				fs::remove(Unfinished(shared.output), error);
				shared.output = directory;
				shared.output += "-" + std::to_string(generation);
			}
			fs::remove_all(shared.output, error); // what an interrupted install left
			fs::remove(stamp, error);
			ANPCX_CHECK(WriteFile(Unfinished(shared.output), ""));
			const auto result = Install(shared, recipe, conan, stamp);
			if (!result)
			{
				fs::remove_all(shared.output, error);
				fs::remove(Unfinished(shared.output), error);
				return std::unexpected{ result.error() };
			}
			if (!fs::remove(Unfinished(shared.output), error))
			{
				return Fail("cannot finish " + shared.output.string() + ": " + error.message());
			}
			const auto& installed = *result;
			ANPCX_TRY(dependencies, Publish(request, installed));
			// The next run of this project sees the new lockfile, so file the environment under that key too.
			ANPCX_CHECK(WriteFile(root / (InputKey(request, recipe, conan) + ".json"), ReadFile(stamp).value_or("")));
			return dependencies;
		}

		// The C++ standard library chosen by the Conan profile must be used for the file too.
		void AppendStandardLibrary(std::vector<std::string>& arguments, const fs::path& toolchain)
		{
			const auto text = ReadFile(toolchain).value_or("");
			if (text.contains("-stdlib=libc++"))
			{
				arguments.emplace_back("-stdlib=libc++");
			}
			if (text.contains("_GLIBCXX_USE_CXX11_ABI=0"))
			{
				arguments.emplace_back("-D_GLIBCXX_USE_CXX11_ABI=0");
			}
		}

		void AppendDependencyFlags(CompilerFlags& flags, const fs::path& makeDependencies)
		{
			// -isystem, as CMake does for imported targets.
			const MakeVariables consumer{ { "CONAN_INCLUDE_DIR_FLAG", { "-isystem" } },
				                          { "CONAN_LIB_DIR_FLAG", { "-L" } },
				                          { "CONAN_LIB_FLAG", { "-l" } },
				                          { "CONAN_SYSTEM_LIB_FLAG", { "-l" } },
				                          { "CONAN_DEFINE_FLAG", { "-D" } },
				                          { "CONAN_FRAMEWORK_DIR_FLAG", { "-F" } } };
			auto variables = ParseMakeVariables(ReadFile(makeDependencies).value_or(""), consumer);
			const auto append = [&](std::vector<std::string>& target, const std::string& name) {
				const auto& values = variables[name];
				target.insert(target.end(), values.begin(), values.end());
			};
			append(flags.compile, "CONAN_INCLUDE_DIRS");
			append(flags.compile, "CONAN_DEFINES");
			append(flags.compile, "CONAN_CXXFLAGS");
			append(flags.link, "CONAN_OBJECTS");
			append(flags.link, "CONAN_LIB_DIRS");
			for (const auto& directory : variables["CONAN_LIB_DIRS"])
			{
				flags.link.push_back("-Wl,-rpath," + directory.substr(2)); // for shared packages
			}
			append(flags.link, "CONAN_LIBS");
			append(flags.link, "CONAN_SYSTEM_LIBS");
			append(flags.link, "CONAN_FRAMEWORK_DIRS");
			for (const auto& framework : variables["CONAN_FRAMEWORKS"])
			{
				flags.link.insert(flags.link.end(), { "-framework", framework });
			}
			append(flags.link, "CONAN_EXELINKFLAGS");
		}

		PackageEnvironment ToEnvironment(const Job& request, const Files& files)
		{
			PackageEnvironment environment{ .targets = files.direct,
				                            .status = files.isFreshInstall ? EnvironmentStatus::Installed : EnvironmentStatus::Reused };
			switch (KindOf(request.integration))
			{
			case IntegrationKind::Toolchain: environment.integration = ToolchainFile{ .path = files.toolchain }; break;
			case IntegrationKind::MachineFile:
				environment.integration =
				    MachineFile{ .path = files.toolchain,
					             .kind = (files.toolchain.filename() == "conan_meson_cross.ini") ? MachineKind::Cross :
					                                                                               MachineKind::Native };
				break;
			case IntegrationKind::CompilerFlags: {
				CompilerFlags flags;
				if (const auto* const wanted = std::get_if<CompilerFlagsRequest>(&request.integration);
				    (wanted != nullptr) && (wanted->language == Language::Cxx))
				{
					AppendStandardLibrary(flags.compile, files.toolchain);
				}
				AppendDependencyFlags(flags, files.makeDependencies);
				environment.integration = std::move(flags);
				break;
			}
			}
			return environment;
		}

		// Asks Conan for the graph, with what an install would be given. Nothing is downloaded or built.
		Result<DependencyGraph> QueryGraph(const Job& request, const fs::path& conan)
		{
			std::string output;
			ANPCX_TRY(conanCache, FileLock::Acquire(ConanLock()));
			static_cast<void>(conanCache); // held to the end of the scope
			ANPCX_CHECK(ResolveConflicts(request, conan, true, "conan graph info", [&](const bool /*isRetry*/) {
				std::vector<std::string> arguments{ conan.string(), "graph", "info", request.recipe.string(), "--format=json" };
				AppendSettings(arguments, request);
				AppendLockfile(arguments, request, request.lockPolicy == LockPolicy::Update);
				output.clear();
				return Run({ .arguments = arguments, .capture = &output });
			}));
			return ParseConanGraph(output);
		}

		// The conanfile to install, written here for declared requirements; empty with nothing to install.
		Result<Job> MakeJob(const PrepareRequest& request)
		{
			ANPCX_CHECK(CheckSettings(request.settings));
			ANPCX_CHECK(CheckResolution(request));
			Job job{ request, {} };
			if (const auto* const native = std::get_if<NativeManifest>(&request.source))
			{
				job.recipe = native->file;
				return job;
			}
			const auto& packages = std::get<DeclaredRequirements>(request.source).packages;
			if (packages.empty())
			{
				return job;
			}
			job.recipe = job.directory / "conanfile.txt";
			job.lockWrite = LockWrite::Record;
			ANPCX_CHECK(WriteFile(job.recipe, RecipeText(packages)));
			return job;
		}

		// What Conan is asked with: the program and the recipe's text.
		struct Checked
		{
			fs::path conan;
			std::string recipe;
		};

		Result<Checked> CheckJob(const Job& request)
		{
			ANPCX_TRY(conan, FindConan(request));
			ANPCX_CHECK(CheckLockfile(request.lockfile));
			if ((request.lockPolicy == LockPolicy::Locked) && !fs::exists(request.lockfile))
			{
				return Fail("--locked needs " + request.lockfile.string() + "; create it with `anpcx lock`");
			}
			const auto recipe = ReadFile(request.recipe);
			if (!recipe)
			{
				return Fail("cannot read " + request.recipe.string());
			}
			return Checked{ .conan = conan, .recipe = *recipe };
		}

		Result<PackageEnvironment> Resolve(const Job& request)
		{
			if (request.recipe.empty())
			{
				return PackageEnvironment{};
			}
			ANPCX_TRY(checked, CheckJob(request));
			const auto& [conan, recipe] = checked;
			if (IsShareable(request, recipe))
			{
				ANPCX_TRY(files, InstallShared(request, recipe, conan));
				return ToEnvironment(request, files);
			}
			std::error_code error;
			fs::create_directories(request.output, error);
			ANPCX_TRY(installed, Install(request, recipe, conan, request.output / "anpcx-deps.json"));
			ANPCX_TRY(files, Publish(request, installed));
			return ToEnvironment(request, files);
		}
	}

	std::string RequirementLine(const Requirement& requirement)
	{
		const auto& [name, version] = requirement;
		return name + "/" + (IsRange(version) ? "[" + version + "]" : version) + "\n";
	}

	Result<PackageEnvironment> InstallDependencies(const PrepareRequest& prepare)
	{
		ANPCX_TRY(request, MakeJob(prepare));
		return Resolve(request);
	}

	Result<> LockDependencies(const LockRequest& lock)
	{
		ANPCX_TRY(request, MakeJob(lock.prepare));
		const auto isKeepingPins = lock.pins == PinPolicy::Keep;
		ANPCX_TRY(conan, FindConan(request));
		if (isKeepingPins)
		{
			ANPCX_CHECK(CheckLockfile(request.lockfile));
		}
		std::vector<std::string> arguments{ conan.string(), "lock", "create", request.recipe.string(),
			                                "--lockfile-out=" + request.lockfile.string() };
		AppendSettings(arguments, request);
		if (!isKeepingPins && (request.network == NetworkPolicy::Online))
		{
			arguments.emplace_back("--update");
		}
		if (isKeepingPins)
		{
			AppendLockfile(arguments, request, true);
		}
		ANPCX_TRY(conanCache, FileLock::Acquire(ConanLock()));
		static_cast<void>(conanCache); // held to the end of the scope
		return ResolveConflicts(request, conan, isKeepingPins, "conan lock create", [&](const bool isRetry) {
			auto attempt = arguments;
			if (isRetry && isKeepingPins && fs::exists(request.lockfile))
			{
				attempt.emplace_back("--lockfile-clean");
			}
			return Run({ .arguments = attempt, .output = OutputRouting::Stderr });
		});
	}

	bool ConanProvider::OwnsLockfile(const std::string_view text)
	{
		return !text.contains("\"provider\""); // a damaged file is still Conan's to report
	}

	Result<PackageEnvironment> ConanProvider::Prepare(const PrepareRequest& request)
	{
		ANPCX_TRY(job, MakeJob(request));
		if (job.recipe.empty())
		{
			return PackageEnvironment{};
		}
		if (const auto* const toolchain = std::get_if<ToolchainRequest>(&job.integration))
		{
			ANPCX_CHECK(RejectPresetToolchain(*toolchain, "conan_toolchain.cmake", "conanfile needs Conan's"));
		}
		return Resolve(job);
	}

	Result<std::optional<SyncResult>> ConanProvider::Sync(const SyncRequest& request)
	{
		ANPCX_TRY(job, MakeJob(request));
		if (job.recipe.empty())
		{
			return std::optional<SyncResult>{};
		}
		ANPCX_TRY(environment, Resolve(job));
		return std::optional{ SyncResult{ .dependencies = environment.targets.size(), .status = environment.status } };
	}

	Result<std::optional<LockResult>> ConanProvider::Lock(const LockRequest& request)
	{
		ANPCX_TRY(job, MakeJob(request.prepare));
		if (job.recipe.empty())
		{
			return std::optional<LockResult>{};
		}
		ANPCX_CHECK(LockDependencies(request));
		return std::optional{ LockResult{ .lockfile = job.lockfile } };
	}

	Result<std::optional<DependencyGraph>> ConanProvider::Graph(const SyncRequest& request)
	{
		ANPCX_TRY(job, MakeJob(request));
		if (job.recipe.empty())
		{
			return std::optional<DependencyGraph>{};
		}
		ANPCX_TRY(checked, CheckJob(job));
		// An environment that would be reused already holds the graph the build uses.
		if ((job.reuse == ReusePolicy::Reuse) && IsShareable(job, checked.recipe))
		{
			const auto stamp = CacheRoot() / "envs" / (InputKey(job, checked.recipe, checked.conan) + ".json");
			if (auto known = Load(stamp) ? LoadGraph(stamp) : std::nullopt)
			{
				return known;
			}
		}
		ANPCX_TRY(graph, QueryGraph(job, checked.conan));
		return std::optional{ std::move(graph) };
	}

	bool ConanProvider::IsAvailable()
	{
		return Which("conan").has_value();
	}
}
