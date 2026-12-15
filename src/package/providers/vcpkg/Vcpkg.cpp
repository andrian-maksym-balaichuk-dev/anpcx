#include <package/providers/vcpkg/Vcpkg.h>

#include <core/Hash.h>
#include <core/Text.h>
#include <package/Settings.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>
#include <toolchain/Compiler.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <set>
#include <utility>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;
		using Arguments = std::vector<std::string>;

		constexpr std::string_view ToolchainName{ "vcpkg.cmake" };
		constexpr std::string_view TripletVariable{ "VCPKG_TARGET_TRIPLET" };
		// What goes into the vcpkg.json anpcx writes; a project's own vcpkg.json says these itself.
		constexpr std::array ManifestSettings{ std::string_view{ "ports" }, std::string_view{ "overrides" },
			                                   std::string_view{ "registries" }, std::string_view{ "default-registry" } };
		constexpr std::array ReservedArguments{ std::string_view{ "--triplet" },
			                                    std::string_view{ "--host-triplet" },
			                                    std::string_view{ "--vcpkg-root" },
			                                    std::string_view{ "--x-manifest-root" },
			                                    std::string_view{ "--x-install-root" },
			                                    std::string_view{ "--no-downloads" },
			                                    std::string_view{ "--only-binarycaching" },
			                                    std::string_view{ "--binarysource" },
			                                    std::string_view{ "--x-asset-sources" },
			                                    std::string_view{ "--dry-run" },
			                                    std::string_view{ "--overlay-ports" },
			                                    std::string_view{ "--overlay-triplets" } };
		constexpr std::array ReservedVariables{ std::string_view{ "VCPKG_ROOT" }, std::string_view{ "GIT_ALLOW_PROTOCOL" },
			                                    std::string_view{ "X_VCPKG_ASSET_SOURCES" } };
		constexpr std::string_view OfflineMarker{ "ANPCX_VCPKG_OFFLINE" };

		// vcpkg as it is used for one request.
		struct Setup
		{
			fs::path root;
			fs::path program;
			std::string triplet;
			std::string hostTriplet;
			std::optional<std::string> overlayStamp;
			Arguments overlays;  // --overlay-ports=... and --overlay-triplets=...
			Arguments arguments; // the user's own
			Environment environment;
		};

		// A setting that names a triplet, and so a directory of the installation.
		Result<std::string> Triplet(const ProviderSettings& settings, const std::string& key)
		{
			ANPCX_TRY(triplet, SettingText(settings, "vcpkg", key));
			if (!triplet.empty() && !IsValidName(triplet))
			{
				return BadSetting("vcpkg", key + " is not a triplet");
			}
			return triplet;
		}

		// Overlay directories, relative to the project.
		Result<std::vector<fs::path>> Overlays(const PrepareRequest& request, const std::string& key)
		{
			ANPCX_TRY(directories, SettingList(request.settings, "vcpkg", key));
			std::vector<fs::path> found;
			found.reserve(directories.size());
			for (const auto& directory : directories) { found.push_back(request.root / directory); }
			return found;
		}

		std::string DefaultTriplet()
		{
			constexpr std::array Systems{ std::pair{ HostOS::Linux, "linux" }, std::pair{ HostOS::MacOS, "osx" },
				                          std::pair{ HostOS::Windows, "windows" } };
			constexpr std::array Processors{ std::pair{ Architecture::X86, "x86" }, std::pair{ Architecture::X64, "x64" },
				                             std::pair{ Architecture::Arm32, "arm" }, std::pair{ Architecture::Arm64, "arm64" },
				                             std::pair{ Architecture::RiscV64, "riscv64" } };
			const auto* const system = std::ranges::find(Systems, CurrentHost(), &std::pair<HostOS, const char*>::first);
			const auto* const processor =
			    std::ranges::find(Processors, CurrentArchitecture(), &std::pair<Architecture, const char*>::first);
			return (processor == Processors.end()) ? std::string{} : std::string{ processor->second } + "-" + system->second;
		}

		// Only what anpcx reads itself is checked here; vcpkg judges the rest of what goes into its manifest.
		Result<> CheckPorts(const ProviderSettings& ports, const std::vector<Requirement>& packages)
		{
			if (!ports.is_object())
			{
				return BadSetting("vcpkg", "ports is a table of ports");
			}
			for (const auto& [name, port] : ports.items())
			{
				if (!std::ranges::contains(packages, name, &Requirement::name))
				{
					return BadSetting("vcpkg", "ports." + name + " is not in [dependencies]");
				}
				if (!port.is_object() || (port.contains("host") && !port.at("host").is_boolean()))
				{
					return BadSetting("vcpkg", "ports." + name + " is a table, and its host is true or false");
				}
				const auto isText = [](const Json& item) { return item.is_string(); };
				for (const auto* const list : { "modules", "targets" })
				{
					if (port.contains(list) && (!port.at(list).is_array() || port.at(list).empty() || !std::ranges::all_of(port.at(list), isText)))
					{
						return BadSetting("vcpkg", "ports." + name + "." + list + " is a list of names");
					}
				}
			}
			return {};
		}

		Result<> CheckSettings(const PrepareRequest& request)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			ANPCX_CHECK(CheckKeys(request.settings, "vcpkg", VcpkgProvider::Descriptor().settings));
			for (const auto& [key, value] : request.settings.items())
			{
				if ((declared == nullptr) && (std::ranges::contains(ManifestSettings, key) || (key == "env")))
				{
					return BadSetting("vcpkg", key + " is for anpcx.toml dependencies; this project's vcpkg.json and preset say it");
				}
				if (((key == "overrides") && !value.is_array()) || ((key == "default-registry") && !value.is_object()))
				{
					return BadSetting("vcpkg", key + " is not what vcpkg.json takes");
				}
			}
			if ((declared != nullptr) && request.settings.contains("ports"))
			{
				ANPCX_CHECK(CheckPorts(request.settings.at("ports"), declared->packages));
			}
			ANPCX_CHECK(SettingArguments(request.settings, "vcpkg", ReservedArguments));
			ANPCX_CHECK(SettingEnvironment(request.settings, "vcpkg", ReservedVariables));
			return {};
		}

		// The last -DVCPKG_TARGET_TRIPLET, which CMake obeys before anything else.
		std::string DefinedTriplet(const IntegrationRequest& integration)
		{
			std::string triplet;
			if (const auto* const toolchain = std::get_if<ToolchainRequest>(&integration))
			{
				for (const std::string_view definition : toolchain->definitions)
				{
					const auto equals = definition.find('=');
					if ((equals != std::string_view::npos) && (definition.substr(0, definition.find_first_of(":=")) == TripletVariable))
					{
						triplet = definition.substr(equals + 1);
					}
				}
			}
			return triplet;
		}

		// An explicit list declares every input outside the overlays, like Conan profile-inputs.
		std::optional<std::string> OverlayStamp(const PrepareRequest& request, const Arguments& overlays, const Arguments& inputs)
		{
			std::string stamp;
			std::set<fs::path> paths;
			for (const auto& option : overlays)
			{
				const fs::path directory{ option.substr(option.find('=') + 1) };
				std::error_code error;
				if (!fs::is_directory(directory, error))
				{
					return std::nullopt;
				}
				stamp += option + '\0';
				for (fs::recursive_directory_iterator it{ directory, error }, end; !error && (it != end); it.increment(error))
				{
					if (it->is_symlink(error))
					{
						return std::nullopt;
					}
					paths.insert(it->path());
				}
				if (error)
				{
					return std::nullopt;
				}
			}
			for (const auto& input : inputs)
			{
				if (input.starts_with("env:"))
				{
					stamp += input + '\0' + GetEnvironment(input.substr(4)) + '\0';
					continue;
				}
				const auto path = request.root / input;
				if (!fs::is_regular_file(path))
				{
					return std::nullopt;
				}
				paths.insert(path);
			}
			for (const auto& path : paths) { stamp += path.string() + '\0' + ChangeStamp(path) + '\0'; }
			return stamp;
		}

		Result<Setup> FindTool(const PrepareRequest& request)
		{
			ANPCX_CHECK(CheckSettings(request));
			ANPCX_CHECK(CheckResolution(request));
			const auto toolchain = FindVcpkgToolchain();
			if (!toolchain)
			{
				return Fail("dependencies need vcpkg: set VCPKG_ROOT or put vcpkg on PATH, or pass --provider none");
			}
			Setup tool{ .root = toolchain->parent_path().parent_path().parent_path() };
			const auto program = Which((tool.root / "vcpkg").string());
			if (!program)
			{
				return Fail("there is no vcpkg program in " + tool.root.string() + "; run its bootstrap-vcpkg script");
			}
			tool.program = *program;
			ANPCX_TRY(triplet, Triplet(request.settings, "triplet"));
			ANPCX_TRY(hostTriplet, Triplet(request.settings, "host-triplet"));
			for (const auto& candidate :
			     { DefinedTriplet(request.integration), triplet, GetEnvironment("VCPKG_DEFAULT_TRIPLET"), DefaultTriplet() })
			{
				tool.triplet = tool.triplet.empty() ? candidate : tool.triplet;
			}
			if (!IsValidName(tool.triplet))
			{
				return Fail("no vcpkg triplet is known for this machine; set triplet in [providers.vcpkg] of anpcx.toml");
			}
			tool.hostTriplet = hostTriplet;
			for (const auto* const key : { "overlay-ports", "overlay-triplets" })
			{
				ANPCX_TRY(directories, Overlays(request, key));
				for (const auto& directory : directories)
				{
					tool.overlays.push_back("--" + std::string{ key } + "=" + directory.string());
				}
			}
			ANPCX_TRY(arguments, SettingArguments(request.settings, "vcpkg", ReservedArguments));
			tool.arguments = std::move(arguments);
			if (request.settings.contains("overlay-inputs"))
			{
				ANPCX_TRY(inputs, SettingList(request.settings, "vcpkg", "overlay-inputs"));
				tool.overlayStamp = OverlayStamp(request, tool.overlays, inputs);
			}
			ANPCX_TRY(environment, SettingEnvironment(request.settings, "vcpkg", ReservedVariables));
			tool.environment = std::move(environment);
			return tool;
		}

		Arguments InstallArguments(const Setup& tool, const fs::path& manifest, const fs::path& installed, const NetworkPolicy network)
		{
			Arguments arguments{ tool.program.string(),
				                 "install",
				                 "--vcpkg-root=" + tool.root.string(),
				                 "--x-manifest-root=" + manifest.string(),
				                 "--x-install-root=" + installed.string(),
				                 "--triplet=" + tool.triplet };
			if (!tool.hostTriplet.empty())
			{
				arguments.push_back("--host-triplet=" + tool.hostTriplet);
			}
			arguments.insert(arguments.end(), tool.overlays.begin(), tool.overlays.end());
			arguments.insert(arguments.end(), tool.arguments.begin(), tool.arguments.end());
			if (network == NetworkPolicy::Offline)
			{
				// Only the local cache: the configured ones may be servers.
				arguments.insert(arguments.end(), { "--no-downloads", "--only-binarycaching", "--binarysource=clear;default,read" });
			}
			return arguments;
		}

		Result<>
		Execute(const Setup& tool, const Arguments& arguments, const std::string_view what, const NetworkPolicy network, std::string* const capture = nullptr)
		{
			auto environment = tool.environment;
			if (network == NetworkPolicy::Offline)
			{
				// A recipe or a git registry must not reach a server either.
				environment["X_VCPKG_ASSET_SOURCES"] = "clear;x-block-origin";
				environment["GIT_ALLOW_PROTOCOL"] = "file";
			}
			ANPCX_TRY(code, Run({ .arguments = arguments, .environment = environment, .capture = capture, .output = OutputRouting::Stderr }));
			if (code != 0)
			{
				return Fail("vcpkg " + std::string{ what } + " failed (see its output above)", ErrorKind::Failed);
			}
			return {};
		}

		Result<> Install(const Setup& tool, const fs::path& manifest, const fs::path& installed, const NetworkPolicy network)
		{
			auto arguments = InstallArguments(tool, manifest, installed, network);
			arguments.emplace_back("--no-print-usage");
			return Execute(tool, arguments, "install", network);
		}

		// What anpcx.lock holds for vcpkg. A baseline fixes the version of every port, direct or not.
		struct Pins
		{
			std::string baseline;
			std::map<std::string, std::string> dependencies; // as anpcx.toml had them
			Json settings = Json::object();                  // what else of [providers.vcpkg] decides versions
		};

		Json Resolving(const ProviderSettings& settings)
		{
			auto found = Json::object();
			for (const auto key : ManifestSettings)
			{
				if (settings.contains(key))
				{
					found[std::string{ key }] = settings.at(key);
				}
			}
			return found;
		}

		std::map<std::string, std::string> Declared(const std::vector<Requirement>& packages)
		{
			std::map<std::string, std::string> declared;
			for (const auto& [name, version] : packages) { declared[name] = version; }
			return declared;
		}

		// Empty without a lockfile.
		Result<std::optional<Pins>> ReadPins(const fs::path& lockfile)
		try
		{
			const auto text = ReadFile(lockfile);
			if (!text)
			{
				return std::optional<Pins>{};
			}
			const auto lock = Json::parse(*text, nullptr, false);
			if (!lock.is_object() || (lock.value("provider", "") != "vcpkg"))
			{
				return Fail(lockfile.string() + " was not written for vcpkg; `anpcx update` writes a new one");
			}
			return std::optional{ Pins{ .baseline = lock.at("baseline"),
				                        .dependencies = lock.at("dependencies"),
				                        .settings = lock.value("settings", Json::object()) } };
		}
		catch (const Json::exception&)
		{
			return Fail(lockfile.string() + " is damaged; `anpcx update` writes a new one");
		}

		Result<> WritePins(const fs::path& lockfile, const Pins& pins)
		{
			Json lock{ { "provider", "vcpkg" }, { "baseline", pins.baseline }, { "dependencies", pins.dependencies } };
			if (!pins.settings.empty())
			{
				lock["settings"] = pins.settings;
			}
			return WriteFile(lockfile, lock.dump(2) + "\n");
		}

		// The vcpkg.json for declared requirements. A default registry of the user's replaces the built-in baseline.
		Result<std::string>
		ManifestText(const std::vector<Requirement>& packages, const std::string& baseline, const ProviderSettings& settings)
		{
			const auto ports = settings.value("ports", Json::object());
			auto dependencies = Json::array();
			auto overrides = settings.value("overrides", Json::array());
			for (const auto& package : packages)
			{
				ANPCX_TRY(version, ParseVcpkgVersion(package));
				auto dependency = ports.value(package.name, Json::object());
				dependency["name"] = package.name;
				// anpcx's own: what the port is linked by.
				dependency.erase("modules");
				dependency.erase("targets");
				if (version.isMinimum)
				{
					dependency["version>="] = version.value;
				}
				else if (!version.value.empty())
				{
					overrides.push_back({ { "name", package.name }, { "version", version.value } });
				}
				dependencies.push_back(std::move(dependency));
			}
			Json manifest{ { "dependencies", dependencies }, { "overrides", overrides } };
			auto configuration = Json::object();
			for (const auto* const key : { "registries", "default-registry" })
			{
				if (settings.contains(key))
				{
					configuration[key] = settings.at(key);
				}
			}
			if (!configuration.empty())
			{
				manifest["vcpkg-configuration"] = std::move(configuration);
			}
			if (!baseline.empty() && !settings.contains("default-registry"))
			{
				manifest["builtin-baseline"] = baseline;
			}
			return manifest.dump(2) + "\n";
		}

		// vcpkg's own answer to which baseline its copy of the registry is at.
		Result<std::string> CurrentBaseline(const Setup& tool, const fs::path& directory)
		{
			const auto manifest = directory / "vcpkg.json";
			ANPCX_CHECK(WriteFile(manifest, "{}\n"));
			ANPCX_CHECK(Execute(
			    tool,
			    { tool.program.string(), "x-update-baseline", "--add-initial-baseline",
			      "--vcpkg-root=" + tool.root.string(), "--x-manifest-root=" + directory.string() },
			    "x-update-baseline", NetworkPolicy::Online));
			const auto updated = Json::parse(ReadFile(manifest).value_or(""), nullptr, false);
			auto baseline = updated.is_object() ? updated.value("builtin-baseline", "") : std::string{};
			if (baseline.empty())
			{
				return Fail("vcpkg gave no baseline for " + tool.root.string());
			}
			return baseline;
		}

		// The baseline a new resolution starts from: the default registry's own, or vcpkg's current one.
		Result<std::string> NewBaseline(const PrepareRequest& request, const Setup& tool, const fs::path& directory)
		{
			const auto registry = request.settings.value("default-registry", Json::object());
			if (registry.empty())
			{
				return CurrentBaseline(tool, directory);
			}
			const auto baseline = registry.value("baseline", Json(""));
			if (!baseline.is_string() || baseline.template get<std::string>().empty())
			{
				return BadSetting("vcpkg", "default-registry needs its baseline");
			}
			return baseline.template get<std::string>();
		}

		// The baseline to install from: the locked one, or the current one when nothing is locked yet.
		Result<Pins> ResolvePins(const PrepareRequest& request, const Setup& tool, const fs::path& directory)
		{
			const auto declared = Declared(std::get<DeclaredRequirements>(request.source).packages);
			ANPCX_TRY(locked, ReadPins(request.lockfile));
			if (request.lockPolicy == LockPolicy::Locked)
			{
				if (!locked)
				{
					return Fail("--locked needs " + request.lockfile.string() + "; create it with `anpcx lock`");
				}
				if ((locked->dependencies != declared) || (locked->settings != Resolving(request.settings)))
				{
					return Fail(
					    "the dependencies changed since " + request.lockfile.string() + " was written; run `anpcx lock`, or leave out --locked",
					    ErrorKind::Failed);
				}
			}
			if (locked)
			{
				// The default registry's baseline is written in anpcx.toml, so that is the pin.
				const auto baseline = request.settings.contains("default-registry") ?
				    NewBaseline(request, tool, directory) :
				    Result<std::string>{ locked->baseline };
				ANPCX_TRY(pinned, baseline);
				return Pins{ .baseline = pinned, .dependencies = declared, .settings = Resolving(request.settings) };
			}
			if (request.network == NetworkPolicy::Offline)
			{
				return Fail("--offline needs " + request.lockfile.string() + "; create it with `anpcx lock`");
			}
			ANPCX_TRY(baseline, NewBaseline(request, tool, directory / "baseline"));
			return Pins{ .baseline = baseline, .dependencies = declared, .settings = Resolving(request.settings) };
		}

		// Stamps of every file below `path`.
		std::string StampTree(const fs::path& path)
		{
			std::set<fs::path> files;
			std::error_code error;
			for (fs::recursive_directory_iterator it{ path, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->is_regular_file(error))
				{
					files.insert(it->path());
				}
			}
			std::string stamps;
			for (const auto& file : files) { stamps += FileStamp(file) + '\0'; }
			return stamps;
		}

		// Do not guess which installation a Visual Studio auto-detection would select.
		bool IsVisualStudioPinned()
		{
			return !GetEnvironment("VCPKG_VISUAL_STUDIO_PATH").empty() && !GetEnvironment("VCToolsInstallDir").empty() &&
			    !GetEnvironment("WindowsSDKVersion").empty() && !GetEnvironment("WindowsSdkDir").empty();
		}

		// Whether InputKey sees everything that can change what vcpkg installs.
		bool IsTracked(const Setup& tool)
		{
			return ((CurrentHost() != HostOS::Windows) || IsVisualStudioPinned()) && (tool.overlays.empty() || tool.overlayStamp) &&
			    tool.arguments.empty() && !tool.environment.contains("VCPKG_OVERLAY_PORTS") &&
			    !tool.environment.contains("VCPKG_OVERLAY_TRIPLETS") && GetEnvironment("VCPKG_OVERLAY_PORTS").empty() &&
			    GetEnvironment("VCPKG_OVERLAY_TRIPLETS").empty();
		}

		// Every input of an installation. The ports themselves are fixed by the manifest's baseline.
		std::string InputKey(const Setup& tool, const std::string& manifest)
		{
			std::string key;
			const auto add = [&](const std::string_view part) {
				key += part;
				key += '\0';
			};
			add("anpcx vcpkg 2"); // bump when what a record holds changes
			add(HostName());
			add(manifest);
			add(tool.root.string());
			add(FileStamp(tool.program));
			add(tool.triplet);
			add(tool.hostTriplet);
			if (tool.overlayStamp)
			{
				add(*tool.overlayStamp);
			}
			if (CurrentHost() == HostOS::Windows)
			{
				for (const auto* const name : { "VSINSTALLDIR", "VCToolsInstallDir", "VCToolsVersion", "WindowsSdkDir",
				                                "WindowsSDKVersion", "VSCMD_ARG_TGT_ARCH", "VSCMD_ARG_HOST_ARCH" })
				{
					add(GetEnvironment(name));
				}
				for (const auto* const name : { "cl", "link", "rc", "msbuild" })
				{
					add(CompilerStamp(Which(name).value_or("")));
				}
			}
			for (const auto& [name, value] : tool.environment)
			{
				add(name);
				add(value);
			}
			add(StampTree(tool.root / "triplets"));
			add(StampTree(tool.root / "scripts"));
			// The CMake that builds the ports is part of their identity: one on PATH, or one vcpkg downloaded.
			add(FileStamp(Which("cmake").value_or("")));
			std::set<fs::path> downloaded;
			std::error_code error;
			for (fs::directory_iterator it{ tool.root / "downloads/tools", error }, end; !error && (it != end); it.increment(error))
			{
				downloaded.insert(it->path().filename());
			}
			for (const auto& name : downloaded) { add(name.string()); }
			for (const auto& [variable, fallback] : { std::pair{ "CC", "cc" }, std::pair{ "CXX", "c++" } })
			{
				const auto name = GetEnvironment(variable);
				add(name);
				if (const auto compiler = Which(name.empty() ? std::string{ fallback } : name))
				{
					add(CompilerStamp(*compiler));
				}
			}
			add(SelectedToolchain());
			for (const auto* const prefix : { "VCPKG_", "X_VCPKG_" })
			{
				for (const auto& [name, value] : EnvironmentWithPrefix(prefix))
				{
					add(name);
					add(value);
				}
			}
			return Sha256(key);
		}

		// Words of pkg-config's output, which escapes spaces the way a shell would read them.
		Arguments Words(const std::string_view text)
		{
			Arguments words;
			std::string word;
			auto quote = '\0';
			for (std::size_t i{ 0 }; i < text.size(); ++i)
			{
				const auto c = text[i];
				if ((c == '\\') && (i + 1 < text.size()) && (quote != '\''))
				{
					word += text[++i];
				}
				else if (quote != '\0')
				{
					if (c == quote)
					{
						quote = '\0';
					}
					else
					{
						word += c;
					}
				}
				else if ((c == '"') || (c == '\''))
				{
					quote = c;
				}
				else if ((c == ' ') || (c == '\n') || (c == '\r') || (c == '\t'))
				{
					if (!word.empty())
					{
						words.push_back(std::exchange(word, {}));
					}
				}
				else
				{
					word += c;
				}
			}
			if (!word.empty())
			{
				words.push_back(std::move(word));
			}
			return words;
		}

		// The debug libraries of an installation have their own directory.
		fs::path Libraries(const fs::path& installed, const std::string& triplet, const BuildType type)
		{
			return (type == BuildType::Debug) ? installed / triplet / "debug/lib" : installed / triplet / "lib";
		}

		// What a port says it installed: the names of its pkg-config modules, and whether it has libraries.
		struct Port
		{
			Arguments modules;
			bool hasLibraries{ false };
		};

		Port ReadPort(const fs::path& installed, const std::string& triplet, const std::string& name)
		{
			Port port;
			std::error_code error;
			const auto suffix = "_" + triplet + ".list";
			for (fs::directory_iterator it{ installed / "vcpkg/info", error }, end; !error && (it != end); it.increment(error))
			{
				const auto file = it->path().filename().string();
				if (!file.starts_with(name + "_") || !file.ends_with(suffix))
				{
					continue;
				}
				const auto list = ReadFile(it->path()).value_or("");
				for (const auto raw : SplitLines(list))
				{
					const fs::path path{ Trim(raw) };
					const auto extension = path.extension();
					if (extension == ".pc")
					{
						if (path.generic_string().find("/debug/") == std::string::npos)
						{
							port.modules.push_back(path.stem().string());
						}
					}
					else
					{
						port.hasLibraries = port.hasLibraries || (extension == ".a") || (extension == ".so") ||
						    (extension == ".dylib") || (extension == ".lib");
					}
				}
			}
			return port;
		}

		// What a plain compiler command needs, as the ports' own pkg-config files say it.
		Result<CompilerFlags> ReadFlags(const PrepareRequest& request, const Setup& tool, const fs::path& installed)
		{
			const auto settings = request.settings.value("ports", Json::object());
			Arguments modules;
			for (const auto& package : std::get<DeclaredRequirements>(request.source).packages)
			{
				const auto setting = settings.value(package.name, Json::object());
				if (setting.value("host", false))
				{
					continue;
				}
				auto port = ReadPort(installed, tool.triplet, package.name);
				if (setting.contains("modules"))
				{
					port.modules = setting.at("modules").get<Arguments>();
				}
				else if (port.modules.empty() && port.hasLibraries)
				{
					return Fail(
					    "vcpkg's " + package.name + " has no pkg-config file to link it by; name one in [providers.vcpkg] ports." +
					        package.name + ".modules, or use a CMake project",
					    ErrorKind::NotImplemented);
				}
				modules.insert(modules.end(), port.modules.begin(), port.modules.end());
			}
			// Headers, which is all that a header-only port has.
			CompilerFlags flags{ .compile = { "-isystem", (installed / tool.triplet / "include").string() } };
			if (modules.empty())
			{
				return flags;
			}
			auto program = Which("pkg-config");
			program = program ? program : Which("pkgconf");
			if (!program)
			{
				return Fail({ .message = "vcpkg's libraries are linked through pkg-config, which is not on PATH", .code = "tool-not-found" });
			}
			const auto libraries = Libraries(installed, tool.triplet, request.buildType);
			const Environment environment{ { "PKG_CONFIG_LIBDIR",
				                             (libraries / "pkgconfig").string() + ((CurrentHost() == HostOS::Windows) ? ";" : ":") +
				                                 (installed / tool.triplet / "share/pkgconfig").string() },
				                           { "PKG_CONFIG_PATH", "" } };
			for (const auto* const wanted : { "--cflags", "--libs" })
			{
				Arguments command{ program->string(), "--static", wanted };
				command.insert(command.end(), modules.begin(), modules.end());
				std::string output;
				ANPCX_TRY(code, Run({ .arguments = command, .environment = environment, .capture = &output }));
				if (code != 0)
				{
					return Fail("pkg-config could not resolve vcpkg's libraries (see its output above)", ErrorKind::Failed);
				}
				auto& target = (std::string_view{ wanted } == "--cflags") ? flags.compile : flags.link;
				for (auto& word : Words(output)) { target.push_back(std::move(word)); }
			}
			if (std::ranges::any_of(flags.link, [](const std::string& word) { return word.starts_with("-L"); }))
			{
				flags.link.push_back("-Wl,-rpath," + libraries.string()); // for shared triplets
			}
			return flags;
		}

		// Meson finds a dependency by its pkg-config name, which a port of headers only does not have.
		Result<> WriteHeaderModules(const PrepareRequest& request, const Setup& tool, const fs::path& installed, const fs::path& modules)
		{
			std::error_code error;
			fs::remove_all(modules, error); // anpcx's own, and a port may have left
			const auto settings = request.settings.value("ports", Json::object());
			const auto status = ReadFile(installed / "vcpkg/status").value_or("");
			const auto graph = ParseVcpkgStatus(status, tool.triplet, {});
			std::string include;
			for (const auto c : (installed / tool.triplet / "include").generic_string())
			{
				include += (c == ' ') ? std::string{ "\\ " } : std::string{ c };
			}
			for (const auto& package : std::get<DeclaredRequirements>(request.source).packages)
			{
				const auto port = ReadPort(installed, tool.triplet, package.name);
				if (settings.value(package.name, Json::object()).value("host", false) || !port.modules.empty() || port.hasLibraries)
				{
					continue;
				}
				const auto node = std::ranges::find(graph.nodes, package.name, &DependencyNode::name);
				ANPCX_CHECK(WriteFile(
				    modules / (package.name + ".pc"),
				    "Name: " + package.name + "\nDescription: headers of vcpkg's " + package.name +
				        "\nVersion: " + ((node == graph.nodes.end()) ? std::string{ "0" } : node->version) +
				        "\nCflags: -I" + include + "\n"));
			}
			return {};
		}

		// Tells Meson where the installation's pkg-config and CMake files are.
		Result<fs::path>
		WriteMachineFile(const PrepareRequest& request, const Setup& tool, const fs::path& directory, const fs::path& installed, const std::string& key)
		{
			const auto quoted = [](const fs::path& path) {
				std::string text{ "'" };
				for (const auto c : path.generic_string())
				{
					text += ((c == '\'') || (c == '\\')) ? std::string{ '\\', c } : std::string{ c };
				}
				return text + "'";
			};
			const auto root = installed / tool.triplet;
			const auto headers = directory / "pkgconfig";
			ANPCX_CHECK(WriteHeaderModules(request, tool, installed, headers));
			auto file = directory / "anpcx-vcpkg.ini";
			// The key is there so that other dependencies make Meson configure again.
			ANPCX_CHECK(WriteFile(
			    file,
			    "# " + key + "\n[built-in options]\npkg_config_path = [" +
			        quoted(Libraries(installed, tool.triplet, request.buildType) / "pkgconfig") + ", " +
			        quoted(root / "share/pkgconfig") + ", " + quoted(headers) + "]\ncmake_prefix_path = [" + quoted(root) + "]\n"));
			return file;
		}

		// Where the dependencies of anpcx.toml are, and how CMake links them.
		struct Installed
		{
			fs::path directory;
			std::vector<DependencyTarget> targets;
			CompilerFlags flags;  // only when a plain compiler was asked about
			fs::path machineFile; // only for Meson
			EnvironmentStatus status{ EnvironmentStatus::Reused };
		};

		Json ToJson(const std::vector<DependencyTarget>& targets)
		{
			auto list = Json::array();
			for (const auto& [name, target, arguments, package, variable] : targets)
			{
				list.push_back({ name, target, arguments, package, variable });
			}
			return list;
		}

		std::optional<Installed> LoadRecord(const fs::path& file, const std::string& key, const fs::path& status)
		try
		{
			const auto record = Json::parse(ReadFile(file).value_or(""), nullptr, false);
			if (!record.is_object() || (record.value("key", "") != key) || (record.value("status", "") != FileStamp(status)))
			{
				return std::nullopt;
			}
			std::vector<DependencyTarget> targets;
			for (const auto& entry : record.at("targets"))
			{
				targets.push_back(
				    { .findName = entry.at(0),
				      .target = entry.at(1),
				      .findArguments = entry.at(2),
				      .package = entry.at(3),
				      .includeVariable = entry.at(4) });
			}
			return Installed{ .targets = std::move(targets),
				              .flags = { .compile = record.at("compile"), .link = record.at("link") } };
		}
		catch (const Json::exception&) // a damaged record is a cache miss
		{
			return std::nullopt;
		}

		// "fmt provides CMake targets:" up to the line that starts the next port.
		std::string_view PrintedUsage(const std::string_view output, const std::string& port)
		{
			const auto start = output.find("\n" + port + " provides CMake targets:");
			if (start == std::string_view::npos)
			{
				return {};
			}
			const auto text = output.substr(output.find('\n', start + 1) + 1);
			auto length = std::size_t{ 0 };
			for (const auto line : SplitLines(text))
			{
				if (!Trim(line).empty() && !line.starts_with(' '))
				{
					break;
				}
				length += line.size() + 1;
			}
			return text.substr(0, length);
		}

		Result<std::vector<DependencyTarget>>
		FindTargets(const PrepareRequest& request, const Setup& tool, const fs::path& manifest, const fs::path& installed)
		{
			const auto network = request.network;
			const auto ports = request.settings.value("ports", Json::object());
			const auto& packages = std::get<DeclaredRequirements>(request.source).packages;
			std::vector<DependencyTarget> targets;
			std::optional<std::string> printed;
			for (const auto& package : packages)
			{
				// A host dependency is a tool of the build; there is nothing to link.
				if (ports.value(package.name, Json::object()).value("host", false))
				{
					continue;
				}
				const auto usage = ReadFile(installed / tool.triplet / "share" / package.name / "usage");
				if (!usage && !printed)
				{
					// Most ports have no usage file; vcpkg then works the targets out and only prints them.
					std::string output;
					ANPCX_CHECK(Execute(tool, InstallArguments(tool, manifest, installed, network), "install", network, &output));
					printed = std::move(output);
				}
				const auto found = ParseVcpkgUsage(usage ? std::string_view{ *usage } : PrintedUsage(*printed, package.name));
				if (found.empty())
				{
					return Fail(
					    "vcpkg's " + package.name + " names no CMake target to link; a project with its own CMakeLists.txt and vcpkg.json can use it",
					    ErrorKind::NotImplemented);
				}
				// The usage text's first suggestion, unless the port's table names others of the same package.
				auto chosen = found;
				if (const auto named = ports.value(package.name, Json::object()).value("targets", Arguments{}); !named.empty())
				{
					chosen.assign(named.size(), found.front());
					for (std::size_t i{ 0 }; i < named.size(); ++i)
					{
						chosen[i].target = named[i];
						chosen[i].includeVariable.clear(); // a target of the package's own
					}
				}
				for (auto target : chosen)
				{
					target.package = package.name;
					targets.push_back(std::move(target));
				}
			}
			return targets;
		}

		// Installs, finds what a build needs of it and records that under `key`.
		Result<> Reinstall(
		    const PrepareRequest& request, const Setup& tool, const fs::path& directory, const std::string& manifest,
		    const std::string& key, Installed& installed)
		{
			const auto record = directory / "anpcx-deps.json";
			const auto status = installed.directory / "vcpkg/status";
			// Its presence says that the last install finished.
			std::error_code error;
			fs::remove(record, error);
			ANPCX_CHECK(WriteFile(directory / "vcpkg.json", manifest));
			ANPCX_CHECK(Install(tool, directory, installed.directory, request.network));
			if (KindOf(request.integration) == IntegrationKind::Toolchain)
			{
				ANPCX_TRY(targets, FindTargets(request, tool, directory, installed.directory));
				installed.targets = std::move(targets);
			}
			else if (KindOf(request.integration) == IntegrationKind::CompilerFlags)
			{
				ANPCX_TRY(flags, ReadFlags(request, tool, installed.directory));
				installed.flags = std::move(flags);
			}
			installed.status = EnvironmentStatus::Installed;
			const Json description{ { "key", key },
				                    { "status", FileStamp(status) },
				                    { "targets", ToJson(installed.targets) },
				                    { "compile", installed.flags.compile },
				                    { "link", installed.flags.link } };
			ANPCX_CHECK(WriteFile(record, description.dump()));
			return {};
		}

		Result<Installed> InstallDeclared(const PrepareRequest& request, const Setup& tool)
		{
			const auto& packages = std::get<DeclaredRequirements>(request.source).packages;
			const auto directory = request.directory / "deps/vcpkg" / tool.triplet;
			ANPCX_TRY(pins, ResolvePins(request, tool, directory));
			ANPCX_TRY(text, ManifestText(packages, pins.baseline, request.settings));
			Installed installed{ .directory = directory / "installed" };
			const auto record = directory / "anpcx-deps.json";
			const auto status = installed.directory / "vcpkg/status";
			const auto kind = KindOf(request.integration);
			// What is recorded also depends on who asked and, for the libraries, on the build type.
			const auto key = InputKey(
			    tool,
			    text + request.settings.value("ports", Json::object()).dump() +
			        std::string{ ToString(request.buildType) } + std::to_string(std::to_underlying(kind)));
			const auto isReusable = (request.reuse == ReusePolicy::Reuse) && IsTracked(tool);
			auto known = isReusable ? LoadRecord(record, key, status) : std::nullopt;
			if (known)
			{
				installed.targets = std::move(known->targets);
				installed.flags = std::move(known->flags);
			}
			else
			{
				ANPCX_CHECK(Reinstall(request, tool, directory, text, key, installed));
			}
			if (kind == IntegrationKind::MachineFile)
			{
				ANPCX_TRY(file, WriteMachineFile(request, tool, directory, installed.directory, key));
				installed.machineFile = std::move(file);
			}
			if (request.lockPolicy == LockPolicy::Update)
			{
				ANPCX_CHECK(WritePins(request.lockfile, pins));
			}
			return installed;
		}

		// A `"default-registry": null`: only the listed registries are used.
		bool DisablesDefaultRegistry(const Json& configuration)
		{
			return configuration.is_object() && configuration.contains("default-registry") &&
			    configuration.at("default-registry").is_null();
		}

		// The file of a project's own manifest that fixes its versions; empty when none does.
		fs::path PinnedBy(const fs::path& manifest)
		{
			const auto hasBaseline = [](const Json& configuration) {
				const auto pins = [](const Json& registry) {
					return registry.is_object() && registry.contains("baseline");
				};
				if (!configuration.is_object())
				{
					return false;
				}
				if (DisablesDefaultRegistry(configuration))
				{
					const auto registries = configuration.value("registries", Json::array());
					return registries.is_array() && !registries.empty() && std::ranges::all_of(registries, pins);
				}
				return configuration.contains("default-registry") && pins(configuration.at("default-registry"));
			};
			const auto read = [](const fs::path& file) {
				return Json::parse(ReadFile(file).value_or(""), nullptr, false, true);
			};
			const auto own = read(manifest);
			if (own.is_object() &&
			    (own.contains("builtin-baseline") || hasBaseline(own.value("configuration", Json{})) ||
			     hasBaseline(own.value("vcpkg-configuration", Json{}))))
			{
				return manifest;
			}
			const auto configuration = manifest.parent_path() / "vcpkg-configuration.json";
			return hasBaseline(read(configuration)) ? configuration : fs::path{};
		}

		// The baselines that vcpkg changed, as (old, new); an empty old one was not there.
		void ChangedBaselines(const Json& before, const Json& after, std::vector<std::pair<std::string, std::string>>& changed)
		{
			if (after.is_array() && before.is_array() && (after.size() == before.size()))
			{
				for (std::size_t i = 0; i < after.size(); ++i) { ChangedBaselines(before.at(i), after.at(i), changed); }
			}
			if (!after.is_object())
			{
				return;
			}
			for (const auto& [key, value] : after.items())
			{
				const auto old = before.is_object() ? before.value(key, Json{}) : Json{};
				if (((key != "baseline") && (key != "builtin-baseline")) || !value.is_string())
				{
					ChangedBaselines(old, value, changed);
				}
				else if (old != value)
				{
					changed.emplace_back(old.is_string() ? old.template get<std::string>() : "", value.template get<std::string>());
				}
			}
		}

		// The authored text with only its baselines changed; nothing when that cannot be done faithfully.
		std::optional<std::string> Patched(std::string text, const Json& before, const Json& after)
		{
			std::vector<std::pair<std::string, std::string>> changed;
			ChangedBaselines(before, after, changed);
			for (const auto& [old, value] : changed)
			{
				if (old.empty())
				{
					const auto brace = text.find('{');
					const auto line = text.find('\n', brace);
					const auto indent = (line == std::string::npos) ?
					    std::string{ "  " } :
					    text.substr(line + 1, text.find_first_not_of(" \t", line + 1) - line - 1);
					text.insert(brace + 1, "\n" + indent + "\"builtin-baseline\": " + Json(value).dump() + (before.empty() ? "\n" : ","));
				}
				else if (const auto at = text.find(Json(old).dump()); at != std::string::npos)
				{
					text.replace(at, Json(old).dump().size(), Json(value).dump());
				}
			}
			return (Json::parse(text, nullptr, false, true) == after) ? std::optional{ std::move(text) } : std::nullopt;
		}

		// The manifest or configuration as a copy elsewhere must say it: what it names on disk is relative to it.
		Json Staged(Json staged, const fs::path& directory)
		{
			const auto absolute = [&](Json& path) {
				if (path.is_string())
				{
					path = (directory / path.get<std::string>()).string();
				}
			};
			if (staged.contains("registries") && staged.at("registries").is_array())
			{
				for (auto& registry : staged.at("registries"))
				{
					if (registry.is_object() && registry.contains("path"))
					{
						absolute(registry.at("path"));
					}
				}
			}
			for (const auto* const key : { "overlay-ports", "overlay-triplets" })
			{
				if (staged.contains(key) && staged.at(key).is_array())
				{
					for (auto& overlay : staged.at(key)) { absolute(overlay); }
				}
			}
			return staged;
		}

		// What vcpkg wrote for the copy, with everything but its pins as the author had it.
		Json Restored(Json expected, const Json& own, const bool hasDefaultRegistry)
		{
			// vcpkg leaves the `null` out when it writes the file back, and pins the disabled registry.
			if (DisablesDefaultRegistry(own))
			{
				expected["default-registry"] = nullptr;
			}
			if (!hasDefaultRegistry && !own.contains("builtin-baseline"))
			{
				expected.erase("builtin-baseline");
			}
			for (const auto* const key : { "vcpkg-configuration", "configuration" })
			{
				if (DisablesDefaultRegistry(own.value(key, Json{})) && expected.contains(key))
				{
					expected[key]["default-registry"] = nullptr;
				}
			}
			for (const auto* const key : { "overlay-ports", "overlay-triplets" })
			{
				if (own.contains(key) && expected.contains(key))
				{
					expected[key] = own.at(key);
				}
			}
			if (own.contains("registries") && expected.contains("registries"))
			{
				for (std::size_t i = 0; i < std::min(own.at("registries").size(), expected.at("registries").size()); ++i)
				{
					if (own.at("registries")[i].contains("path"))
					{
						expected["registries"][i]["path"] = own.at("registries")[i].at("path");
					}
				}
			}
			return expected;
		}

		fs::path Journal(const fs::path& manifest)
		{
			return manifest.parent_path() / ".anpcx/vcpkg-update.json";
		}

		// The second rename commits the pair. After a crash undo only our own first rename.
		Result<> RecoverBaselines(const fs::path& manifest)
		try
		{
			const auto journal = Journal(manifest);
			if (!fs::exists(journal))
			{
				return {};
			}
			const auto record = Json::parse(ReadFile(journal).value_or(""));
			const auto original = record.at("original").get<std::string>();
			const auto current = ReadFile(manifest);
			const auto config = ReadFile(manifest.parent_path() / "vcpkg-configuration.json");
			const auto hash = config ? Sha256(*config) : std::string{};
			if (!current || !config ||
			    ((*current != original) && (Sha256(*current) != record.at("published").get<std::string>())) ||
			    ((hash != record.at("before").get<std::string>()) && (hash != record.at("after").get<std::string>())))
			{
				return Fail("vcpkg files changed during an interrupted update; inspect " + journal.string());
			}
			if ((*current != original) && (hash == record.at("before").get<std::string>()))
			{
				const auto before = Json::parse(original, nullptr, true, true);
				const auto after = Json::parse(*current, nullptr, true, true);
				if (!before.is_object() || !after.is_object() || (Patched(original, before, after) != current))
				{
					return Fail("cannot verify interrupted vcpkg update in " + journal.string());
				}
				ANPCX_CHECK(WriteFile(manifest, original));
			}
			std::error_code error;
			fs::remove(journal, error);
			if (error)
			{
				return Fail("cannot clear " + journal.string() + ": " + error.message());
			}
			return {};
		}
		catch (const Json::exception&)
		{
			return Fail("invalid interrupted vcpkg update in " + Journal(manifest).string());
		}

		struct Authored
		{
			fs::path file;
			std::string text;
			Json before;
		};

		struct StagedPins
		{
			std::vector<Authored> authored;
			bool hasDefaultRegistry{ true };
		};

		// Copies the manifest and configuration to where `x-update-baseline` may rewrite them.
		Result<StagedPins> StagePins(const fs::path& manifest, const fs::path& stage)
		{
			std::error_code error;
			fs::remove_all(stage, error);
			StagedPins pins;
			for (const auto& file : { manifest, manifest.parent_path() / "vcpkg-configuration.json" })
			{
				const auto text = ReadFile(file);
				if (!text)
				{
					continue;
				}
				auto before = Json::parse(*text, nullptr, false, true);
				if (!before.is_object())
				{
					return Fail(file.string() + " is not a JSON object");
				}
				pins.hasDefaultRegistry = pins.hasDefaultRegistry && !DisablesDefaultRegistry(before) &&
				    !DisablesDefaultRegistry(before.value("vcpkg-configuration", Json{})) &&
				    !DisablesDefaultRegistry(before.value("configuration", Json{}));
				auto staged = Staged(before, manifest.parent_path());
				ANPCX_CHECK(WriteFile(stage / file.filename(), (staged == before) ? *text : staged.dump(2)));
				pins.authored.push_back({ .file = file, .text = *text, .before = std::move(staged) });
			}
			return pins;
		}

		// `x-update-baseline` rewrites what it is given, so it works on copies, and only the pins come back.
		Result<> UpdateBaselines(const Setup& tool, const fs::path& manifest, const fs::path& stage)
		{
			ANPCX_TRY(staged, StagePins(manifest, stage));
			const auto& [authored, hasDefaultRegistry] = staged;
			ANPCX_CHECK(Execute(
			    tool,
			    { tool.program.string(), "x-update-baseline", "--add-initial-baseline",
			      "--vcpkg-root=" + tool.root.string(), "--x-manifest-root=" + stage.string() },
			    "x-update-baseline", NetworkPolicy::Online));
			std::vector<std::pair<fs::path, std::string>> results;
			for (const auto& [file, text, before] : authored)
			{
				const auto after = Json::parse(ReadFile(stage / file.filename()).value_or(""), nullptr, false, true);
				if (after == before)
				{
					continue;
				}
				auto own = Json::parse(text, nullptr, false, true);
				const auto expected = Restored(after, own, hasDefaultRegistry);
				auto patched = Patched(text, own, expected);
				if (!patched)
				{
					return Fail(file.string() + ": vcpkg changed more than a baseline; run `vcpkg x-update-baseline` yourself");
				}
				results.emplace_back(file, std::move(*patched));
			}
			for (const auto& source : authored)
			{
				if (ReadFile(source.file) != source.text)
				{
					return Fail(source.file.string() + " changed during the update");
				}
			}
			if (results.size() < 2)
			{
				return results.empty() ? Result<>{} : WriteFile(results.front().first, results.front().second);
			}
			const Json journal{ { "original", authored.front().text },
				                { "published", Sha256(results.front().second) },
				                { "before", Sha256(authored.back().text) },
				                { "after", Sha256(results.back().second) } };
			ANPCX_CHECK(WriteFile(Journal(manifest), journal.dump()));
			for (const auto& [file, text] : results)
			{
				if (auto written = WriteFile(file, text); !written)
				{
					ANPCX_CHECK(RecoverBaselines(manifest));
					return written;
				}
			}
			return RecoverBaselines(manifest);
		}

		Result<> CheckPinned(const PrepareRequest& request, const fs::path& manifest)
		{
			ANPCX_CHECK(RecoverBaselines(manifest));
			if ((request.lockPolicy == LockPolicy::Locked) && PinnedBy(manifest).empty())
			{
				return Fail("--locked needs a baseline in " + manifest.string() + "; add it with `anpcx lock`");
			}
			return {};
		}

		// The definitions that make CMake's own vcpkg run use the same settings.
		Result<std::vector<std::string>> NativeDefinitions(const PrepareRequest& request)
		{
			std::vector<std::string> definitions;
			const auto add = [&](const std::string_view variable, const std::vector<std::string>& values) {
				std::string joined;
				for (const auto& value : values)
				{
					joined += joined.empty() ? "" : ";";
					joined += value;
				}
				if (!values.empty())
				{
					definitions.push_back(std::string{ variable } + "=" + joined);
				}
			};
			for (const auto& [key, variable] : { std::pair{ "triplet", TripletVariable },
			                                     std::pair{ "host-triplet", std::string_view{ "VCPKG_HOST_TRIPLET" } } })
			{
				ANPCX_TRY(triplet, Triplet(request.settings, key));
				add(variable, triplet.empty() ? std::vector<std::string>{} : std::vector{ triplet });
			}
			for (const auto& [key, variable] : { std::pair{ "overlay-ports", "VCPKG_OVERLAY_PORTS" },
			                                     std::pair{ "overlay-triplets", "VCPKG_OVERLAY_TRIPLETS" } })
			{
				ANPCX_TRY(directories, Overlays(request, key));
				std::vector<std::string> paths;
				paths.reserve(directories.size());
				for (const auto& directory : directories) { paths.push_back(directory.generic_string()); }
				add(variable, paths);
			}
			ANPCX_TRY(arguments, SettingArguments(request.settings, "vcpkg", ReservedArguments));
			add("VCPKG_INSTALL_OPTIONS", arguments);
			return definitions;
		}

		using Variables = std::map<std::string, std::string>;

		// NAME=value or NAME:TYPE=value, as -D and CMakeCache.txt write them.
		void ReadDefinition(Variables& variables, const std::string_view definition)
		{
			const auto equals = definition.find('=');
			if (equals != std::string_view::npos)
			{
				variables.insert_or_assign(
				    std::string{ definition.substr(0, definition.find_first_of(":=")) },
				    std::string{ definition.substr(equals + 1) });
			}
		}

		Variables CachedVariables(const PrepareRequest& request)
		{
			Variables variables;
			const auto cache = ReadFile(request.buildDirectory / "CMakeCache.txt").value_or("");
			for (const auto line : SplitLines(cache))
			{
				if (!line.starts_with("#") && !line.starts_with("//"))
				{
					ReadDefinition(variables, Trim(line));
				}
			}
			return variables;
		}

		std::vector<std::string> SplitList(const std::string_view list)
		{
			std::vector<std::string> values;
			for (std::size_t start = 0, end = 0; start < list.size(); start = end + 1)
			{
				end = std::min(list.find(';', start), list.size());
				if (end > start)
				{
					values.emplace_back(list.substr(start, end - start));
				}
			}
			return values;
		}

		bool IsOn(const std::string& value)
		{
			return std::ranges::contains(std::array{ "ON", "TRUE", "1", "YES", "on", "true" }, value);
		}

		// Runs for a vcpkg.json project what CMake's own vcpkg run would: with what the last configure had, then the
		// settings of anpcx.toml, then the user's -D, each over the one before.
		Result<> InstallNative(const PrepareRequest& request, const ToolchainRequest& own, const fs::path& manifest)
		{
			auto variables = CachedVariables(request);
			// A preset sets variables only CMake reads; before the first configure they are unknown.
			if (!own.preset.empty() && variables.empty())
			{
				return Fail(
				    "preset " + own.preset + " decides what vcpkg installs, and it has not been configured yet; run `anpcx build` first",
				    ErrorKind::NotImplemented);
			}
			ANPCX_TRY(definitions, NativeDefinitions(request));
			for (const auto& definition : definitions) { ReadDefinition(variables, definition); }
			for (const auto& definition : own.definitions) { ReadDefinition(variables, definition); }
			ANPCX_TRY(tool, FindTool(request));
			const auto value = [&](const std::string& name) {
				const auto found = variables.find(name);
				return (found == variables.end()) ? std::string{} : found->second;
			};
			tool.triplet = value(std::string{ TripletVariable }).empty() ? tool.triplet : value(std::string{ TripletVariable });
			tool.hostTriplet = value("VCPKG_HOST_TRIPLET").empty() ? tool.hostTriplet : value("VCPKG_HOST_TRIPLET");
			tool.overlays.clear();
			for (const auto& [variable, option] : { std::pair{ "VCPKG_OVERLAY_PORTS", "--overlay-ports=" },
			                                        std::pair{ "VCPKG_OVERLAY_TRIPLETS", "--overlay-triplets=" } })
			{
				for (const auto& directory : SplitList(value(variable)))
				{
					tool.overlays.push_back(option + (manifest.parent_path() / directory).string());
				}
			}
			tool.arguments = SplitList(value("VCPKG_INSTALL_OPTIONS"));
			for (const auto& feature : SplitList(value("VCPKG_MANIFEST_FEATURES")))
			{
				tool.arguments.push_back("--x-feature=" + feature);
			}
			if (IsOn(value("VCPKG_MANIFEST_NO_DEFAULT_FEATURES")))
			{
				tool.arguments.emplace_back("--x-no-default-features");
			}
			const auto installed = value("VCPKG_INSTALLED_DIR");
			return Install(
			    tool, manifest.parent_path(),
			    installed.empty() ? request.buildDirectory / "vcpkg_installed" : fs::path{ installed }, request.network);
		}

		// The preset's own toolchain, which vcpkg's replaces on the command line. The user's -D is passed by CMake.
		void AppendChainload(std::vector<std::string>& definitions, const ToolchainRequest& own)
		{
			if (own.user.empty() && !IncludedToolchain(own, ToolchainName).empty())
			{
				definitions.push_back("VCPKG_CHAINLOAD_TOOLCHAIN_FILE=" + IncludedToolchain(own, ToolchainName).generic_string());
			}
		}

		// vcpkg's toolchain for the project's own manifest; empty when a preset already uses it.
		Result<ToolchainFile> NativeToolchain(const PrepareRequest& request, const ToolchainRequest& own, const fs::path& manifest)
		{
			ANPCX_CHECK(CheckSettings(request));
			ANPCX_CHECK(CheckResolution(request));
			ANPCX_CHECK(CheckPinned(request, manifest));
			ANPCX_CHECK(RejectPresetToolchain(own, ToolchainName, "vcpkg.json needs vcpkg's"));
			// A preset that already uses vcpkg's toolchain keeps it; another's is included in vcpkg's.
			const auto included = IncludedToolchain(own, ToolchainName);
			if (!own.presets.empty() && included.empty())
			{
				return ToolchainFile{};
			}
			const auto toolchain = FindVcpkgToolchain();
			if (!toolchain)
			{
				return Fail("vcpkg.json needs vcpkg: set VCPKG_ROOT or put vcpkg on PATH, or pass --provider none");
			}
			ANPCX_TRY(definitions, NativeDefinitions(request));
			AppendChainload(definitions, own);
			return ToolchainFile{ .path = *toolchain,
				                  .chainloadVariable = "VCPKG_CHAINLOAD_TOOLCHAIN_FILE",
				                  .definitions = std::move(definitions) };
		}

		Result<PackageEnvironment> PrepareNative(const PrepareRequest& request, const ToolchainRequest& own, const fs::path& manifest)
		{
			// The user's own vcpkg setup, by -D, environment or preset, is left as it is.
			const auto isOwnSetup = own.user.filename() == ToolchainName;
			ToolchainFile integration;
			if (!isOwnSetup)
			{
				ANPCX_TRY(added, NativeToolchain(request, own, manifest));
				integration = std::move(added);
			}
			const auto isOffline = request.network == NetworkPolicy::Offline;
			// CMake's own vcpkg run cannot be told the network policy, so anpcx installs first and turns that run off.
			if (isOffline || (request.reuse == ReusePolicy::Refresh))
			{
				// Which vcpkg that is, anpcx does not know.
				if (isOwnSetup)
				{
					return Fail("--offline and --refresh need the vcpkg that VCPKG_ROOT names; leave out CMAKE_TOOLCHAIN_FILE", ErrorKind::NotImplemented);
				}
				ANPCX_CHECK(InstallNative(request, own, manifest));
			}
			const auto marker = std::string{ OfflineMarker };
			if (isOffline)
			{
				integration.definitions.insert(integration.definitions.end(), { "VCPKG_MANIFEST_INSTALL=OFF", marker + "=ON" });
			}
			else if (IsOn(CachedVariables(request)[marker])) // the cache keeps what an offline run defined
			{
				integration.definitions.insert(integration.definitions.end(), { "VCPKG_MANIFEST_INSTALL=ON", marker + "=OFF" });
			}
			if (integration.path.empty() && integration.definitions.empty())
			{
				return PackageEnvironment{};
			}
			return PackageEnvironment{ .integration = std::move(integration) };
		}

		using PackageKey = std::pair<std::string, std::string>; // name and triplet

		struct StatusPackage
		{
			std::string version;
			std::map<std::string, std::string> depends; // by feature
		};

		using Fields = std::map<std::string_view, std::string_view>;

		// One paragraph per package or feature; a later one replaces an earlier one.
		void ApplyParagraph(std::map<PackageKey, StatusPackage>& packages, Fields& fields)
		{
			const PackageKey key{ fields["Package"], fields["Architecture"] };
			const std::string feature{ fields["Feature"] };
			if (fields["Status"] == "install ok installed")
			{
				auto& package = packages[key];
				package.depends[feature] = fields["Depends"];
				if (feature.empty())
				{
					package.version = fields["Version"];
					if (!fields["Port-Version"].empty())
					{
						package.version += "#" + std::string{ fields["Port-Version"] };
					}
				}
			}
			else if (!fields["Status"].empty())
			{
				if (feature.empty())
				{
					packages.erase(key);
				}
				else if (const auto found = packages.find(key); found != packages.end())
				{
					found->second.depends.erase(feature);
				}
			}
			fields.clear();
		}

		std::map<PackageKey, StatusPackage> ReadStatus(const std::string_view status)
		{
			std::map<PackageKey, StatusPackage> packages;
			Fields fields;
			for (const auto line : SplitLines(status))
			{
				const auto colon = line.find(": ");
				if (Trim(line).empty())
				{
					ApplyParagraph(packages, fields);
				}
				else if (colon != std::string_view::npos)
				{
					fields[line.substr(0, colon)] = Trim(line.substr(colon + 2));
				}
			}
			ApplyParagraph(packages, fields);
			return packages;
		}

		// "name, other[feature]:triplet (platform)"
		std::vector<PackageKey> ParseDepends(const std::string_view depends, const std::string_view ownTriplet)
		{
			std::vector<PackageKey> found;
			for (std::size_t start = 0, end = 0; start < depends.size(); start = end + 1)
			{
				auto depth = 0;
				for (end = start; (end < depends.size()) && ((depends[end] != ',') || (depth > 0)); ++end)
				{
					depth += (depends[end] == '[') ? 1 : 0;
					depth -= (depends[end] == ']') ? 1 : 0;
				}
				const auto entry = Trim(depends.substr(start, end - start));
				const auto colon = entry.rfind(':');
				found.emplace_back(
				    entry.substr(0, entry.find_first_of("[: (")),
				    (colon == std::string_view::npos) ? ownTriplet : entry.substr(colon + 1));
			}
			return found;
		}

		bool HasNothingToInstall(const PrepareRequest& request)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			return (declared != nullptr) && declared->packages.empty();
		}
	}

	std::optional<fs::path> FindVcpkgToolchain()
	{
		std::error_code error;
		const auto program = Which("vcpkg");
		for (const auto& root : { fs::path{ GetEnvironment("VCPKG_ROOT") },
		                          program ? fs::canonical(*program, error).parent_path() : fs::path{} })
		{
			auto toolchain = root / "scripts/buildsystems" / ToolchainName;
			if (!root.empty() && fs::exists(toolchain, error))
			{
				return toolchain;
			}
		}
		return std::nullopt;
	}

	Result<VcpkgVersion> ParseVcpkgVersion(const Requirement& requirement)
	{
		const auto text = Trim(requirement.version);
		if (text == "*")
		{
			return VcpkgVersion{};
		}
		const auto isMinimum = text.starts_with(">=");
		const auto version = isMinimum ? Trim(text.substr(2)) : text;
		if (version.empty() || (version.find_first_of("*<>=~^ ,|") != std::string_view::npos))
		{
			return Fail(requirement.name + R"(: vcpkg takes an exact version, ">=version" or "*", not ")" + requirement.version + "\"", ErrorKind::Usage);
		}
		return VcpkgVersion{ .value = std::string{ version }, .isMinimum = isMinimum };
	}

	namespace
	{
		// The variable of a `target_include_directories` line; empty unless it is one plain name, as it goes into
		// a generated file.
		std::string_view IncludeVariable(const std::string_view line)
		{
			const auto start = line.find("${");
			const auto end = line.find("})");
			if (!line.starts_with("target_include_directories(") || (start == std::string_view::npos) ||
			    (end == std::string_view::npos) || (end < start))
			{
				return {};
			}
			const auto name = line.substr(start + 2, end - start - 2);
			const auto isPlain = std::ranges::all_of(name, [](const char c) {
				return (c == '_') || (std::isalnum(static_cast<unsigned char>(c)) != 0);
			});
			return isPlain ? name : std::string_view{};
		}

		// Header-only ports such as stb: `target_include_directories(main PRIVATE ${Stb_INCLUDE_DIR})`.
		void AddHeaderTarget(const std::string_view line, const std::vector<std::string>& package, std::vector<DependencyTarget>& targets)
		{
			const auto variable = IncludeVariable(line);
			if (!targets.empty() || package.empty() || variable.empty())
			{
				return;
			}
			targets.push_back(
			    { .findName = package.front(),
			      .target = "anpcx-" + package.front(),
			      .findArguments = { package.begin() + 1, package.end() },
			      .includeVariable = std::string{ variable } });
		}
	}

	std::vector<DependencyTarget> ParseVcpkgUsage(const std::string_view usage)
	{
		// The words between the parentheses of `command`, or nothing when a word is not a plain name.
		const auto words = [](const std::string_view line, const std::string_view command) {
			Arguments found;
			const auto end = line.find(')');
			if (!line.starts_with(command) || (end == std::string_view::npos))
			{
				return found;
			}
			auto rest = Trim(line.substr(command.size(), end - command.size()));
			while (!rest.empty())
			{
				const auto space = rest.find(' ');
				const auto word = rest.substr(0, space);
				if (word.find_first_of(R"($"\;<>)") != std::string_view::npos)
				{
					return Arguments{};
				}
				found.emplace_back(word);
				rest = (space == std::string_view::npos) ? std::string_view{} : Trim(rest.substr(space));
			}
			return found;
		};
		std::vector<DependencyTarget> targets;
		Arguments package;
		for (const auto raw : SplitLines(usage))
		{
			const auto line = Trim(raw);
			if (line.starts_with("find_package("))
			{
				// What follows is another way to use the same port, such as a header-only target.
				if (!targets.empty())
				{
					break;
				}
				package = words(line, "find_package(");
			}
			AddHeaderTarget(line, package, targets);
			const auto linked = words(line, "target_link_libraries(");
			for (auto i = std::size_t{ 1 }; !package.empty() && (i < linked.size()); ++i)
			{
				if ((linked[i] != "PRIVATE") && (linked[i] != "PUBLIC") && (linked[i] != "INTERFACE"))
				{
					targets.push_back(
					    { .findName = package.front(),
					      .target = linked[i],
					      .findArguments = { package.begin() + 1, package.end() } });
				}
			}
		}
		return targets;
	}

	DependencyGraph
	ParseVcpkgStatus(const std::string_view status, const std::string_view triplet, const std::span<const std::string> direct)
	{
		const auto packages = ReadStatus(status);
		DependencyGraph graph{ .nodes = { DependencyNode{} } };
		std::map<PackageKey, std::size_t> indexes;
		for (const auto& [key, package] : packages)
		{
			indexes.emplace(key, graph.nodes.size());
			graph.nodes.push_back({ .name = key.first, .version = package.version, .isBuildTool = key.second != triplet });
		}
		std::vector<bool> isRequired(graph.nodes.size());
		for (const auto& [key, package] : packages)
		{
			std::set<std::size_t> found;
			for (const auto& [feature, depends] : package.depends)
			{
				for (const auto& dependency : ParseDepends(depends, key.second))
				{
					const auto index = indexes.find(dependency);
					// A feature depends on its own port; that is not an edge.
					if ((index != indexes.end()) && (index->first != key))
					{
						found.insert(index->second);
					}
				}
			}
			auto& node = graph.nodes[indexes.at(key)];
			node.dependencies.assign(found.begin(), found.end());
			for (const auto& [feature, depends] : package.depends)
			{
				if (!feature.empty())
				{
					node.features.push_back(feature);
				}
			}
			for (const auto index : found) { isRequired[index] = true; }
		}
		// The manifest's names, and whatever nothing else asked for, such as what a feature of the project added.
		for (const auto& [key, index] : indexes)
		{
			if (!isRequired[index] || ((key.second == triplet) && std::ranges::contains(direct, key.first)))
			{
				graph.nodes.front().dependencies.push_back(index);
			}
		}
		return graph;
	}

	Result<std::optional<DependencyGraph>> VcpkgProvider::Graph(const SyncRequest& request)
	{
		if (HasNothingToInstall(request))
		{
			return std::optional<DependencyGraph>{};
		}
		// vcpkg says what it resolved only by installing it.
		fs::path installed;
		std::vector<std::string> direct;
		ANPCX_TRY(tool, FindTool(request));
		if (const auto* const native = std::get_if<NativeManifest>(&request.source))
		{
			ANPCX_TRY(synced, Sync(request));
			static_cast<void>(synced);
			installed = request.buildDirectory / "vcpkg_installed";
			const auto manifest = Json::parse(ReadFile(native->file).value_or(""), nullptr, false, true);
			for (const auto& dependency : manifest.is_object() ? manifest.value("dependencies", Json::array()) : Json::array())
			{
				if (dependency.is_string())
				{
					direct.push_back(dependency.get<std::string>());
				}
				else if (dependency.is_object())
				{
					direct.push_back(dependency.value("name", ""));
				}
			}
		}
		else
		{
			ANPCX_TRY(environment, InstallDeclared(request, tool));
			installed = environment.directory;
			for (const auto& package : std::get<DeclaredRequirements>(request.source).packages)
			{
				direct.push_back(package.name);
			}
		}
		const auto status = ReadFile(installed / "vcpkg/status");
		if (!status)
		{
			return Fail("vcpkg left no record of what it installed in " + installed.string());
		}
		return std::optional{ ParseVcpkgStatus(*status, tool.triplet, direct) };
	}

	bool VcpkgProvider::OwnsLockfile(const std::string_view text)
	{
		return !text.contains("\"requires\""); // a damaged file is still vcpkg's to report
	}

	Result<PackageEnvironment> VcpkgProvider::Prepare(const PrepareRequest& request)
	{
		const auto* const own = std::get_if<ToolchainRequest>(&request.integration);
		if (HasNothingToInstall(request))
		{
			return PackageEnvironment{};
		}
		if (const auto* const native = std::get_if<NativeManifest>(&request.source))
		{
			if (own == nullptr)
			{
				return Fail(
				    { .message = "vcpkg.json is used with CMake only; dependencies declared in anpcx.toml also work "
				                 "with Meson",
				      .kind = ErrorKind::NotImplemented,
				      .code = "incompatible-components" });
			}
			return PrepareNative(request, *own, native->file);
		}
		if ((own != nullptr) && (own->user.filename() == ToolchainName))
		{
			return Fail("anpcx.toml projects use the vcpkg that VCPKG_ROOT names; leave out CMAKE_TOOLCHAIN_FILE", ErrorKind::Usage);
		}
		ANPCX_TRY(tool, FindTool(request));
		ANPCX_TRY(installed, InstallDeclared(request, tool));
		if (KindOf(request.integration) == IntegrationKind::CompilerFlags)
		{
			return PackageEnvironment{ .integration = std::move(installed.flags), .status = installed.status };
		}
		if (own == nullptr)
		{
			return PackageEnvironment{ .integration = MachineFile{ .path = installed.machineFile }, .status = installed.status };
		}
		// Manifest mode is off, or CMake would install a second time.
		std::vector<std::string> definitions{ "VCPKG_MANIFEST_MODE=OFF",
			                                  "VCPKG_INSTALLED_DIR=" + installed.directory.generic_string(),
			                                  std::string{ TripletVariable } + "=" + tool.triplet };
		AppendChainload(definitions, *own);
		return PackageEnvironment{ .integration = ToolchainFile{ .path = tool.root / "scripts/buildsystems" / ToolchainName,
			                                                     .chainloadVariable = "VCPKG_CHAINLOAD_TOOLCHAIN_FILE",
			                                                     .definitions = std::move(definitions) },
			                       .targets = std::move(installed.targets),
			                       .status = installed.status };
	}

	Result<std::optional<SyncResult>> VcpkgProvider::Sync(const SyncRequest& request)
	{
		if (HasNothingToInstall(request))
		{
			return std::optional<SyncResult>{};
		}
		const auto* const native = std::get_if<NativeManifest>(&request.source);
		if (native == nullptr)
		{
			ANPCX_TRY(tool, FindTool(request));
			ANPCX_TRY(installed, InstallDeclared(request, tool));
			return std::optional{ SyncResult{ .dependencies = std::get<DeclaredRequirements>(request.source).packages.size(),
				                              .status = installed.status } };
		}
		const auto* const own = std::get_if<ToolchainRequest>(&request.integration);
		if ((own != nullptr) && (own->user.filename() == ToolchainName))
		{
			return Fail("a vcpkg toolchain of your own decides what vcpkg installs; `anpcx build` does it", ErrorKind::NotImplemented);
		}
		ANPCX_CHECK(CheckPinned(request, native->file));
		// Where CMake's vcpkg run looks, so that the next build finds it done.
		ANPCX_CHECK(InstallNative(request, (own != nullptr) ? *own : ToolchainRequest{}, native->file));
		const auto manifest = Json::parse(ReadFile(native->file).value_or(""), nullptr, false, true);
		const auto dependencies = manifest.is_object() ? manifest.value("dependencies", Json::array()) : Json::array();
		return std::optional{ SyncResult{ .dependencies = dependencies.size(), .status = EnvironmentStatus::Installed } };
	}

	Result<std::optional<LockResult>> VcpkgProvider::Lock(const LockRequest& request)
	{
		const auto& prepare = request.prepare;
		if (HasNothingToInstall(prepare))
		{
			return std::optional<LockResult>{};
		}
		ANPCX_TRY(tool, FindTool(prepare));
		const auto isKeeping = request.pins == PinPolicy::Keep;
		if (const auto* const native = std::get_if<NativeManifest>(&prepare.source))
		{
			ANPCX_CHECK(RecoverBaselines(native->file));
			// vcpkg has no lockfile: the baseline in the project's own files is the pin.
			if (!isKeeping || PinnedBy(native->file).empty())
			{
				ANPCX_CHECK(UpdateBaselines(tool, native->file, prepare.directory / "deps/vcpkg/update"));
			}
			const auto pinned = PinnedBy(native->file);
			return pinned.empty() ?
			    Result<std::optional<LockResult>>{ Fail("vcpkg added no baseline to " + native->file.string()) } :
			    std::optional{ LockResult{ .lockfile = pinned } };
		}
		const auto directory = prepare.directory / "deps/vcpkg" / tool.triplet / "lock";
		Pins pins{ .dependencies = Declared(std::get<DeclaredRequirements>(prepare.source).packages) };
		if (isKeeping)
		{
			ANPCX_TRY(resolved, ResolvePins(prepare, tool, directory));
			pins = resolved;
		}
		else
		{
			ANPCX_TRY(baseline, NewBaseline(prepare, tool, directory / "baseline"));
			pins.baseline = baseline;
			pins.settings = Resolving(prepare.settings);
		}
		// Only a resolution that works is written down.
		ANPCX_TRY(text, ManifestText(std::get<DeclaredRequirements>(prepare.source).packages, pins.baseline, prepare.settings));
		ANPCX_CHECK(WriteFile(directory / "vcpkg.json", text));
		auto arguments = InstallArguments(tool, directory, directory / "installed", prepare.network);
		arguments.emplace_back("--dry-run");
		ANPCX_CHECK(Execute(tool, arguments, "install --dry-run", prepare.network));
		ANPCX_CHECK(WritePins(prepare.lockfile, pins));
		return std::optional{ LockResult{ .lockfile = prepare.lockfile } };
	}

	Result<int> VcpkgProvider::Tool(const ProviderSettings& settings, const std::span<const std::string> arguments)
	{
		const auto toolchain = FindVcpkgToolchain();
		const auto program =
		    toolchain ? Which((toolchain->parent_path().parent_path().parent_path() / "vcpkg").string()) : std::nullopt;
		if (!program)
		{
			return Fail("vcpkg is not found: set VCPKG_ROOT or put vcpkg on PATH");
		}
		ANPCX_TRY(environment, SettingEnvironment(settings, "vcpkg", ReservedVariables));
		std::vector<std::string> command{ program->string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		return Run({ .arguments = command, .environment = environment });
	}

	bool VcpkgProvider::IsAvailable()
	{
		return FindVcpkgToolchain().has_value();
	}
}
