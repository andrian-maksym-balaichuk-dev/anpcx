#include <application/Planner.h>

#include <artifact/Cache.h>
#include <build/Definition.h>
#include <core/Hash.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>
#include <registry/Registry.h>

#include <algorithm>
#include <optional>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		constexpr std::size_t EnvironmentLength{ 8 };

		bool IsBuildSystem(const SystemEntry& system)
		{
			return !system.descriptor.traits.Has(SystemTrait::SingleFile);
		}

		bool Fits(const SystemEntry& system, const Project& project)
		{
			const auto& markers = system.descriptor.markers;
			return IsBuildSystem(system) &&
			    (std::ranges::any_of(markers, [&](const std::string_view file) { return project.Has(file); }) ||
			     (project.IsGenerated() && system.descriptor.traits.Has(SystemTrait::GeneratedProject)));
		}

		const ProviderEntry* FirstWith(const Components& components, const ProviderTrait trait)
		{
			const auto found = std::ranges::find_if(components.providers, [=](const ProviderEntry& entry) {
				return entry.descriptor.traits.Has(trait);
			});
			return (found == components.providers.end()) ? nullptr : &*found;
		}

		Result<const ProviderEntry*> Named(const Components& components, const std::string& id)
		{
			if (const auto* const provider = FindById(components.providers, id))
			{
				return provider;
			}
			return Fail("--provider is " + Choices(components.providers, [](const auto&) { return true; }), ErrorKind::Usage);
		}

		// Combinations that no system or provider should have to check itself.
		Result<> CheckOptions(const SystemEntry& system, const BuildOptions& options)
		{
			const auto& descriptor = system.descriptor;
			if (!options.preset.empty() && !IsValidName(options.preset))
			{
				return Fail("invalid preset name", ErrorKind::Usage);
			}
			const auto& generator = options.components.generator;
			const auto isRegistered = std::ranges::any_of(descriptor.generators, [&](const GeneratorBinding& binding) {
				return binding.name == generator;
			});
			const auto isForeignPreset = !options.preset.empty() && !descriptor.traits.Has(SystemTrait::Presets);
			const auto isForeignGenerator = !generator.empty() && !isRegistered && !descriptor.traits.Has(SystemTrait::AnyGenerator);
			if (!isForeignPreset && !isForeignGenerator)
			{
				return {};
			}
			const auto only =
			    descriptor.generators.empty() ? std::string_view{ "default" } : descriptor.generators.front().name;
			return Fail(std::string{ descriptor.name } + " builds take no --preset and only the " + std::string{ only } + " generator", ErrorKind::Usage);
		}

		// "vcpkg works with CMake only"
		std::string Incompatibility(const Components& components, const ProviderEntry& provider)
		{
			std::string usable;
			for (const auto& system : components.systems)
			{
				if (provider.descriptor.produces.Has(system.descriptor.consumes))
				{
					usable += usable.empty() ? "" : " and ";
					usable += system.descriptor.name;
				}
			}
			return std::string{ provider.descriptor.name } + " works with " + usable + " only";
		}

		// Asking runs the compiler, so the answer is kept for as long as the compiler stays the same.
		Result<const CompilerEntry*>
		IdentifyCompiler(const Components& components, const fs::path& program, const std::string& stamp, const Language language)
		{
			const auto record =
			    CacheRoot() / "compilers" / Sha256("anpcx compiler 1" + stamp + ((language == Language::C) ? "c" : "c++"));
			if (const auto id = ReadFile(record))
			{
				if (const auto* const known = FindById(components.compilers, *id))
				{
					return known;
				}
			}
			ANPCX_TRY(answer, CompilerMacros(program, language));
			const auto found = std::ranges::find_if(components.compilers, [&](const CompilerEntry& entry) {
				return (entry.driver == answer.driver) && entry.identifies(answer.macros);
			});
			if (found == components.compilers.end())
			{
				return Fail(program.string() + " is not GCC, Clang, Apple Clang or MSVC; set CC or CXX to one of them", ErrorKind::NotImplemented);
			}
			// A record that cannot be written only costs the question again.
			std::error_code error;
			fs::create_directories(record.parent_path(), error);
			[[maybe_unused]] const auto recorded = WriteFile(record, std::string{ found->descriptor.id.value });
			return &*found;
		}

		Result<CompilerSelection> FindCompiler(const Components& components, const fs::path& source)
		{
			const auto language = (source.extension() == ".c") ? Language::C : Language::Cxx;
			const auto names = CompilerNames(components, language);
			const auto first = [](const std::vector<std::string>& wanted) -> std::optional<fs::path> {
				for (const auto& name : wanted)
				{
					if (auto program = Which(name))
					{
						return program;
					}
				}
				return std::nullopt;
			};
			auto program = first(names);
			if (!program)
			{
				UseInstalledToolchain();
				program = first(CompilerNames(components, language));
			}
			if (!program)
			{
				return Fail("compiler not found: " + names.front());
			}
			auto stamp = CompilerStamp(*program);
			ANPCX_TRY(entry, IdentifyCompiler(components, *program, stamp, language));
			return CompilerSelection{ .entry = entry, .program = std::move(*program), .stamp = std::move(stamp) };
		}

		// Reads the source once, for the plan and the build alike.
		Result<Manifest> ReadSource(SingleFile& source)
		{
			std::error_code error;
			source.readAt = fs::file_time_type::clock::now();
			const auto path = fs::canonical(source.file, error);
			auto content = ReadFile(path);
			if (error || !content)
			{
				return Fail("no such file: " + source.file.string());
			}
			source.file = path;
			for (auto& other : source.others)
			{
				other = fs::canonical(other, error);
				if (error)
				{
					return Fail("no such file among the other sources of " + source.file.string());
				}
			}
			source.content = std::move(*content);
			ANPCX_TRY(metadata, ParseScriptMetadata(source.content));
			ANPCX_CHECK(ResolveSettings(metadata, path.parent_path()));
			source.dependencies = metadata.dependencies;
			source.providers = metadata.providers;
			source.standard = metadata.standard;
			return metadata;
		}

		std::optional<RegisteredGenerator> Installed(const Components& components, const GeneratorBinding& binding)
		{
			const auto* const entry = FindById(components.generators, binding.id.value);
			if (entry == nullptr)
			{
				return std::nullopt;
			}
			auto program = Which(entry->descriptor.executables.front());
			if (!program)
			{
				return std::nullopt;
			}
			return RegisteredGenerator{ .entry = entry, .name = binding.name, .program = std::move(*program) };
		}

		// Writes down why, when `why` asked.
		void Because(std::string* const reason, const std::initializer_list<std::string_view> parts)
		{
			if (reason != nullptr)
			{
				for (const auto part : parts) { reason->append(part); }
			}
		}

		GeneratorSelection
		SelectGenerator(const Components& components, const SystemEntry& system, const BuildOptions& options, std::string* const reason)
		{
			const auto& chosen = options.components.generator;
			const auto& descriptor = system.descriptor;
			if (!chosen.empty())
			{
				Because(reason, { "named on the command line or in anpcx.toml" });
				for (const auto& binding : descriptor.generators)
				{
					if (binding.name == chosen)
					{
						if (auto found = Installed(components, binding))
						{
							return std::move(*found);
						}
					}
				}
				return NativeGenerator{ .name = chosen };
			}
			const auto isFromEnvironment = !descriptor.generatorVariable.empty() &&
			    !GetEnvironment(std::string{ descriptor.generatorVariable }).empty();
			if (!options.preset.empty() || isFromEnvironment)
			{
				if (isFromEnvironment)
				{
					Because(reason, { descriptor.generatorVariable, " is set" });
				}
				else
				{
					Because(reason, { "the preset decides" });
				}
				return DelegatedGenerator{};
			}
			for (const auto& binding : descriptor.generators)
			{
				if (binding.preference == GeneratorPreference::Automatic)
				{
					if (auto found = Installed(components, binding))
					{
						Because(reason, { "installed, and the first one ", descriptor.name, " prefers" });
						return std::move(*found);
					}
				}
			}
			Because(reason, { "no preferred generator is installed; ", descriptor.name, " chooses" });
			return DelegatedGenerator{};
		}

		Result<CacheSelection> SelectCache(const Components& components, const CachePolicy manifest, const BuildOptions& options)
		{
			const auto isAllowed = (options.policies.compilerCache == CachePolicy::Use) && (manifest == CachePolicy::Use);
			CacheSelection selection{ .isExplicit = !options.components.cache.empty(),
				                      .policy = isAllowed ? CachePolicy::Use : CachePolicy::Disabled };
			for (auto i = std::size_t{ 0 }; isAllowed && (selection.entry == nullptr) && (i < components.caches.size()); ++i)
			{
				if (!options.components.cache.empty() && (options.components.cache != components.caches[i].descriptor.id.value))
				{
					continue;
				}
				if (options.components.cache.empty() && components.caches[i].isExplicitOnly)
				{
					continue;
				}
				if (auto program = Which(components.caches[i].descriptor.executables.front()))
				{
					selection.entry = &components.caches[i];
					selection.program = std::move(*program);
				}
			}
			if (!options.components.cache.empty() && (selection.entry == nullptr))
			{
				return Fail(
				    isAllowed ? "compiler cache is unknown or not installed: " + options.components.cache :
				                "--compiler-cache conflicts with disabled caching",
				    ErrorKind::Usage);
			}
			return selection;
		}

		bool HasDemands(const BuildPolicies& policies)
		{
			return (policies.network == NetworkPolicy::Offline) || (policies.lock == LockPolicy::Locked) ||
			    (policies.reuse == ReusePolicy::Refresh);
		}

		// What the user demands of a build must hold however the provider was chosen.
		Result<> CheckPolicies(const ProviderEntry& provider, const BuildPolicies& policies)
		{
			const auto& traits = provider.descriptor.traits;
			std::string_view refused;
			if ((policies.network == NetworkPolicy::Offline) && !traits.Has(ProviderTrait::Offline))
			{
				refused = "--offline";
			}
			if ((policies.lock == LockPolicy::Locked) && (provider.lock == nullptr))
			{
				refused = "--locked";
			}
			if ((policies.reuse == ReusePolicy::Refresh) && !traits.Has(ProviderTrait::Refresh))
			{
				refused = "--refresh";
			}
			if (refused.empty())
			{
				return {};
			}
			return Fail(
			    { .message = std::string{ refused } + " is not supported with " + std::string{ provider.descriptor.name },
			      .kind = ErrorKind::NotImplemented,
			      .code = "incompatible-components" });
		}

		// Registration order is the documented preference; the other candidates are named.
		void NoteOthers(const Components& components, const Project& project, const BuildOptions& options, BuildPlan& plan)
		{
			if (project.IsGenerated())
			{
				return;
			}
			const auto add = [&](const std::string_view marker, const std::string_view option, const std::string_view id) {
				plan.notes.push_back(
				    std::string{ marker } + " is also here; " + std::string{ option } + " " + std::string{ id } + " chooses it");
			};
			for (const auto& system : components.systems)
			{
				if (options.components.system.empty() && (&system != plan.system) && Fits(system, project))
				{
					add(system.descriptor.markers.front(), "--system", system.descriptor.id.value);
				}
			}
			for (const auto& provider : components.providers)
			{
				if (options.components.provider.empty() && (plan.provider != nullptr) && (&provider != plan.provider) &&
				    HasMarker(project.root, provider.descriptor.markers) &&
				    provider.descriptor.produces.Has(plan.system->descriptor.consumes))
				{
					add(provider.descriptor.markers.front(), "--provider", provider.descriptor.id.value);
				}
			}
		}

		// Nothing is written for a build whose tools are missing.
		Result<> CheckTools(const Components& components, const SystemEntry& system)
		{
			const auto& descriptor = system.descriptor;
			const auto isAnyEnough = descriptor.traits.Has(SystemTrait::AnyExecutable) &&
			    std::ranges::any_of(descriptor.executables,
			                        [](const std::string_view program) { return Which(program).has_value(); });
			for (const auto program : descriptor.executables)
			{
				if (!isAnyEnough && !Which(program))
				{
					return Fail({ .message = std::string{ program } + " not found on PATH", .code = "tool-not-found" });
				}
			}
			// A system that takes only registered generators needs one of them.
			if (descriptor.traits.Has(SystemTrait::AnyGenerator) || descriptor.generators.empty() ||
			    std::ranges::any_of(descriptor.generators, [&](const GeneratorBinding& binding) {
				    const auto* const entry = FindById(components.generators, binding.id.value);
				    return (entry != nullptr) && Which(entry->descriptor.executables.front()).has_value();
			    }))
			{
				return {};
			}
			const auto* const first = FindById(components.generators, descriptor.generators.front().id.value);
			return Fail({ .message = std::string{ first->descriptor.executables.front() } + " not found on PATH", .code = "tool-not-found" });
		}

		// Dependencies are never dropped silently: leaving them out takes `--provider none`.
		Result<> ChooseProvider(const Components& components, const Project& project, const BuildOptions& options, BuildPlan& plan)
		{
			if (options.components.provider == NoProvider)
			{
				ANPCX_CHECK(CheckDelegatedPolicies(options.policies));
				plan.notes.emplace_back("--provider none: dependencies are left to the build");
				return {};
			}
			const auto isDeclared = project.manifest && !project.manifest->dependencies.empty();
			if (isDeclared && (project.dependencies == DependencyOwner::Provider))
			{
				plan.notes.emplace_back("[dependencies] of anpcx.toml are not used; dependencies = \"anpcx\" in [package] installs them");
			}
			for (const auto& entry : components.providers)
			{
				if (project.IsGenerated() && (project.dependencies == DependencyOwner::Anpcx) &&
				    HasMarker(project.root, entry.descriptor.markers))
				{
					plan.notes.push_back(std::string{ entry.descriptor.manifestName } + " is not used; dependencies = \"provider\" in [package] takes it");
				}
			}
			ANPCX_TRY(provider, SelectProvider(components, project, options.components.provider));
			if (provider == nullptr)
			{
				return {};
			}
			const auto& descriptor = provider->descriptor;
			if ((project.dependencies == DependencyOwner::Anpcx) && !descriptor.traits.Has(ProviderTrait::Requirements))
			{
				const auto* const usable = FirstWith(components, ProviderTrait::Requirements);
				return Fail(
				    "anpcx.toml projects get dependencies from " +
				        std::string{ (usable != nullptr) ? usable->descriptor.name : "no provider" } + " only",
				    ErrorKind::NotImplemented);
			}
			const auto consumes = plan.system->descriptor.consumes;
			if ((project.dependencies == DependencyOwner::Provider) && descriptor.traits.Has(ProviderTrait::NativeNeedsToolchain) &&
			    (consumes != IntegrationKind::Toolchain) && HasMarker(project.root, descriptor.markers))
			{
				const std::string manifest{ descriptor.manifestName };
				auto message = manifest + " is used with CMake only; declare the dependencies in anpcx.toml for " +
				    std::string{ plan.system->descriptor.name };
				if (options.components.provider.empty())
				{
					message += ", or --provider none leaves " + manifest + " to the build";
				}
				return Fail({ .message = message, .kind = ErrorKind::NotImplemented, .code = "incompatible-components" });
			}
			if (descriptor.produces.Has(consumes))
			{
				ANPCX_CHECK(CheckPolicies(*provider, options.policies));
				plan.provider = provider;
				return {};
			}
			const auto other = std::ranges::find_if(components.providers, [&](const ProviderEntry& entry) {
				return entry.descriptor.produces.Has(consumes);
			});
			auto message = Incompatibility(components, *provider);
			if (other != components.providers.end())
			{
				message += "; use --provider " + std::string{ other->descriptor.id.value } + " with " +
				    std::string{ plan.system->descriptor.name };
			}
			if (options.components.provider.empty())
			{
				message += "; --provider none leaves " + std::string{ descriptor.manifestName } + " to the build";
			}
			return Fail({ .message = message, .kind = ErrorKind::NotImplemented, .code = "incompatible-components" });
		}
	}

	namespace
	{
		// Every component takes env plus its registered settings.
		template <class Entry>
		Result<>
		CheckToolTable(const std::span<const Entry> entries, const std::string_view category, const std::string_view id, const ProviderSettings& settings)
		{
			const auto* const entry = FindById(entries, id);
			if (entry == nullptr)
			{
				return Fail(std::format("anpcx.toml: [{}.{}] is not one of {}", category, id, Choices(entries, [](const auto&) {
					                        return true;
				                        })));
			}
			const auto isText = [](const auto& item) { return item.is_string(); };
			for (const auto& [key, value] : settings.items())
			{
				const auto isEnvironment = key == "env";
				if (!isEnvironment && !std::ranges::contains(entry->descriptor.settings, key))
				{
					return Fail(std::format("anpcx.toml: [{}.{}] has no setting '{}'", category, id, key));
				}
				if (!isEnvironment && (key != "args"))
				{
					if (!value.is_boolean())
					{
						return Fail(std::format("anpcx.toml: [{}.{}] {} takes true or false", category, id, key));
					}
					continue;
				}
				if ((isEnvironment ? !value.is_object() : !value.is_array()) || !std::ranges::all_of(value, isText))
				{
					return Fail(std::format("anpcx.toml: [{}.{}] {} takes strings", category, id, key));
				}
			}
			return {};
		}

		// A setting for a provider that does not exist would be ignored silently.
		Result<> CheckProviderTables(const Components& components, const Manifest& manifest)
		{
			for (const auto& [section, settings] : manifest.tools)
			{
				const std::string_view name{ section };
				const auto category = name.substr(0, name.find('.'));
				const auto id = name.substr(name.find('.') + 1);
				ANPCX_CHECK(
				    (category == "systems")        ? CheckToolTable(components.systems, category, id, settings) :
				        (category == "generators") ? CheckToolTable(components.generators, category, id, settings) :
				        (category == "caches")     ? CheckToolTable(components.caches, category, id, settings) :
				        (category == "compilers")  ? CheckToolTable(components.compilers, category, id, settings) :
				                                     CheckToolTable(components.tools, category, id, settings));
			}
			for (const auto& [id, settings] : manifest.providers)
			{
				if (FindById(components.providers, id) == nullptr)
				{
					return Fail(
					    "anpcx.toml: [providers." + id + "] is not one of " +
					    Choices(components.providers, [](const auto&) { return true; }));
				}
			}
			return {};
		}

		// The command line and the environment win over anpcx.toml.
		BuildOptions WithManifest(const Components& components, const Project& project, BuildOptions options)
		{
			if (!project.manifest)
			{
				return options;
			}
			const auto& manifest = *project.manifest;
			auto& chosen = options.components;
			chosen.provider = chosen.provider.empty() ? manifest.provider : chosen.provider;
			chosen.system = chosen.system.empty() ? manifest.system : chosen.system;
			auto& resolution = options.policies.resolution;
			resolution = (resolution == ResolutionMode::Unspecified) ? manifest.resolution : resolution;
			const auto system = SelectSystem(components, project, chosen.system);
			// A preset and a directory the user configured have a generator of their own.
			if (!system || !chosen.generator.empty() || !options.preset.empty() || !options.buildDirectory.empty())
			{
				return options;
			}
			const auto& descriptor = (*system)->descriptor;
			if (descriptor.generatorVariable.empty() || GetEnvironment(std::string{ descriptor.generatorVariable }).empty())
			{
				chosen.generator = manifest.generator;
			}
			for (const auto& binding : descriptor.generators)
			{
				if (binding.id.value == chosen.generator)
				{
					chosen.generator = binding.name;
				}
			}
			return options;
		}
	}

	Result<Project> FindProject(const Components& components, const fs::path& from, const BuildOwner asked)
	{
		std::vector<std::string_view> buildFiles;
		for (const auto& system : components.systems)
		{
			buildFiles.insert(buildFiles.end(), system.descriptor.markers.begin(), system.descriptor.markers.end());
		}
		return FindProject(from, buildFiles, asked);
	}

	Result<const SystemEntry*> SelectSystem(const Components& components, const Project& project, const std::string& system)
	{
		if (system.empty())
		{
			const auto found =
			    std::ranges::find_if(components.systems, [&](const SystemEntry& entry) { return Fits(entry, project); });
			if (found == components.systems.end())
			{
				return Fail("there is no build file here");
			}
			return &*found;
		}
		const auto* const entry = FindById(components.systems, system);
		if ((entry == nullptr) || !IsBuildSystem(*entry))
		{
			return Fail("--system is " + Choices(components.systems, IsBuildSystem), ErrorKind::Usage);
		}
		if (!Fits(*entry, project))
		{
			return Fail("there is no " + std::string{ entry->descriptor.markers.front() } + " here");
		}
		return entry;
	}

	Result<> CheckDelegatedPolicies(const BuildPolicies& policies)
	{
		if (!HasDemands(policies))
		{
			return {};
		}
		return Fail("--offline, --locked and --refresh cannot be guaranteed for dependencies left to the build", ErrorKind::NotImplemented);
	}

	Result<> CheckBuildType(const ProviderEntry& provider, const BuildOptions& options, const PackageNeeds& needs)
	{
		if (needs.buildTypeProblem.empty() || (options.configuration.buildType != BuildType::Default) ||
		    !provider.descriptor.traits.Has(ProviderTrait::NeedsBuildType))
		{
			return {};
		}
		return Fail(needs.buildTypeProblem + "; pass --debug or --release so that the dependencies match", ErrorKind::NotImplemented);
	}

	Result<const ProviderEntry*> SelectProvider(const Components& components, const Project& project, const std::string& provider)
	{
		if (provider == NoProvider)
		{
			return nullptr;
		}
		if (provider.empty())
		{
			// The dependencies of anpcx.toml are installed, whatever else lies beside it.
			if (project.dependencies == DependencyOwner::Anpcx)
			{
				return FirstWith(components, ProviderTrait::Requirements);
			}
			const auto found = std::ranges::find_if(components.providers, [&](const ProviderEntry& entry) {
				return HasMarker(project.root, entry.descriptor.markers);
			});
			return (found == components.providers.end()) ? nullptr : &*found;
		}
		ANPCX_TRY(chosen, Named(components, provider));
		const auto isFromManifest = (project.dependencies == DependencyOwner::Anpcx) &&
		    chosen->descriptor.traits.Has(ProviderTrait::Requirements);
		if (!HasMarker(project.root, chosen->descriptor.markers) && !isFromManifest)
		{
			return Fail("there is no " + std::string{ chosen->descriptor.manifestName } + " here");
		}
		return chosen;
	}

	BuildType ResolveBuildType(const Project& project, const ProviderEntry* const provider, const BuildType chosen)
	{
		if (chosen != BuildType::Default)
		{
			return chosen;
		}
		if (project.IsGenerated())
		{
			return BuildType::Debug;
		}
		// Such packages need a build type to link against.
		const auto isDeclared = (project.dependencies == DependencyOwner::Anpcx) && project.manifest &&
		    !project.manifest->dependencies.empty();
		const auto needsOne = (provider != nullptr) && provider->descriptor.traits.Has(ProviderTrait::NeedsBuildType) &&
		    (isDeclared || HasMarker(project.root, provider->descriptor.markers));
		return needsOne ? BuildType::Release : BuildType::Default;
	}

	// anpcx.lock stays with whoever wrote it; another provider's resolution goes beside it.
	fs::path LockfileOf(const ProviderEntry& provider, const fs::path& shared)
	{
		if (shared.empty() || (provider.ownsLockfile == nullptr))
		{
			return shared;
		}
		auto own = shared.parent_path() / ("anpcx." + std::string{ provider.descriptor.id.value } + ".lock");
		std::error_code error;
		if (fs::exists(own, error))
		{
			return own;
		}
		const auto text = ReadFile(shared);
		return (!text || provider.ownsLockfile(*text)) ? shared : own;
	}

	PrepareRequest
	MakePrepareRequest(const BuildSource& source, const ProviderEntry& provider, const BuildOptions& options, const PackageNeeds& needs)
	{
		const auto* const project = ProjectOf(source);
		const auto chosen = options.configuration.buildType;
		const auto fallback = (project != nullptr) ? BuildType::Release : BuildType::Debug;
		const auto declared = (needs.declaredBuildType == BuildType::Default) ? fallback : needs.declaredBuildType;
		const auto buildType = (chosen == BuildType::Default) ? declared : chosen;

		PrepareRequest request{ .source = DeclaredRequirements{ .packages = needs.requirements },
			                    .root = (project != nullptr) ? project->root : fs::path{},
			                    .buildDirectory = needs.buildDirectory,
			                    .directory = needs.directory,
			                    .output = needs.directory / "deps" / provider.descriptor.id.value / ToString(buildType),
			                    .lockfile = LockfileOf(provider, needs.lockfile),
			                    .buildType = buildType,
			                    .standard = needs.standard,
			                    .integration = needs.integration,
			                    .selection = options.components.provider.empty() ? SelectionMode::Automatic : SelectionMode::Explicit,
			                    .lockPolicy = options.policies.lock,
			                    .network = options.policies.network,
			                    .reuse = options.policies.reuse,
			                    .resolution = options.policies.resolution };
		if (const auto own = needs.settings.find(std::string{ provider.descriptor.id.value }); own != needs.settings.end())
		{
			request.settings = own->second;
		}
		// An existing project's own manifest is authoritative; markers are in ascending precedence.
		if ((project != nullptr) && (project->dependencies == DependencyOwner::Provider))
		{
			for (const auto marker : provider.descriptor.markers)
			{
				if (std::filesystem::exists(project->root / marker))
				{
					request.source = NativeManifest{ .file = project->root / marker };
				}
			}
		}
		return request;
	}

	namespace
	{
		// Where a value came from, before anpcx.toml was merged into the options.
		std::string Origin(const bool isAsked, const bool isInManifest, const std::string_view otherwise)
		{
			if (isAsked)
			{
				return "named on the command line";
			}
			return isInManifest ? std::string{ "set in anpcx.toml" } : std::string{ otherwise };
		}

		void RecordComponents(const Project& project, const BuildOptions& asked, BuildPlan& plan)
		{
			const auto& manifest = project.manifest;
			const auto isNative = project.IsGenerated();
			const auto isOurs = project.dependencies == DependencyOwner::Anpcx;
			std::string mode{ "hybrid" };
			if (isNative == isOurs)
			{
				mode = isNative ? "native" : "legacy";
			}
			plan.decisions.push_back(
			    { .subject = "project mode",
			      .value = mode,
			      .reason = std::string{ isNative ? "anpcx.toml describes the build" : "the project's build files describe the build" } +
			          (isOurs ? ", anpcx.toml the dependencies" : ", the provider's manifest the dependencies") });
			plan.decisions.push_back(
			    { .subject = "build system",
			      .value = std::string{ plan.system->descriptor.name },
			      .reason = Origin(
			          !asked.components.system.empty(), manifest && !manifest->system.empty(),
			          "its build file is in " + project.root.string()) });
			plan.decisions.push_back(
			    { .subject = "provider",
			      .value = (plan.provider == nullptr) ? "none" : std::string{ plan.provider->descriptor.name },
			      .reason = Origin(
			          !asked.components.provider.empty(), manifest && !manifest->provider.empty(),
			          (plan.provider == nullptr) ? "no dependency manifest was found" : "detected from the project's files") });
		}

		// The generator and the compiler cache.
		void RecordTools(const CachePolicy manifestCache, std::string generatorReason, BuildPlan& plan)
		{
			std::string generator{ "chosen by the build system" };
			if (const auto* const registered = std::get_if<RegisteredGenerator>(&plan.generator))
			{
				generator = registered->name;
			}
			else if (const auto* const native = std::get_if<NativeGenerator>(&plan.generator))
			{
				generator = native->name;
			}
			plan.decisions.push_back({ .subject = "generator", .value = std::move(generator), .reason = std::move(generatorReason) });
			std::string why{ "the first compiler cache found on PATH" };
			if (plan.cache.policy == CachePolicy::Disabled)
			{
				why = (manifestCache == CachePolicy::Disabled) ? "cache = false in anpcx.toml" : "--no-cache";
			}
			else if (!plan.options.components.cache.empty())
			{
				why = "--compiler-cache";
			}
			else if (plan.cache.entry == nullptr)
			{
				why = "none is installed";
			}
			plan.decisions.push_back(
			    { .subject = "compiler cache",
			      .value = (plan.cache.entry == nullptr) ? "none" : std::string{ plan.cache.entry->descriptor.id.value },
			      .reason = std::move(why) });
		}

		void RecordBuildType(const Project& project, const BuildOptions& asked, BuildPlan& plan)
		{
			const auto type = plan.options.configuration.buildType;
			plan.decisions.push_back(
			    { .subject = "build type",
			      .value = (type == BuildType::Default) ? "the build system's default" : std::string{ ToString(type) },
			      .reason = Origin(
			          asked.configuration.buildType != BuildType::Default,
			          project.manifest && (project.manifest->buildType != BuildType::Default),
			          asked.preset.empty() ? "the default for this kind of project" : "the preset decides") });
		}
	}

	namespace
	{
		// The installation behind a compiler name, so that "clang" and its full path are one environment. Content
		// is left out: an upgrade in place is the configure record's to notice.
		std::string Installation(const std::string& name)
		{
			const auto found = Which(name);
			std::error_code error;
			const auto canonical = found ? fs::canonical(*found, error) : fs::path{};
			return (found && !error) ? canonical.string() : name;
		}

		// What a build's environment is made of. Sources, build targets and plain definitions are not part of it.
		std::string Identity(const BuildPlan& plan)
		{
			const auto& options = plan.options;
			const auto& project = *ProjectOf(plan.source);
			std::string identity;
			const auto add = [&](const std::string_view name, const std::string_view value) {
				if (!value.empty())
				{
					identity.append(name).append("=").append(value).append("\n");
				}
			};
			add("mode", (project.IsGenerated() && !project.markers.empty()) ? "native" : "");
			if (project.manifest)
			{
				for (const auto& [section, settings] : project.manifest->tools)
				{
					// A tool's table is for `anpcx <tool>` only; no build reads it.
					if (!section.starts_with("tools."))
					{
						add(section, Sha256(settings.dump()));
					}
				}
			}
			for (const auto& [variable, fallback] : { std::pair{ "CC", "cc" }, std::pair{ "CXX", "c++" } })
			{
				const auto named = GetEnvironment(variable);
				add(variable, Installation(named.empty() ? std::string{ fallback } : named));
			}
			for (const auto name : plan.system->descriptor.targetDefinitions)
			{
				add(name, DefinedValue(options, name).value_or(""));
				add(name, GetEnvironment(std::string{ name }));
			}
			for (const auto* const variable : { "SDKROOT", "DEVELOPER_DIR" })
			{
				add(variable, GetEnvironment(variable));
			}
			if (plan.provider == nullptr)
			{
				return identity;
			}
			const auto& descriptor = plan.provider->descriptor;
			add("provider", descriptor.id.value);
			for (const auto name : descriptor.buildVariables) { add(name, GetEnvironment(std::string{ name })); }
			if (!project.manifest)
			{
				return identity;
			}
			if (const auto own = project.manifest->providers.find(std::string{ descriptor.id.value });
			    own != project.manifest->providers.end())
			{
				add("providers", Sha256(own->second.dump()));
			}
			return identity;
		}

		// The first environment of a project keeps the plain directories; every other one gets a suffix.
		void NameEnvironment(const Project& project, BuildPlan& plan)
		{
			auto& options = plan.options;
			options.identity = Identity(plan);
			const auto first = ReadFile(project.state / "environment");
			if (first && (*first != options.identity))
			{
				options.environment = "-" + Sha256(options.identity).substr(0, EnvironmentLength);
			}
		}
	}

	Result<> RecordEnvironment(const Project& project, const BuildOptions& options)
	{
		const auto file = project.state / "environment";
		std::error_code error;
		return fs::exists(file, error) ? Result<>{} : WriteFile(file, options.identity);
	}

	namespace
	{
		Result<BuildPlan> ResolveIn(const Components& components, const Project& project, const BuildOptions& asked)
		{
			if (project.manifest)
			{
				ANPCX_CHECK(CheckProviderTables(components, *project.manifest));
			}
			const auto options = WithManifest(components, project, asked);
			ANPCX_TRY(system, SelectSystem(components, project, options.components.system));
			ANPCX_CHECK(CheckOptions(*system, options));
			BuildPlan plan{ .source = project.IsGenerated() ? BuildSource{ GeneratedProject{ .project = project } } :
				                                              BuildSource{ ExistingProject{ .project = project } },
				            .system = system,
				            .options = options };
			ANPCX_CHECK(ChooseProvider(components, project, options, plan));
			NameEnvironment(project, plan);
			// Refused here, before anything is written.
			const auto needs =
			    (system->describePackages != nullptr) ? system->describePackages(project, plan.options) : PackageNeeds{};
			if (!needs.buildTypeConflict.empty())
			{
				return Fail(needs.buildTypeConflict, ErrorKind::Usage);
			}
			if (plan.provider != nullptr)
			{
				ANPCX_CHECK(CheckBuildType(*plan.provider, options, needs));
			}
			NoteOthers(components, project, options, plan);
			if (asked.isExplaining)
			{
				RecordComponents(project, asked, plan);
			}
			// A preset says its own build type, unless the user says otherwise.
			if (options.preset.empty() || project.IsGenerated())
			{
				auto type = options.configuration.buildType;
				type = (type == BuildType::Default) ? needs.declaredBuildType : type;
				const auto isDeclared = !needs.buildTypeProblem.empty() || !project.manifest;
				type = ((type == BuildType::Default) && !isDeclared) ? project.manifest->buildType : type;
				plan.options.configuration.buildType = ResolveBuildType(project, plan.provider, type);
			}
			plan.options.configuration.isTypeInferred = options.configuration.buildType == BuildType::Default;
			if (asked.isExplaining)
			{
				RecordBuildType(project, asked, plan);
			}
			return plan;
		}
	}

	namespace
	{
		// The project with its environment laid over anpcx.toml, so that everything after sees one manifest.
		Result<Project> InEnvironment(Project project, const std::string& name)
		{
			if (project.manifest)
			{
				ANPCX_CHECK(UseEnvironment(*project.manifest, name));
			}
			else if (!name.empty())
			{
				return Fail("--env needs an anpcx.toml with [environments.<name>]", ErrorKind::Usage);
			}
			return project;
		}
	}

	Result<BuildPlan> Resolve(const Components& components, const Project& project, const BuildOptions& asked)
	{
		if (!project.manifest && asked.environmentName.empty())
		{
			return ResolveIn(components, project, asked);
		}
		ANPCX_TRY(laid, InEnvironment(project, asked.environmentName));
		return ResolveIn(components, laid, asked);
	}

	std::vector<std::string> CompilerNames(const Components& components, const Language language)
	{
		const auto isC = language == Language::C;
		if (const auto chosen = GetEnvironment(isC ? "CC" : "CXX"); !chosen.empty())
		{
			return { chosen };
		}
		std::vector<std::string> names{ isC ? "cc" : "c++" };
		for (const auto& compiler : components.compilers)
		{
			// LLVM installs a clang-cl everywhere, but it cannot link without Windows.
			if (SupportOn(CurrentHost(), compiler.descriptor.support) == SupportLevel::Unsupported)
			{
				continue;
			}
			const auto own = isC ? compiler.cExecutables : compiler.descriptor.executables;
			names.insert(names.end(), own.begin(), own.end());
		}
		return names;
	}

	void EnsureCompiler(const Components& components, const Language language)
	{
		const auto isFound = [](const std::string& name) { return Which(name).has_value(); };
		if (std::ranges::none_of(CompilerNames(components, language), isFound))
		{
			UseInstalledToolchain();
		}
	}

	namespace
	{
		// Puts [<category>.<id>] env in this process's environment, so that every tool anpcx starts sees it.
		void ApplyToolTable(const Manifest& manifest, const std::string_view category, const std::string_view id, BuildOptions* const options)
		{
			const auto found = manifest.tools.find(std::format("{}.{}", category, id));
			if (found == manifest.tools.end())
			{
				return;
			}
			const auto variables = found->second.value("env", ProviderSettings::object());
			for (const auto& [name, value] : variables.items())
			{
				SetEnvironment(name, value.template get<std::string>());
			}
			if (options != nullptr)
			{
				for (const auto& argument : found->second.value("args", ProviderSettings::array()))
				{
					options->systemArguments.push_back(argument.template get<std::string>());
				}
			}
		}

		// The tables of what this build uses.
		void ApplyToolTables(const Components& components, const Manifest& manifest, BuildPlan& plan)
		{
			ApplyToolTable(manifest, "systems", plan.system->descriptor.id.value, &plan.options);
			if (const auto* const generator = std::get_if<RegisteredGenerator>(&plan.generator))
			{
				for (const auto& entry : components.generators)
				{
					if (entry.descriptor.name == generator->name)
					{
						ApplyToolTable(manifest, "generators", entry.descriptor.id.value, nullptr);
					}
				}
			}
			if (plan.cache.entry != nullptr)
			{
				ApplyToolTable(manifest, "caches", plan.cache.entry->descriptor.id.value, nullptr);
			}
			// Names are shared (`c++`, `clang++`), so the compiler is asked which it is, only when a table needs that.
			const auto isForCompiler = [](const auto& table) { return table.first.starts_with("compilers."); };
			if (std::ranges::any_of(manifest.tools, isForCompiler))
			{
				// One that cannot be told is reported by the build itself.
				if (plan.compiler.entry != nullptr)
				{
					ApplyToolTable(manifest, "compilers", plan.compiler.entry->descriptor.id.value, nullptr);
				}
				else if (const auto selected = FindCompiler(components, "main.cpp"))
				{
					ApplyToolTable(manifest, "compilers", selected->entry->descriptor.id.value, nullptr);
				}
			}
		}
	}

	Result<BuildPlan> MakePlan(const Components& components, const Project& project, const BuildOptions& options)
	{
		ANPCX_TRY(plan, Resolve(components, project, options));
		EnsureCompiler(components, Language::Cxx);
		ANPCX_CHECK(CheckTools(components, *plan.system));
		if ((plan.provider != nullptr) && options.components.provider.empty() && !plan.provider->isAvailable())
		{
			plan.notes.push_back(std::string{ plan.provider->descriptor.name } + " was not found on this machine");
		}
		std::string reason;
		plan.generator = SelectGenerator(components, *plan.system, plan.options, options.isExplaining ? &reason : nullptr);
		const auto manifestCache = project.manifest ? project.manifest->cache : CachePolicy::Use;
		ANPCX_TRY(cache, SelectCache(components, manifestCache, options));
		plan.cache = std::move(cache);
		if (project.manifest)
		{
			ApplyToolTables(components, *project.manifest, plan);
		}
		if (options.isExplaining)
		{
			RecordTools(manifestCache, std::move(reason), plan);
		}
		return std::move(plan);
	}

	namespace
	{
		// Who installs what a single file asks for: the one named, else the first that serves it, or nobody.
		Result<const ProviderEntry*>
		SelectFileProvider(const Components& components, const SystemEntry& system, const SingleFile& source, const Manifest& metadata, const BuildOptions& options)
		{
			const auto isUsable = [&](const ProviderEntry& entry) {
				return entry.descriptor.traits.Has(ProviderTrait::Requirements) &&
				    entry.descriptor.produces.Has(system.descriptor.consumes);
			};
			const ProviderEntry* provider = nullptr;
			const auto& id = options.components.provider.empty() ? metadata.provider : options.components.provider;
			if (!id.empty() && (id != NoProvider))
			{
				ANPCX_TRY(named, Named(components, id));
				if (!isUsable(*named))
				{
					return Fail(
					    { .message = std::string{ named->descriptor.name } + " does not serve single files",
					      .kind = ErrorKind::NotImplemented,
					      .code = "incompatible-components" });
				}
				provider = named;
			}
			else if (id == NoProvider)
			{
				ANPCX_CHECK(CheckDelegatedPolicies(options.policies));
			}
			else if (const auto first = std::ranges::find_if(components.providers, isUsable);
			         first != components.providers.end())
			{
				provider = &*first;
			}
			// Without packages the provider is not asked, so only a named one is held to the policies.
			if ((provider != nullptr) && (!source.packages.empty() || !metadata.dependencies.empty() || !id.empty()))
			{
				ANPCX_CHECK(CheckPolicies(*provider, options.policies));
			}
			return provider;
		}
	}

	Result<BuildPlan> MakeFilePlan(const Components& components, SingleFile source, const BuildOptions& options)
	{
		const auto found =
		    std::ranges::find_if(components.systems, [](const SystemEntry& entry) { return !IsBuildSystem(entry); });
		if (found == components.systems.end())
		{
			return Fail("single files cannot be built", ErrorKind::NotImplemented);
		}
		ANPCX_TRY(metadata, ReadSource(source));
		ANPCX_CHECK(CheckProviderTables(components, metadata));
		ANPCX_TRY(provider, SelectFileProvider(components, *found, source, metadata, options));
		// One C++ source makes it a C++ program, linked by the C++ driver.
		const auto isCxx = [](const fs::path& file) { return file.extension() != ".c"; };
		const auto other = std::ranges::find_if(source.others, isCxx);
		const auto representative = (!isCxx(source.file) && (other != source.others.end())) ? *other : source.file;
		ANPCX_TRY(cache, SelectCache(components, metadata.cache, options));
		ANPCX_TRY(compiler, FindCompiler(components, representative));
		auto merged = options;
		if (merged.policies.resolution == ResolutionMode::Unspecified)
		{
			merged.policies.resolution = metadata.resolution;
		}
		BuildPlan plan{ .source = std::move(source),
			            .system = &*found,
			            .provider = provider,
			            .compiler = std::move(compiler),
			            .cache = std::move(cache),
			            .options = std::move(merged) };
		if (!metadata.tools.empty())
		{
			ApplyToolTables(components, metadata, plan);
			plan.compiler.stamp = CompilerStamp(plan.compiler.program);
			for (const auto& [name, settings] : metadata.tools)
			{
				plan.compiler.stamp += Sha256(name + settings.dump());
			}
		}
		return plan;
	}
}
