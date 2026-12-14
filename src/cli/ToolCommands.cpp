#include <cli/ToolCommands.h>

#include <application/BuildService.h>
#include <application/ManagedTools.h>
#include <application/Optimizer.h>
#include <application/Planner.h>
#include <application/SelfService.h>
#include <application/ToolchainService.h>
#include <composition/Registry.h>
#include <config/Manifest.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>

#include <cli/Report.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <print>
#include <set>
#include <thread>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;

		std::vector<std::string> Operands(const Options& options)
		{
			return { options.words.begin() + 1, options.words.end() };
		}

	}

	namespace
	{
		Result<Evidence> Gather(const Options& options, const Components& components, const Project& project)
		{
			ANPCX_TRY(plan, MakePlan(components, project, options.build));
			const auto isCacheInstalled = std::ranges::any_of(components.caches, [](const CacheEntry& cache) {
				return Which(cache.descriptor.executables.front()).has_value();
			});
			const auto& manifest = project.manifest;
			const auto jobs =
			    (manifest && (manifest->jobs != Jobs::Automatic)) ? manifest->jobs : options.build.configuration.jobs;
			Evidence evidence{ .isCacheWanted = plan.cache.policy == CachePolicy::Use,
				               .hasCompilerCache = plan.cache.entry != nullptr,
				               .isCMake = plan.system->descriptor.id.value == "cmake",
				               .isNinjaInstalled = Which("ninja").has_value(),
				               .isCacheOffInManifest = manifest && (manifest->cache == CachePolicy::Disabled) && isCacheInstalled,
				               .manifestGenerator = manifest ? manifest->generator : std::string{},
				               .isUnlocked = (plan.provider != nullptr) && (plan.provider->lock != nullptr) &&
				                   !fs::exists(LockfileOf(*plan.provider, project.root / "anpcx.lock")),
				               .jobs = (jobs == Jobs::Automatic) ? static_cast<long>(std::thread::hardware_concurrency()) :
				                                                   static_cast<long>(std::to_underlying(jobs)),
				               .memoryKib = PhysicalMemoryKib() };
			if (options.isBuildWanted)
			{
				ANPCX_TRY(report, Execute(components, plan));
				evidence.statistics = report.statistics;
				evidence.steps = report.steps;
				evidence.peakChildKib = report.peakChildKib;
			}
			return evidence;
		}

		Result<int>
		ApplyRecommendation(const Project& project, const std::vector<Recommendation>& recommendations, const std::string& id)
		{
			const auto found = std::ranges::find(recommendations, id, &Recommendation::id);
			if (found == recommendations.end())
			{
				return Fail("there is no recommendation " + id + " (see `anpcx optimize`)", ErrorKind::Usage);
			}
			if (!found->setting)
			{
				return Fail(id + " cannot be applied by anpcx: " + found->title, ErrorKind::NotImplemented);
			}
			const auto& [key, value] = *found->setting;
			const auto file = project.root / "anpcx.toml";
			const auto before = ReadFile(file);
			if (!before)
			{
				return Fail("there is no anpcx.toml; create one with [build] and `" + key + " = " + value + "`");
			}
			ANPCX_TRY(edited, EditBuildSetting(*before, key, value));
			ANPCX_CHECK(WriteFile(file, edited));
			std::println("set {} = {} under [build] in {}; remove that line to undo", key, value, file.string());
			return 0;
		}

		void PrintRecommendations(const std::vector<Recommendation>& recommendations, const OutputFormat format)
		{
			if (format == OutputFormat::Json)
			{
				auto list = Json::array();
				for (const auto& found : recommendations)
				{
					list.push_back(
					    { { "id", found.id },
					      { "title", found.title },
					      { "reason", found.reason },
					      { "canApply", found.setting.has_value() } });
				}
				std::println("{}", Document({ { "recommendations", list } }));
				return;
			}
			for (const auto& found : recommendations)
			{
				std::println("{} [{}{}]\n    {}", found.title, found.id, found.setting ? ", --apply" : "", found.reason);
			}
			if (recommendations.empty())
			{
				std::println("nothing stands out");
			}
		}
	}

	Result<int> OptimizeCommand(const Options& options)
	{
		if (!Operands(options).empty())
		{
			return Fail("usage: anpcx optimize [--build] [--dependencies|--memory] [--apply <id>] [--json]", ErrorKind::Usage);
		}
		const auto& components = DefaultComponents();
		ANPCX_TRY(project, FindProject(components, fs::current_path()));
		auto wanted = options;
		// Memory use is only known from a build.
		wanted.isBuildWanted = options.isBuildWanted || (options.focus == "memory") || (options.apply == "jobs-memory");
		ANPCX_TRY(evidence, Gather(wanted, components, project));
		auto recommendations = Analyze(evidence);
		if (!options.focus.empty())
		{
			const auto category = (options.focus == "memory") ? RecommendationCategory::Memory : RecommendationCategory::Dependencies;
			std::erase_if(recommendations, [&](const Recommendation& found) { return found.category != category; });
		}
		if (!options.apply.empty())
		{
			return ApplyRecommendation(project, recommendations, options.apply);
		}
		PrintRecommendations(recommendations, options.format);
		if (!wanted.isBuildWanted && (options.format == OutputFormat::Text))
		{
			std::println("`anpcx optimize --build` also measures a build");
		}
		return 0;
	}

	namespace
	{
		void Installed(const ManagedTool& tool)
		{
			std::println("{} is in {}", tool.name, ProgramDirectory(tool).string());
		}

		Result<int> ManageTools(const std::string& action, const std::vector<std::string>& operands)
		{
			if (operands.size() != ((action == "update") ? 1U : 2U))
			{
				return Fail("usage: anpcx toolchain install llvm|ninja|cmake[@version] | remove <tool>@<version> | update", ErrorKind::Usage);
			}
			if (action == "remove")
			{
				ANPCX_TRY(removed, RemoveTool(operands.back()));
				std::println("removed {}", removed.string());
				return 0;
			}
			if (action == "install")
			{
				ANPCX_TRY(installed, InstallTool(operands.back()));
				Installed(installed);
				return 0;
			}
			// The newest release of each installed tool is added; what a project pins stays.
			std::set<std::string> names;
			for (const auto& tool : ManagedInstallations()) { names.insert(tool.name.substr(0, tool.name.rfind('-'))); }
			for (const auto& name : names)
			{
				ANPCX_TRY(installed, InstallTool(name));
				Installed(installed);
			}
			if (names.empty())
			{
				std::println("anpcx installed nothing to update");
			}
			return 0;
		}

		Result<int> ShowCurrent(const Components& components)
		{
			const auto project = FindProject(components, fs::current_path());
			ANPCX_TRY(selected, ApplySelectedToolchain(components, project ? project->root : fs::current_path()));
			const auto cxx = GetEnvironment("CXX");
			if (!selected.empty())
			{
				std::println("{}", selected);
			}
			else if (!cxx.empty())
			{
				std::println("CXX={}", cxx);
			}
			else
			{
				std::println("nothing selected; the build system chooses");
			}
			return 0;
		}

		void ListToolchains(const std::vector<Toolchain>& toolchains, const OutputFormat format)
		{
			if (format == OutputFormat::Json)
			{
				auto list = Json::array();
				for (const auto& [compiler, version, cxx] : toolchains)
				{
					list.push_back({ { "compiler", compiler }, { "version", version }, { "path", cxx.string() } });
				}
				std::println("{}", Document({ { "toolchains", list } }));
				return;
			}
			for (const auto& [compiler, version, cxx] : toolchains)
			{
				std::println("{:12} {:8} {}", compiler, version, cxx.string());
			}
			if (toolchains.empty())
			{
				std::println("no compiler found");
			}
		}

		Result<int> WriteSelection(const Options& options, const Components& components, const std::string& spec, const fs::path& cxx)
		{
			const auto project = FindProject(components, fs::current_path());
			const auto file = options.isGlobal ? GlobalToolchainFile() :
			                                     ProjectToolchainFile(project ? project->root : fs::current_path());
			if (file.empty())
			{
				return Fail("there is no configuration directory for --global; set HOME");
			}
			ANPCX_CHECK(WriteFile(file, spec + "\n"));
			std::println("{} written to {}: {}", spec, file.string(), cxx.string());
			if (!GetEnvironment("CC").empty() || !GetEnvironment("CXX").empty())
			{
				std::println(stderr, "anpcx: CC or CXX is set and wins over this selection; unset both to use it");
			}
			return 0;
		}
	}

	Result<int> SelfCommand(const Options& options)
	{
		const auto operands = Operands(options);
		const std::string action = (operands.size() == 1) ? operands.front() : "";
		std::error_code error;
		const auto found = Which(options.program);
		const auto executable = fs::canonical(found.value_or(options.program), error);
		if (action == "version")
		{
			std::println("anpcx {} {}", ANPCX_VERSION, executable.string());
			return 0;
		}
		if (((action != "update") && (action != "rollback")) || (error))
		{
			return Fail("usage: anpcx self version|update [--check] [--version <v>]|rollback", ErrorKind::Usage);
		}
		if (action == "rollback")
		{
			ANPCX_TRY(restored, Rollback(executable));
			std::println("{} is the earlier anpcx again", restored.string());
			return 0;
		}
		const SelfInstallation installation{
			.executable = executable,
			.version = ANPCX_VERSION,
			.platform = ANPCX_PACKAGE_PLATFORM,
			.publicKey = ANPCX_RELEASE_KEY,
			.releases = "https://github.com/andrian-maksym-balaichuk-dev/anpcx/releases/download",
			.latest = "https://api.github.com/repos/andrian-maksym-balaichuk-dev/anpcx/releases/latest"
		};
		auto version = options.wantedVersion;
		if (version.empty())
		{
			ANPCX_TRY(latest, LatestVersion(installation));
			version = latest;
		}
		const auto isNewer = IsOlder(installation.version, version);
		if (options.isCheckOnly)
		{
			std::println(
			    "{} {}", version,
			    isNewer ? "is newer than " + installation.version : "is not newer than " + installation.version);
			return 0;
		}
		// Going back is only done when asked for by name.
		if (!isNewer && options.wantedVersion.empty())
		{
			std::println("anpcx {} is up to date", installation.version);
			return 0;
		}
		ANPCX_TRY(updated, Update(installation, version));
		std::println("{} is now anpcx {}; `anpcx self rollback` undoes it", updated.string(), version);
		return 0;
	}

	Result<int> ToolchainCommand(const Options& options)
	{
		const auto operands = Operands(options);
		const std::string action = operands.empty() ? "" : operands.front();
		if ((action == "install") || (action == "remove") || (action == "update"))
		{
			return ManageTools(action, operands);
		}
		const auto takesSpec = (action == "info") || (action == "use") || (action == "pin");
		const auto isList = (action == "list") || (action == "detect") || (action == "current");
		if ((!takesSpec && !isList) || (operands.size() != (takesSpec ? 2U : 1U)) ||
		    (options.isGlobal && (action != "use") && (action != "pin")))
		{
			return Fail("usage: anpcx toolchain list|current|info <spec>|use <spec>|pin <spec> [--global]", ErrorKind::Usage);
		}
		const auto& components = DefaultComponents();
		if (action == "current")
		{
			return ShowCurrent(components);
		}
		const auto toolchains = DiscoverToolchains(components);
		if (isList)
		{
			ListToolchains(toolchains, options.format);
			if ((action != "current") && (options.format == OutputFormat::Text))
			{
				for (const auto& tool : ManagedInstallations()) { std::println("installed by anpcx: {}", tool.name); }
			}
			return 0;
		}
		ANPCX_TRY(toolchain, SelectToolchain(toolchains, operands.back()));
		if (action == "info")
		{
			std::println(
			    "compiler {}\nversion  {}\nc++      {}\nc        {}", toolchain.compiler, toolchain.version,
			    toolchain.cxx.string(), CCompilerOf(toolchain.cxx).string());
			return 0;
		}
		// `pin` fixes the version that was found; `use` keeps what was written.
		const auto spec = (action == "pin") ? toolchain.compiler + "@" + toolchain.version : operands.back();
		return WriteSelection(options, components, spec, toolchain.cxx);
	}
}
