#include <package/providers/conan/Conan.h>

#include <artifact/Cache.h>
#include <core/Hash.h>
#include <core/Text.h>
#include <package/Settings.h>
#include <package/providers/conan/Compatibility.h>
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
#include <cctype>
#include <charconv>
#include <chrono>
#include <optional>
#include <print>
#include <set>
#include <sstream>
#include <utility>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;

		// The request together with the conanfile it resolved to.
		constexpr std::string_view ToolchainName{ "conan_toolchain.cmake" };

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

		// The tables whose entries are passed on, and the option that takes them.
		constexpr std::array KnownTables{ std::pair{ std::string_view{ "settings" }, "-s" },
			                              std::pair{ std::string_view{ "options" }, "-o" },
			                              std::pair{ std::string_view{ "conf" }, "-c" },
			                              // The same for the build machine's profile.
			                              std::pair{ std::string_view{ "build-settings" }, "-s:b" },
			                              std::pair{ std::string_view{ "build-options" }, "-o:b" },
			                              std::pair{ std::string_view{ "build-conf" }, "-c:b" } };
		// What anpcx itself decides, so that --locked, --offline and the environment's directory cannot be undone.
		constexpr std::array ReservedArguments{
			std::string_view{ "--lockfile" }, std::string_view{ "--lockfile-out" },
			std::string_view{ "--lockfile-clean" }, std::string_view{ "--lockfile-partial" }, std::string_view{ "-l" },
			std::string_view{ "--update" }, std::string_view{ "-u" }, std::string_view{ "--no-remote" },
			std::string_view{ "-nr" }, std::string_view{ "--remote" }, std::string_view{ "-r" },
			std::string_view{ "--output-folder" }, std::string_view{ "-of" }, std::string_view{ "--build" },
			std::string_view{ "-b" }, std::string_view{ "--format" }, std::string_view{ "-f" },
			// A profile named here would not be part of what decides reuse: profile-host and profile-build are.
			std::string_view{ "-pr" }, std::string_view{ "-pr:h" }, std::string_view{ "-pr:b" },
			std::string_view{ "-pr:a" }, std::string_view{ "--profile" }, std::string_view{ "--profile:host" },
			std::string_view{ "--profile:build" }, std::string_view{ "--profile:all" }
		};
		constexpr std::array ReservedVariables{ std::string_view{ "CONAN_HOME" } }; // anpcx locks and tracks it
		constexpr int DefaultConflictAttempts{ 64 };

		// The value as Conan reads it: Python's words for the booleans.
		std::string ConanValue(const Json& value)
		{
			if (value.is_string() && (value != "true") && (value != "false"))
			{
				return value.get<std::string>();
			}
			const auto text = value.is_string() ? value.get<std::string>() : value.dump();
			if (text == "true")
			{
				return "True";
			}
			return text == "false" ? "False" : text;
		}

		Result<>
		AddEntries(std::map<std::string, std::string>& entries, const std::string_view table, const std::string& name, const Json& value)
		{
			if (value.is_object())
			{
				for (const auto& [key, nested] : value.items())
				{
					auto full = name;
					full.append(full.empty() ? "" : ".").append(key);
					ANPCX_CHECK(AddEntries(entries, table, full, nested));
				}
				return {};
			}
			if (value.is_array() && !table.ends_with("conf"))
			{
				return BadSetting("conan", std::format("{}.{} takes one value", table, name));
			}
			entries[name] = ConanValue(value);
			return {};
		}

		// `settings.compiler.version` in TOML, nested or quoted, is Conan's "compiler.version". Python reads the values.
		Result<std::map<std::string, std::string>> Entries(const ProviderSettings& settings, const std::string_view table)
		{
			std::map<std::string, std::string> entries;
			const auto found = settings.find(table);
			if (found == settings.end())
			{
				return entries;
			}
			if (!found->is_object())
			{
				return BadSetting("conan", std::format("{} is a table", table));
			}
			ANPCX_CHECK(AddEntries(entries, table, "", *found));
			return entries;
		}

		Result<> CheckSettings(const ProviderSettings& settings)
		{
			ANPCX_CHECK(CheckKeys(settings, "conan", ConanProvider::Descriptor().settings));
			for (const auto* const key : { "profile-host", "profile-build", "build-policy" })
			{
				ANPCX_CHECK(SettingText(settings, "conan", key));
			}
			ANPCX_CHECK(SettingList(settings, "conan", "remotes"));
			ANPCX_CHECK(SettingList(settings, "conan", "profile-inputs"));
			ANPCX_CHECK(SettingArguments(settings, "conan", ReservedArguments));
			ANPCX_CHECK(SettingEnvironment(settings, "conan", ReservedVariables));
			for (const auto& [table, option] : KnownTables)
			{
				ANPCX_TRY(entries, Entries(settings, table));
				if ((table == "settings") && entries.contains("build_type"))
				{
					return Fail("anpcx.toml: the build type is set by configuration in [build], for the project and its packages");
				}
			}
			const auto attempts = settings.find("conflict-attempts");
			if ((attempts != settings.end()) && (!attempts->is_number_integer() || (attempts->template get<int>() < 1)))
			{
				return BadSetting("conan", "conflict-attempts is a number from 1");
			}
			return {};
		}

		// Checked by CheckSettings before any use.
		Environment ToolEnvironment(const PrepareRequest& request)
		{
			return SettingEnvironment(request.settings, "conan", ReservedVariables).value_or(Environment{});
		}

		// The profile for `key`: a file of the project, or a name Conan knows.
		std::string Profile(const PrepareRequest& request, const std::string& key)
		{
			if (!request.settings.contains(key))
			{
				return "default";
			}
			auto name = SettingText(request.settings, "conan", key).value_or("");
			name = name.empty() ? "default" : name;
			std::error_code error;
			const auto file = request.root / name;
			return fs::is_regular_file(file, error) ? file.string() : name;
		}

		// Adds a profile and what it includes; false when an include cannot be followed.
		bool AddProfile(const fs::path& file, std::set<fs::path>& read, std::string& text)
		{
			if (!read.insert(file).second)
			{
				return true;
			}
			const auto content = ReadFile(file);
			if (!content)
			{
				return false;
			}
			text += *content;
			text += '\0';
			for (const auto raw : SplitLines(*content))
			{
				const auto line = Trim(raw);
				if (!line.starts_with("include(") || !line.ends_with(')'))
				{
					continue;
				}
				const auto name = Trim(line.substr(8, line.size() - 9));
				std::error_code error;
				auto included = file.parent_path() / name; // an absolute name replaces the directory
				included = fs::exists(included, error) ? included : ConanHome() / "profiles" / name;
				if (!AddProfile(included, read, text))
				{
					return false;
				}
			}
			return true;
		}

		// The profile with everything it includes; empty for one that is not there, nothing when it cannot be followed.
		std::optional<std::string> ProfileText(const std::string& profile)
		{
			const auto file = ConanHome() / "profiles" / profile; // an absolute path replaces the directory
			std::error_code error;
			std::set<fs::path> read;
			std::string text;
			if (fs::exists(file, error) && !AddProfile(file, read, text))
			{
				return std::nullopt;
			}
			return text;
		}

		Result<fs::path> FindConan(const PrepareRequest& request)
		{
			const auto conan = Which("conan");
			if (!conan)
			{
				return Fail(
				    { .message =
				          "dependencies need Conan 2 (not found on PATH): https://docs.conan.io/2/installation.html",
				      .code = "tool-not-found" });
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
				ANPCX_TRY(
				    code,
				    Run({ .arguments = { conan->string(), "profile", "detect" },
				          .environment = ToolEnvironment(request),
				          .output = OutputRouting::Stderr }));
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
			for (const auto& [table, option] : KnownTables)
			{
				for (const auto& [name, value] : Entries(request.settings, table).value_or(std::map<std::string, std::string>{}))
				{
					arguments.insert(arguments.end(), { option, std::format("{}={}", name, value) });
				}
			}
			const auto remotes = request.settings.find("remotes");
			// `remotes = []` asks for none, where leaving it out asks for all.
			if ((request.network == NetworkPolicy::Offline) ||
			    ((remotes != request.settings.end()) && remotes->is_array() && remotes->empty()))
			{
				arguments.emplace_back("--no-remote");
			}
			else
			{
				for (const auto& remote : SettingList(request.settings, "conan", "remotes").value_or(std::vector<std::string>{}))
				{
					arguments.push_back("-r=" + remote);
				}
			}
		}

		void AppendOwnArguments(std::vector<std::string>& arguments, const Job& request)
		{
			const auto own =
			    SettingArguments(request.settings, "conan", ReservedArguments).value_or(std::vector<std::string>{});
			arguments.insert(arguments.end(), own.begin(), own.end());
		}

		// CMAKE_CXX_COMPILER as given, else CXX, else what the system calls its compiler.
		std::string CompilerName(const ToolchainRequest* const toolchain)
		{
			auto name = GetEnvironment("CXX");
			if (toolchain != nullptr)
			{
				for (const std::string_view definition : toolchain->definitions)
				{
					if (definition.substr(0, definition.find_first_of(":=")) == "CMAKE_CXX_COMPILER")
					{
						name = definition.substr(definition.find('=') + 1);
					}
				}
			}
			if (!name.empty())
			{
				return name;
			}
			return (CurrentHost() == HostOS::Windows) ? "cl" : "c++";
		}

		// With a GNU driver, the standard library CXXFLAGS asks for is the one to compare.
		auto MacrosOf(const fs::path& compiler)
		{
			auto macros = CompilerMacros(compiler, Language::Cxx);
			if (macros && (macros->driver == CompilerDriver::Gnu))
			{
				std::string withLibrary;
				std::vector<std::string> probe{ compiler.string(), "-dM", "-E", "-x", "c++", "-include", "cstddef" };
				std::istringstream flags{ GetEnvironment("CXXFLAGS") };
				for (std::string flag; flags >> flag;)
				{
					if (flag.starts_with("-stdlib=") || flag.starts_with("--target=") ||
					    flag.starts_with("-D_GLIBCXX_USE_CXX11_ABI=") || (flag == "-m32") || (flag == "-m64"))
					{
						probe.push_back(flag);
					}
				}
				probe.emplace_back(NullDevice);
				if (Run({ .arguments = probe, .capture = &withLibrary }) == 0)
				{
					macros->macros = std::move(withLibrary);
				}
			}
			return macros;
		}

		Result<> CheckRuntime(const Job& request, const bool isCl, const Json& settings)
		{
			const auto* const toolchain = std::get_if<ToolchainRequest>(&request.integration);
			if (!isCl || !settings.contains("compiler.runtime"))
			{
				return {};
			}
			auto runtime = std::string{ "dynamic" };
			auto debug = request.buildType == BuildType::Debug;
			if (toolchain != nullptr)
			{
				for (const std::string_view definition : toolchain->definitions)
				{
					if (definition.starts_with("CMAKE_MSVC_RUNTIME_LIBRARY=") && !definition.contains("$<"))
					{
						runtime = definition.ends_with("DLL") ? "dynamic" : "static";
						debug = definition.contains("Debug");
					}
				}
			}
			const auto* const type = debug ? "Debug" : "Release";
			if ((settings.value("compiler.runtime", "") != runtime) ||
			    (settings.value("compiler.runtime_type", std::string{ type }) != type))
			{
				return Fail("MSVC runtime differs from Conan's default profile; name a matching profile-host in [providers.conan]", ErrorKind::Failed);
			}

			return {};
		}

		// The compiler a build with no explicit profile uses must be the one Conan's default profile names, or the
		// packages are of another ABI. Nothing is compared when either cannot be told.
		Result<> CheckCompiler(const Job& request, const fs::path& conan)
		{
			const auto* const toolchain = std::get_if<ToolchainRequest>(&request.integration);
			if (request.settings.contains("profile-host") || ((toolchain != nullptr) && !toolchain->user.empty()))
			{
				return {};
			}
			const auto compiler = Which(CompilerName(toolchain));
			if (!compiler)
			{
				return {};
			}
			const auto macros = MacrosOf(*compiler);
			if (!macros)
			{
				return {};
			}
			std::vector<std::string> arguments{ conan.string(), "profile", "show", "--format=json" };
			AppendSettings(arguments, request);
			std::erase(arguments, "--no-remote");
			std::erase_if(arguments, [](const std::string& argument) { return argument.starts_with("-r="); });
			std::string output;
			ANPCX_TRY(code, Run({ .arguments = arguments, .environment = ToolEnvironment(request), .capture = &output }));
			const auto shown = Json::parse(output, nullptr, false);
			if ((code != 0) || !shown.is_object())
			{
				return {};
			}
			const auto settings = shown.value("host", Json::object()).value("settings", Json::object());
			ANPCX_CHECK(CheckRuntime(request, macros->driver == CompilerDriver::Cl, settings));
			const auto difference = CompilerDifference(
			    macros->macros, settings.value("compiler", ""), settings.value("compiler.version", ""),
			    settings.value("arch", ""), settings.value("compiler.libcxx", ""), settings.value("os", ""));
			if (difference.mismatch.empty())
			{
				if (!difference.note.empty())
				{
					std::println(stderr, "anpcx: {}: {}", compiler->string(), difference.note);
				}
				return {};
			}
			return Fail(
			    compiler->string() + " " + difference.mismatch + "; set CC and CXX to the profile's compiler, or name a profile with profile-host in [providers.conan]",
			    ErrorKind::Failed);
		}

		// Stamps include file identity and change time even if a writer restores the modification time.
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
				contents += ChangeStamp(file);
				contents += '\0';
			}
			return contents;
		}

		void Add(std::string& key, const std::string_view part)
		{
			key += part;
			key += '\0';
		}

		// The profiles and what they read; empty when a template reads what was not named.
		std::optional<std::string> ProfileInputs(const Job& request)
		{
			std::string key;
			const auto host = Profile(request, "profile-host");
			const auto build = Profile(request, "profile-build");
			Add(key, host);
			Add(key, build);
			for (const auto& name : std::set<std::string>{ host, build })
			{
				const auto profile = ProfileText(name);
				if (!profile ||
				    (!request.settings.contains("profile-inputs") && (profile->contains("{{") || profile->contains("{%"))))
				{
					return std::nullopt;
				}
				Add(key, *profile);
			}
			for (const auto& input : SettingList(request.settings, "conan", "profile-inputs").value_or(std::vector<std::string>{}))
			{
				Add(key, input);
				Add(key, input.starts_with("env:") ? GetEnvironment(input.substr(4)) : ReadFile(request.root / input).value_or(""));
			}
			return key;
		}

		// The compiler itself, not only its name: an upgrade in place must reinstall.
		std::string CompilerInputs(const Job& request)
		{
			std::string key;
			for (const auto& [variable, fallback] : { std::pair{ "CC", "cc" }, std::pair{ "CXX", "c++" } })
			{
				const auto name = GetEnvironment(variable);
				Add(key, name);
				if (const auto compiler = Which(name.empty() ? std::string{ fallback } : name))
				{
					Add(key, CompilerStamp(*compiler));
				}
			}
			Add(key, GetEnvironment("CXXFLAGS"));
			const auto* const toolchain = std::get_if<ToolchainRequest>(&request.integration);
			if (toolchain == nullptr)
			{
				return key;
			}
			for (const auto& definition : toolchain->definitions)
			{
				if (definition.starts_with("CMAKE_CXX_") || definition.starts_with("CMAKE_OSX_ARCHITECTURES") ||
				    definition.starts_with("CMAKE_MSVC_RUNTIME_LIBRARY"))
				{
					Add(key, definition);
					if (definition.substr(0, definition.find_first_of(":=")) == "CMAKE_CXX_COMPILER")
					{
						Add(key, CompilerStamp(Which(definition.substr(definition.find('=') + 1)).value_or("")));
					}
				}
			}
			return key;
		}

		// An unknown input means Conan must run, even with a matching recipe.
		std::optional<std::string> InputKey(const Job& request, const std::string& recipe, const fs::path& conan)
		{
			if ((request.recipe.extension() == ".py") || recipe.contains("[layout]"))
			{
				return std::nullopt;
			}
			const auto user = UserToolchain(request);
			const auto toolchainText = user.empty() ? std::string{} : ReadFile(user).value_or("");
			if (toolchainText.contains("include("))
			{
				return std::nullopt;
			}
			std::string key;
			const auto add = [&](const std::string_view part) {
				key += part;
				key += '\0';
			};
			add("anpcx env 10"); // bump when what an environment holds changes
			// `newest` must not be handed what `compatible` held back.
			add((request.resolution == ResolutionMode::Newest) ? "newest" : "");
			add(HostName()); // a cache directory can be shared between machines
			add(recipe);
			add(ReadFile(request.lockfile).value_or(""));
			add(ToString(request.buildType));
			add(std::to_string(std::to_underlying(request.standard)));
			const auto cmake = Which("cmake").value_or(""); // builds what has no binary
			add(conan.string());
			add(ChangeStamp(conan));
			add(cmake.string());
			add(ChangeStamp(cmake));
			const auto home = ConanHome();
			add(home.string());
			for (const auto* const file : { "global.conf", "settings.yml", "settings_user.yml", "remotes.json", "editable_packages.json" })
			{
				add(ChangeStamp(home / file));
			}
			add(request.settings.dump());
			const auto profiles = ProfileInputs(request);
			if (!profiles)
			{
				return std::nullopt;
			}
			key += *profiles;
			add(ReadTree(home / "extensions"));
			key += CompilerInputs(request);
			add(user.string());
			add(toolchainText);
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

		// A package may be edited without updating conanmanifest.txt or its modification times.
		Json PackageInputs(const Json& folders)
		{
			Json inputs = Json::object();
			for (const auto& folder : folders)
			{
				const fs::path root{ folder.get<std::string>() };
				inputs[root.string()] = ChangeStamp(root);
				std::error_code error;
				for (fs::recursive_directory_iterator it{ root, error }, end; !error && (it != end); it.increment(error))
				{
					if (it->path().filename() != "conanmanifest.txt")
					{
						inputs[it->path().string()] = ChangeStamp(it->path());
					}
				}
				if (error)
				{
					return nullptr;
				}
			}
			return inputs;
		}

		Json Stamps(const Files& dependencies, const Json& folders)
		{
			Json stamps = Json::object();
			const auto add = [&](const fs::path& file) { stamps[file.string()] = ChangeStamp(file); };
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
		Result<std::optional<Installed>> Load(const fs::path& stampFile)
		try
		{
			const auto stamp = Json::parse(ReadFile(stampFile).value_or(""), nullptr, false);
			if (!stamp.is_object() || !stamp.at("inputs").is_object())
			{
				return std::nullopt;
			}
			const auto& stamps = stamp.at("stamps");
			const auto& make = stamp.at("makeDependencies").get_ref<const std::string&>();
			const auto unchanged = [](const auto& file) {
				return file.value().template get_ref<const std::string&>() == ChangeStamp(file.key());
			};
			if (!stamps.contains(stamp.at("toolchain").get_ref<const std::string&>()) ||
			    (!make.empty() && !stamps.contains(make)) || !std::ranges::all_of(stamps.items(), unchanged))
			{
				return std::nullopt;
			}
			// A replacement changes the parent too. Check every file before accepting a reinstall.
			bool changed = false;
			for (const auto& [path, saved] : stamp.at("inputs").items())
			{
				if (ChangeStamp(path) != saved.get_ref<const std::string&>())
				{
					std::error_code error;
					const auto modified = fs::last_write_time(path, error);
					if (error || (modified > fs::last_write_time(stampFile)) || fs::is_directory(path))
					{
						changed = true;
						continue;
					}
					return Fail("Conan package file changed outside Conan: " + path + "; restore the package or use --refresh", ErrorKind::Failed);
				}
			}
			if (changed)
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
			const auto policy = SettingText(request.settings, "conan", "build-policy").value_or("");
			return policy.empty() ? "missing" : policy;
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

		// What Conan's graph says does not agree, if anything.
		Result<std::optional<Conflict>> FindConflict(const Job& request, const fs::path& conan, const bool usesLockfile)
		{
			std::vector<std::string> arguments{ conan.string(),          "graph",         "info",
				                                request.recipe.string(), "--format=json", "-vquiet" };
			AppendSettings(arguments, request);
			if (usesLockfile)
			{
				AppendLockfile(arguments, request, request.lockPolicy == LockPolicy::Update);
			}
			std::string graph;
			ANPCX_TRY(diagnosis, Run({ .arguments = arguments, .environment = ToolEnvironment(request), .capture = &graph }));
			static_cast<void>(diagnosis); // the output says more than the exit code
			return ParseConflict(graph);
		}

		// Runs `attempt`, which calls Conan and says how it ended, until the requirements have no conflict. anpcx picks
		// no version: it changes how automatic ones are asked for and lets Conan resolve again. A project's own
		// conanfile is never rewritten.
		template <typename Attempt>
		Result<>
		ResolveConflicts(const Job& request, const fs::path& conan, const bool usesLockfile, const std::string_view what, const Attempt& attempt)
		{
			const auto maxAttempts = request.settings.is_object() ?
			    request.settings.value("conflict-attempts", DefaultConflictAttempts) :
			    DefaultConflictAttempts;
			std::set<std::string> asked;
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
				if (relaxation.packages.size() < 2)
				{
					break;
				}
				if (attempts >= maxAttempts)
				{
					return Fail(
					    std::format("no solution after {} attempts; there may be one: raise conflict-attempts in [providers.conan]", attempts),
					    ErrorKind::Failed);
				}
				ANPCX_TRY(conflict, FindConflict(request, conan, usesLockfile));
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
				if (!asked.insert(RecipeText(relaxation.packages)).second)
				{
					break; // the same requirements would get the same answer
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

		// Whether the recipe names a generator itself; "CMakeDeps" does not name "MakeDeps".
		bool Names(const std::string_view recipe, const std::string_view generator)
		{
			for (auto at = recipe.find(generator); at != std::string_view::npos; at = recipe.find(generator, at + 1))
			{
				if ((at == 0) || (std::isalnum(static_cast<unsigned char>(recipe[at - 1])) == 0))
				{
					return true;
				}
			}
			return false;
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
				if (!Names(recipe, generator))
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
			AppendOwnArguments(arguments, request);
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
			ANPCX_CHECK(CheckCompiler(request, conan));
			ANPCX_CHECK(ResolveConflicts(request, conan, true, "conan install", [&](const bool isRetry) {
				auto arguments = InstallArguments(request, recipe, conan);
				// What clashed may still be in the lockfile; keeping it would break a later --locked.
				if (isRetry && (request.lockPolicy == LockPolicy::Update) && fs::exists(request.lockfile))
				{
					arguments.emplace_back("--lockfile-clean");
				}
				output.clear();
				return Run({ .arguments = arguments, .environment = ToolEnvironment(request), .capture = &output });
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
				dependencies.toolchain = FindGenerated(request.output, ToolchainName);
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
				                    { "inputs", PackageInputs(folders) },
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

		// How long a replaced environment stays, for what may still be building from it.
		std::chrono::hours Retention()
		{
			constexpr auto DefaultDays = 7;
			const auto text = GetEnvironment("ANPCX_ENV_RETENTION_DAYS");
			auto days = DefaultDays;
			if (const auto [end, error] = std::from_chars(text.data(), std::to_address(text.end()), days);
			    (error != std::errc{}) || (end != std::to_address(text.end())) || (days < 0))
			{
				days = DefaultDays;
			}
			return std::chrono::days{ days };
		}

		std::vector<fs::path> RecordedToolchains(const fs::path& root)
		{
			std::vector<fs::path> toolchains;
			std::error_code error;
			for (fs::directory_iterator it{ root, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->path().extension() != ".json")
				{
					continue;
				}
				const auto record = Json::parse(ReadFile(it->path()).value_or(""), nullptr, false);
				if (record.is_object() && record.contains("toolchain") && record["toolchain"].is_string())
				{
					toolchains.emplace_back(record["toolchain"].get<std::string>());
				}
			}
			return toolchains;
		}

		bool Contains(const fs::path& directory, const fs::path& file)
		{
			return std::ranges::mismatch(directory, file).in1 == directory.end();
		}

		// Removes environments no record names once they have been replaced for long enough. An interrupted removal
		// leaves the marker, so the next one finishes it.
		void CollectEnvironments(const fs::path& root)
		{
			std::error_code error;
			std::vector<fs::path> directories;
			for (fs::directory_iterator it{ root / "generators", error }, end; !error && (it != end); it.increment(error))
			{
				if (it->is_directory(error))
				{
					directories.push_back(it->path());
				}
			}
			// Listed before the records are read: a finished install has its record before it loses its marker.
			std::erase_if(directories, [&](const fs::path& directory) {
				if (!fs::exists(Unfinished(directory), error))
				{
					return false;
				}
				const auto name = directory.filename().string();
				return !FileLock::Acquire(root / (name.substr(0, name.find('-')) + ".lock"), FileLock::Mode::TryExclusive);
			});
			const auto toolchains = RecordedToolchains(root);
			for (const auto& directory : directories)
			{
				auto superseded = directory;
				superseded += ".superseded";
				if (std::ranges::any_of(toolchains, [&](const fs::path& file) { return Contains(directory, file); }))
				{
					fs::remove(superseded, error);
					continue;
				}
				if (!fs::exists(superseded, error) && !WriteFile(superseded, ""))
				{
					continue;
				}
				const auto since = fs::last_write_time(superseded, error);
				if (!error && (fs::file_time_type::clock::now() - since >= Retention()))
				{
					fs::remove_all(directory, error);
					if (!error)
					{
						fs::remove(Unfinished(directory), error);
						fs::remove(superseded, error);
					}
				}
			}
		}

		Result<Files> InstallShared(const Job& request, const std::string& recipe, const fs::path& conan, const std::string& key)
		{
			const auto root = CacheRoot() / "envs";
			std::error_code error;
			fs::create_directories(root, error);
			if (error)
			{
				return Fail("cannot create " + root.string() + ": " + error.message());
			}
			const auto stamp = root / (key + ".json");
			ANPCX_TRY(lock, FileLock::Acquire(root / (key + ".lock")));
			static_cast<void>(lock); // held to the end of the scope
			if (request.reuse == ReusePolicy::Reuse)
			{
				ANPCX_TRY(existing, Load(stamp));
				if (existing)
				{
					return Publish(request, *existing);
				}
			}
			auto shared = request;
			// Never rewrite an environment in place: another project's build may be reading it.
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
			auto superseded = shared.output; // a freed name starts over
			superseded += ".superseded";
			fs::remove(superseded, error);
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
			if (const auto updated = InputKey(request, recipe, conan); updated && (*updated != key))
			{
				ANPCX_CHECK(WriteFile(root / (*updated + ".json"), ReadFile(stamp).value_or("")));
			}
			CollectEnvironments(root);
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
			// No build system that takes nothing is given a provider.
			case IntegrationKind::None: break;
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
				AppendOwnArguments(arguments, request);
				output.clear();
				return Run({ .arguments = arguments, .environment = ToolEnvironment(request), .capture = &output });
			}));
			return ParseConanGraph(output);
		}

		// The conanfile to install, written here for declared requirements; empty with nothing to install.
		Result<Job> MakeJob(const PrepareRequest& request)
		{
			ANPCX_CHECK(CheckSettings(request.settings));
			ANPCX_CHECK(CheckResolution(request));
			Job job{ request, {} };
			// From here on there is one toolchain to include, whoever named it.
			if (auto* const toolchain = std::get_if<ToolchainRequest>(&job.integration))
			{
				ANPCX_CHECK(RejectPresetToolchain(*toolchain, ToolchainName, "conanfile needs Conan's"));
				toolchain->user = IncludedToolchain(*toolchain, ToolchainName);
			}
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
			if (const auto key = InputKey(request, recipe, conan))
			{
				ANPCX_TRY(files, InstallShared(request, recipe, conan, *key));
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
		AppendOwnArguments(arguments, request);
		ANPCX_TRY(conanCache, FileLock::Acquire(ConanLock()));
		static_cast<void>(conanCache); // held to the end of the scope
		return ResolveConflicts(request, conan, isKeepingPins, "conan lock create", [&](const bool isRetry) {
			auto attempt = arguments;
			if (isRetry && isKeepingPins && fs::exists(request.lockfile))
			{
				attempt.emplace_back("--lockfile-clean");
			}
			return Run({ .arguments = attempt, .environment = ToolEnvironment(request), .output = OutputRouting::Stderr });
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
		if (const auto key = InputKey(job, checked.recipe, checked.conan); (job.reuse == ReusePolicy::Reuse) && key)
		{
			const auto stamp = CacheRoot() / "envs" / (*key + ".json");
			ANPCX_TRY(existing, Load(stamp));
			if (auto known = existing ? LoadGraph(stamp) : std::nullopt)
			{
				return known;
			}
		}
		ANPCX_TRY(graph, QueryGraph(job, checked.conan));
		return std::optional{ std::move(graph) };
	}

	Result<int> ConanProvider::Tool(const ProviderSettings& settings, const std::span<const std::string> arguments)
	{
		const auto conan = Which("conan");
		if (!conan)
		{
			return Fail({ .message = "Conan 2 is not found on PATH", .code = "tool-not-found" });
		}
		ANPCX_TRY(environment, SettingEnvironment(settings, "conan", ReservedVariables));
		std::error_code error;
		fs::create_directories(ConanHome(), error); // for the lock; a failure shows there
		ANPCX_TRY(lock, FileLock::Acquire(ConanLock()));
		static_cast<void>(lock); // held to the end of the scope
		// The arguments can hold a password, so they are never printed. Conan prompts on its own stdin.
		std::vector<std::string> command{ conan->string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		return Run({ .arguments = command, .environment = environment });
	}

	bool ConanProvider::IsAvailable()
	{
		return Which("conan").has_value();
	}
}
