#include <package/providers/vcpkg/Vcpkg.h>

#include <core/Hash.h>
#include <core/Text.h>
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
		constexpr std::array KnownSettings{ std::string_view{ "triplet" }, std::string_view{ "host-triplet" },
			                                std::string_view{ "overlay-ports" }, std::string_view{ "overlay-triplets" } };

		// vcpkg as it is used for one request.
		struct Tool
		{
			fs::path root;
			fs::path program;
			std::string triplet;
			std::string hostTriplet;
			Arguments overlays; // --overlay-ports=... and --overlay-triplets=...
		};

		// A setting that takes one value.
		Result<std::string> Single(const ProviderSettings& settings, const std::string& key)
		{
			const auto found = settings.find(key);
			if (found == settings.end())
			{
				return std::string{};
			}
			// It names a directory of the installation.
			if ((found->second.size() != 1) || !IsValidName(found->second.front()))
			{
				return Fail("anpcx.toml: [providers.vcpkg] " + key + " is not a triplet");
			}
			return found->second.front();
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

		Result<> CheckSettings(const ProviderSettings& settings)
		{
			for (const auto& [key, values] : settings)
			{
				if (!std::ranges::contains(KnownSettings, key))
				{
					return Fail("anpcx.toml: unknown setting '" + key + "' in [providers.vcpkg]; it takes triplet, host-triplet, overlay-ports and overlay-triplets");
				}
			}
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

		Result<Tool> FindTool(const PrepareRequest& request)
		{
			ANPCX_CHECK(CheckSettings(request.settings));
			ANPCX_CHECK(CheckResolution(request));
			const auto toolchain = FindVcpkgToolchain();
			if (!toolchain)
			{
				return Fail("dependencies need vcpkg: set VCPKG_ROOT or put vcpkg on PATH, or pass --provider none");
			}
			Tool tool{ .root = toolchain->parent_path().parent_path().parent_path() };
			const auto program = Which((tool.root / "vcpkg").string());
			if (!program)
			{
				return Fail("there is no vcpkg program in " + tool.root.string() + "; run its bootstrap-vcpkg script");
			}
			tool.program = *program;
			ANPCX_TRY(triplet, Single(request.settings, "triplet"));
			ANPCX_TRY(hostTriplet, Single(request.settings, "host-triplet"));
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
				if (const auto found = request.settings.find(key); found != request.settings.end())
				{
					for (const auto& directory : found->second)
					{
						tool.overlays.push_back("--" + std::string{ key } + "=" + (request.root / directory).string());
					}
				}
			}
			return tool;
		}

		Arguments InstallArguments(const Tool& tool, const fs::path& manifest, const fs::path& installed, const NetworkPolicy network)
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
			if (network == NetworkPolicy::Offline)
			{
				// Only the local cache: the configured ones may be servers.
				arguments.insert(arguments.end(), { "--no-downloads", "--only-binarycaching", "--binarysource=clear;default,read" });
			}
			return arguments;
		}

		Result<> Execute(const Arguments& arguments, const std::string_view what, std::string* const capture = nullptr)
		{
			ANPCX_TRY(code, Run({ .arguments = arguments, .capture = capture, .output = OutputRouting::Stderr }));
			if (code != 0)
			{
				return Fail("vcpkg " + std::string{ what } + " failed (see its output above)", ErrorKind::Failed);
			}
			return {};
		}

		Result<> Install(const Tool& tool, const fs::path& manifest, const fs::path& installed, const NetworkPolicy network)
		{
			auto arguments = InstallArguments(tool, manifest, installed, network);
			arguments.emplace_back("--no-print-usage");
			return Execute(arguments, "install");
		}

		// What anpcx.lock holds for vcpkg. A baseline fixes the version of every port, direct or not.
		struct Pins
		{
			std::string baseline;
			std::map<std::string, std::string> dependencies; // as anpcx.toml had them
		};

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
			return std::optional{ Pins{ .baseline = lock.at("baseline"), .dependencies = lock.at("dependencies") } };
		}
		catch (const Json::exception&)
		{
			return Fail(lockfile.string() + " is damaged; `anpcx update` writes a new one");
		}

		Result<> WritePins(const fs::path& lockfile, const Pins& pins)
		{
			const Json lock{ { "provider", "vcpkg" }, { "baseline", pins.baseline }, { "dependencies", pins.dependencies } };
			return WriteFile(lockfile, lock.dump(2) + "\n");
		}

		// The vcpkg.json for declared requirements.
		Result<std::string> ManifestText(const std::vector<Requirement>& packages, const std::string& baseline)
		{
			auto dependencies = Json::array();
			auto overrides = Json::array();
			for (const auto& package : packages)
			{
				ANPCX_TRY(version, ParseVcpkgVersion(package));
				Json dependency{ { "name", package.name } };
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
			if (!baseline.empty())
			{
				manifest["builtin-baseline"] = baseline;
			}
			return manifest.dump(2) + "\n";
		}

		// vcpkg's own answer to which baseline its copy of the registry is at.
		Result<std::string> CurrentBaseline(const Tool& tool, const fs::path& directory)
		{
			const auto manifest = directory / "vcpkg.json";
			ANPCX_CHECK(WriteFile(manifest, "{}\n"));
			ANPCX_CHECK(Execute(
			    { tool.program.string(), "x-update-baseline", "--add-initial-baseline",
			      "--vcpkg-root=" + tool.root.string(), "--x-manifest-root=" + directory.string() },
			    "x-update-baseline"));
			const auto updated = Json::parse(ReadFile(manifest).value_or(""), nullptr, false);
			auto baseline = updated.is_object() ? updated.value("builtin-baseline", "") : std::string{};
			if (baseline.empty())
			{
				return Fail("vcpkg gave no baseline for " + tool.root.string());
			}
			return baseline;
		}

		// The baseline to install from: the locked one, or the current one when nothing is locked yet.
		Result<Pins> ResolvePins(const PrepareRequest& request, const Tool& tool, const fs::path& directory)
		{
			const auto declared = Declared(std::get<DeclaredRequirements>(request.source).packages);
			ANPCX_TRY(locked, ReadPins(request.lockfile));
			if (request.lockPolicy == LockPolicy::Locked)
			{
				if (!locked)
				{
					return Fail("--locked needs " + request.lockfile.string() + "; create it with `anpcx lock`");
				}
				if (locked->dependencies != declared)
				{
					return Fail(
					    "the dependencies changed since " + request.lockfile.string() + " was written; run `anpcx lock`, or leave out --locked",
					    ErrorKind::Failed);
				}
			}
			if (locked)
			{
				return Pins{ .baseline = locked->baseline, .dependencies = declared };
			}
			if (request.network == NetworkPolicy::Offline)
			{
				return Fail("--offline needs " + request.lockfile.string() + "; create it with `anpcx lock`");
			}
			ANPCX_TRY(baseline, CurrentBaseline(tool, directory / "baseline"));
			return Pins{ .baseline = baseline, .dependencies = declared };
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

		// Whether InputKey sees everything that can change what vcpkg installs.
		bool IsTracked(const Tool& tool)
		{
			// Overlay ports can read anything, and on Windows vcpkg finds a Visual Studio by itself.
			return (CurrentHost() != HostOS::Windows) && tool.overlays.empty() &&
			    GetEnvironment("VCPKG_OVERLAY_PORTS").empty() && GetEnvironment("VCPKG_OVERLAY_TRIPLETS").empty();
		}

		// Every input of an installation. The ports themselves are fixed by the manifest's baseline.
		std::string InputKey(const Tool& tool, const std::string& manifest)
		{
			std::string key;
			const auto add = [&](const std::string_view part) {
				key += part;
				key += '\0';
			};
			add("anpcx vcpkg 1"); // bump when what a record holds changes
			add(HostName());
			add(manifest);
			add(tool.root.string());
			add(FileStamp(tool.program));
			add(tool.triplet);
			add(tool.hostTriplet);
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

		// Where the dependencies of anpcx.toml are, and how CMake links them.
		struct Installed
		{
			fs::path directory;
			std::vector<DependencyTarget> targets;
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

		std::optional<std::vector<DependencyTarget>> LoadRecord(const fs::path& file, const std::string& key, const fs::path& status)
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
			return targets;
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
		FindTargets(const std::vector<Requirement>& packages, const Tool& tool, const fs::path& manifest, const fs::path& installed, const NetworkPolicy network)
		{
			std::vector<DependencyTarget> targets;
			std::optional<std::string> printed;
			for (const auto& package : packages)
			{
				const auto usage = ReadFile(installed / tool.triplet / "share" / package.name / "usage");
				if (!usage && !printed)
				{
					// Most ports have no usage file; vcpkg then works the targets out and only prints them.
					std::string output;
					ANPCX_CHECK(Execute(InstallArguments(tool, manifest, installed, network), "install", &output));
					printed = std::move(output);
				}
				const auto found = ParseVcpkgUsage(usage ? std::string_view{ *usage } : PrintedUsage(*printed, package.name));
				if (found.empty())
				{
					return Fail(
					    "vcpkg's " + package.name + " names no CMake target to link; a project with its own CMakeLists.txt and vcpkg.json can use it",
					    ErrorKind::NotImplemented);
				}
				for (auto target : found)
				{
					target.package = package.name;
					targets.push_back(std::move(target));
				}
			}
			return targets;
		}

		Result<Installed> InstallDeclared(const PrepareRequest& request, const Tool& tool)
		{
			const auto& packages = std::get<DeclaredRequirements>(request.source).packages;
			const auto directory = request.directory / "deps/vcpkg" / tool.triplet;
			ANPCX_TRY(pins, ResolvePins(request, tool, directory));
			ANPCX_TRY(text, ManifestText(packages, pins.baseline));
			Installed installed{ .directory = directory / "installed" };
			const auto record = directory / "anpcx-deps.json";
			const auto status = installed.directory / "vcpkg/status";
			const auto key = InputKey(tool, text);
			const auto isReusable = (request.reuse == ReusePolicy::Reuse) && IsTracked(tool);
			auto known = isReusable ? LoadRecord(record, key, status) : std::nullopt;
			if (known)
			{
				installed.targets = std::move(*known);
			}
			else
			{
				// Its presence says that the last install finished.
				std::error_code error;
				fs::remove(record, error);
				ANPCX_CHECK(WriteFile(directory / "vcpkg.json", text));
				ANPCX_CHECK(Install(tool, directory, installed.directory, request.network));
				ANPCX_TRY(targets, FindTargets(packages, tool, directory, installed.directory, request.network));
				installed.targets = std::move(targets);
				installed.status = EnvironmentStatus::Installed;
				const Json description{ { "key", key }, { "status", FileStamp(status) }, { "targets", ToJson(installed.targets) } };
				ANPCX_CHECK(WriteFile(record, description.dump()));
			}
			if (request.lockPolicy == LockPolicy::Update)
			{
				ANPCX_CHECK(WritePins(request.lockfile, pins));
			}
			return installed;
		}

		// The file of a project's own manifest that fixes its versions; empty when none does.
		fs::path PinnedBy(const fs::path& manifest)
		{
			const auto hasBaseline = [](const Json& configuration) {
				const auto registry = configuration.is_object() ? configuration.find("default-registry") : configuration.end();
				return configuration.is_object() && (registry != configuration.end()) && registry->is_object() &&
				    registry->contains("baseline");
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

		Result<> CheckPinned(const PrepareRequest& request, const fs::path& manifest)
		{
			if ((request.lockPolicy == LockPolicy::Locked) && PinnedBy(manifest).empty())
			{
				return Fail("--locked needs a baseline in " + manifest.string() + "; add it with `anpcx lock`");
			}
			return {};
		}

		// The definitions that make CMake's own vcpkg run use the same settings.
		std::vector<std::string> NativeDefinitions(const PrepareRequest& request)
		{
			std::vector<std::string> definitions;
			for (const auto& [key, variable] :
			     { std::pair{ "triplet", TripletVariable }, std::pair{ "host-triplet", std::string_view{ "VCPKG_HOST_TRIPLET" } },
			       std::pair{ "overlay-ports", std::string_view{ "VCPKG_OVERLAY_PORTS" } },
			       std::pair{ "overlay-triplets", std::string_view{ "VCPKG_OVERLAY_TRIPLETS" } } })
			{
				const auto found = request.settings.find(key);
				if (found == request.settings.end())
				{
					continue;
				}
				std::string value;
				for (const auto& entry : found->second)
				{
					value += value.empty() ? "" : ";";
					value += std::string_view{ key }.starts_with("overlay") ? (request.root / entry).generic_string() : entry;
				}
				definitions.push_back(std::string{ variable } + "=" + value);
			}
			return definitions;
		}

		Result<PackageEnvironment> PrepareNative(const PrepareRequest& request, const ToolchainRequest& own, const fs::path& manifest)
		{
			// The user's own vcpkg setup, by -D, environment or preset, is left as it is.
			if (own.user.filename() == ToolchainName)
			{
				return PackageEnvironment{};
			}
			if (request.network == NetworkPolicy::Offline)
			{
				return Fail("--offline is not supported with vcpkg, which installs while the project configures", ErrorKind::NotImplemented);
			}
			ANPCX_CHECK(CheckSettings(request.settings));
			ANPCX_CHECK(CheckResolution(request));
			ANPCX_CHECK(CheckPinned(request, manifest));
			ANPCX_CHECK(RejectPresetToolchain(own, ToolchainName, "vcpkg.json needs vcpkg's"));
			// A preset that already uses vcpkg's toolchain keeps it.
			if (!own.presets.empty())
			{
				return PackageEnvironment{};
			}
			const auto toolchain = FindVcpkgToolchain();
			if (!toolchain)
			{
				return Fail("vcpkg.json needs vcpkg: set VCPKG_ROOT or put vcpkg on PATH, or pass --provider none");
			}
			return PackageEnvironment{ .integration =
				                           ToolchainFile{ .path = *toolchain,
				                                          .chainloadVariable = "VCPKG_CHAINLOAD_TOOLCHAIN_FILE",
				                                          .definitions = NativeDefinitions(request) } };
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
		if (HasNothingToInstall(request) || (own == nullptr))
		{
			return PackageEnvironment{};
		}
		if (const auto* const native = std::get_if<NativeManifest>(&request.source))
		{
			return PrepareNative(request, *own, native->file);
		}
		if (own->user.filename() == ToolchainName)
		{
			return Fail("anpcx.toml projects use the vcpkg that VCPKG_ROOT names; leave out CMAKE_TOOLCHAIN_FILE", ErrorKind::Usage);
		}
		ANPCX_TRY(tool, FindTool(request));
		ANPCX_TRY(installed, InstallDeclared(request, tool));
		// Manifest mode is off, or CMake would install a second time.
		return PackageEnvironment{
			.integration = ToolchainFile{ .path = tool.root / "scripts/buildsystems" / ToolchainName,
			                              .chainloadVariable = "VCPKG_CHAINLOAD_TOOLCHAIN_FILE",
			                              .definitions = { "VCPKG_MANIFEST_MODE=OFF",
			                                               "VCPKG_INSTALLED_DIR=" + installed.directory.generic_string(),
			                                               std::string{ TripletVariable } + "=" + tool.triplet } },
			.targets = std::move(installed.targets),
			.status = installed.status
		};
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
		if ((own != nullptr) && (!own->preset.empty() || (own->user.filename() == ToolchainName)))
		{
			return Fail("a preset or a toolchain of your own decides what vcpkg installs; `anpcx build` does it", ErrorKind::NotImplemented);
		}
		ANPCX_TRY(tool, FindTool(request));
		ANPCX_CHECK(CheckPinned(request, native->file));
		// Where CMake's vcpkg run looks, so that the next build finds it done.
		ANPCX_CHECK(Install(tool, native->file.parent_path(), request.buildDirectory / "vcpkg_installed", request.network));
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
			// vcpkg has no lockfile: the baseline in the project's own files is the pin.
			if (!isKeeping || PinnedBy(native->file).empty())
			{
				ANPCX_CHECK(Execute(
				    { tool.program.string(), "x-update-baseline", "--add-initial-baseline",
				      "--vcpkg-root=" + tool.root.string(), "--x-manifest-root=" + native->file.parent_path().string() },
				    "x-update-baseline"));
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
			ANPCX_TRY(baseline, CurrentBaseline(tool, directory / "baseline"));
			pins.baseline = baseline;
		}
		// Only a resolution that works is written down.
		ANPCX_TRY(text, ManifestText(std::get<DeclaredRequirements>(prepare.source).packages, pins.baseline));
		ANPCX_CHECK(WriteFile(directory / "vcpkg.json", text));
		auto arguments = InstallArguments(tool, directory, directory / "installed", prepare.network);
		arguments.emplace_back("--dry-run");
		ANPCX_CHECK(Execute(arguments, "install --dry-run"));
		ANPCX_CHECK(WritePins(prepare.lockfile, pins));
		return std::optional{ LockResult{ .lockfile = prepare.lockfile } };
	}

	bool VcpkgProvider::IsAvailable()
	{
		return FindVcpkgToolchain().has_value();
	}
}
